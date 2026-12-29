using System;
using System.Diagnostics;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Threading;
using Antmicro.Migrant;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.CPU;
using Antmicro.Renode.Peripherals.Input;
using Antmicro.Renode.Peripherals.Sound;
using Antmicro.Renode.Peripherals.Video;

namespace Antmicro.Renode.Peripherals.Memory
{
    /// <summary>
    /// Super Nintendo (SNES) Full System Bus &amp; Hardware Bridge (Ricoh 5A22).
    /// Connects WDC 65C816 (3.58 MHz), S-PPU (256x224), S-APU (SPC700/S-DSP), Joypads,
    /// 128 KB WRAM, 8-channel DMA ($4300-$437F), Hardware Mul/Div ($4202-$4206),
    /// and LoROM/HiROM Cartridge ROM (auto-detected, strips 512-byte SMC header).
    /// Streams 60 FPS VBlank triple-buffered ARGB video + telemetry over binary TCP,
    /// and synthesizes 44.1 kHz audio continuously to pw-cat.
    /// </summary>
    public class SnesMemoryMap : IBytePeripheral, IKnownSize, ISnesBus, IDisposable
    {
        private readonly IMachine machine;
        private readonly byte[] rom = new byte[8 * 1024 * 1024]; // Up to 8 MB power-of-two mirrored
        private readonly byte[] wram = new byte[128 * 1024];     // 128 KB Work RAM
        private readonly byte[] sram = new byte[32 * 1024];      // 32 KB Cartridge SRAM
        private int romLength;
        private int romMask;
        private bool isHiRom;
        private byte mdrOpenBus;

        private readonly SnesPpu ppu = new SnesPpu();
        private readonly SnesApu apu = new SnesApu();
        private readonly SnesJoypad joypad = new SnesJoypad();
        private readonly SnesSuperFx superFx = new SnesSuperFx();
        private bool hasSuperFx;
        private Wdc65816 cpu;

        // WRAM port ($2180-$2183)
        private uint wmAdd;

        // 5A22 I/O & Timers ($4200-$421F)
        private byte nmitimen;
        private byte wramIo = 0xFF;
        private byte wrmpya = 0xFF;
        private ushort wrdiva = 0xFFFF;
        private ushort htime = 0x1FF, vtime = 0x1FF;
        private ushort rddiv, rdmpy;
        private byte rdnmi;
        private byte timeup;
        private byte hvbjoy;

        // 8-Channel DMA / HDMA ($4300-$437F)
        private readonly byte[] dmap = new byte[8];
        private readonly byte[] bbad = new byte[8];
        private readonly ushort[] a1t = new ushort[8];
        private readonly byte[] a1b = new byte[8];
        private readonly ushort[] das = new ushort[8];
        private readonly byte[] dasb = new byte[8];
        private readonly ushort[] a2a = new ushort[8];
        private readonly byte[] nltr = new byte[8];
        private readonly bool[] hdmaActive = new bool[8];
        private readonly bool[] hdmaDoTransfer = new bool[8];
        private byte hdmaen;
        private byte memsel;
        private bool hvIrqActive;
        private bool sfxIrqActive;
        private int pendingApuMasterCycles;
        private static readonly byte[] Silence512 = new byte[512];
        private static readonly byte[] SuperFxVec = { 0x00, 0x01, 0x00, 0x01, 0x04, 0x01, 0x00, 0x01, 0x00, 0x01, 0x08, 0x01, 0x00, 0x01, 0x0C, 0x01 };

        // Scanline & Audio accumulators (NTSC: 21,477,272 Hz / 60 Hz / 262 lines ≈ 1364 master cycles/line)
        private int scanlineMasterAccum;
        private int currentScanline;
        private double audioSampleAccum;
        private const int MasterCyclesPerScanline = 1364;
        private readonly Stopwatch framePacer = Stopwatch.StartNew();
        private long nextFrameTicks;

        // Lock-free VBlank triple buffer + TCP telemetry server
        [field: Transient]
        private readonly byte[][] tripleBufs = new byte[3][];
        private int writeIdx = 0;
        private int readyIdx = 1;
        private int readIdx = 2;
        [field: Transient]
        private readonly AutoResetEvent frameReady = new AutoResetEvent(false);
        private TcpListener tcpServer;
        private Thread tcpThread;
        private volatile bool running;
        private volatile bool audioMuted;

        // Audio pipe (pw-cat) + lock-free SPSC ring buffer
        private Process audioProc;
        private Stream audioStream;
        private readonly byte[] audioRing = new byte[32768];
        private volatile int audioWritePos;
        private volatile int audioReadPos;
        private Thread audioThread;
        [field: Transient]
        private readonly AutoResetEvent audioReady = new AutoResetEvent(false);

        private readonly object romLock = new object();
        private byte[] pendingRomData;
        private string pendingRomTitle;
        private volatile bool pendingReset;

        public SnesMemoryMap(IMachine machine)
        {
            this.machine = machine;
            for(int i = 0; i < 3; i++) tripleBufs[i] = new byte[34 + SnesPpu.Width * SnesPpu.Height * 4];
            this.superFx.ReadRomByte = addr24 =>
            {
                if(romLength <= 0) return 0;
                byte b = (byte)(addr24 >> 16);
                ushort a = (ushort)addr24;
                int off = (b < 0x40) ? (((b & 0x3F) * 0x8000) + (a & 0x7FFF)) : (((b & 0x1F) * 0x10000) + a);
                return rom[off & romMask];
            };
            this.superFx.OnIrqChanged = active => { sfxIrqActive = active; UpdateIrqLine(); };
            this.apu.OnSample32k = (l, r) =>
            {
                int w = Volatile.Read(ref audioWritePos);
                int rd = Volatile.Read(ref audioReadPos);
                if(((w - rd) & (audioRing.Length - 1)) < audioRing.Length - 4)
                {
                    audioRing[w] = (byte)(l & 0xFF);
                    audioRing[(w + 1) & (audioRing.Length - 1)] = (byte)(l >> 8);
                    audioRing[(w + 2) & (audioRing.Length - 1)] = (byte)(r & 0xFF);
                    audioRing[(w + 3) & (audioRing.Length - 1)] = (byte)(r >> 8);
                    Volatile.Write(ref audioWritePos, (w + 4) & (audioRing.Length - 1));
                }
            };
        }

        public long Size => 0x1000000;
        public bool IsHaltedForDma => false;
        public string RomTitle { get; private set; } = "SNES Ready";
        public string MappingName => isHiRom ? "HiROM" : "LoROM";

        public void AttachCpu(Wdc65816 targetCpu)
        {
            cpu = targetCpu;
            cpu.DirectBus = this;
        }

        public void LoadRom(string path)
        {
            byte[] raw = File.ReadAllBytes(path);
            int offset = (raw.Length % 1024 == 512) ? 512 : 0; // Strip 512-byte SMC/SWC header
            int len = raw.Length - offset;
            byte[] clean = new byte[len];
            Array.Copy(raw, offset, clean, 0, len);

            bool fxCart = clean.Length >= 0x8000 && (clean[0x7FD6] == 0x13 || clean[0x7FD6] == 0x14 || clean[0x7FD6] == 0x15 || clean[0x7FD6] == 0x1A);
            bool detectedHiRom = !fxCart && DetectHiRom(clean);
            string title = ExtractRomTitle(clean, detectedHiRom) ?? Path.GetFileNameWithoutExtension(path);
            bool isDemo = title.StartsWith("SAM SNES DEMO", StringComparison.Ordinal);

            lock(romLock)
            {
                pendingRomData = clean;
                pendingRomTitle = title;
                isHiRom = detectedHiRom;
                hasSuperFx = fxCart;
                apu.EnableDemoSynth = isDemo;
                pendingReset = true;
            }
        }

        private static bool DetectHiRom(byte[] data)
        {
            int loScore = ScoreHeader(data, 0x7FC0, isHi: false);
            int hiScore = ScoreHeader(data, 0xFFC0, isHi: true);
            return hiScore > loScore;
        }

        private static int ScoreHeader(byte[] data, int hdr, bool isHi)
        {
            if(hdr + 0x40 > data.Length) return -100;
            int score = 0;
            ushort comp = (ushort)(data[hdr + 0x1C] | (data[hdr + 0x1D] << 8));
            ushort csum = (ushort)(data[hdr + 0x1E] | (data[hdr + 0x1F] << 8));
            if((comp ^ csum) == 0xFFFF) score += 8;
            byte mapMode = data[hdr + 0x15];
            if(!isHi && (mapMode & 0x01) == 0) score += 2;
            if(isHi && (mapMode & 0x01) != 0) score += 2;
            ushort resetVec = (ushort)(data[hdr + 0x3C] | (data[hdr + 0x3D] << 8));
            if(resetVec >= 0x8000) score += 4;
            return score;
        }

        private static string ExtractRomTitle(byte[] data, bool hi)
        {
            int hdr = hi ? 0xFFC0 : 0x7FC0;
            if(hdr + 21 > data.Length) return null;
            var chars = new char[21];
            int n = 0;
            for(int i = 0; i < 21; i++)
            {
                byte c = data[hdr + i];
                if(c >= 0x20 && c < 0x7F) chars[n++] = (char)c;
            }
            string s = new string(chars, 0, n).Trim();
            return s.Length > 0 ? s : null;
        }

        public void Reset() => ResetSystem();

        public void ResetSystem()
        {
            pendingReset = true;
        }

        private void ApplyPendingReset()
        {
            pendingReset = false;
            lock(romLock)
            {
                if(pendingRomData != null)
                {
                    Array.Clear(rom, 0, rom.Length);
                    Array.Clear(sram, 0, sram.Length);
                    romLength = Math.Min(pendingRomData.Length, rom.Length);
                    Array.Copy(pendingRomData, 0, rom, 0, romLength);
                    // Power-of-two mirroring to avoid modulo division on every ROM fetch
                    int pow2 = 32768;
                    while(pow2 < romLength && pow2 < rom.Length) pow2 <<= 1;
                    for(int i = romLength; i < pow2; i++)
                    {
                        rom[i] = rom[i - (pow2 >> 1)];
                    }
                    romMask = pow2 - 1;
                    RomTitle = pendingRomTitle ?? "Loaded ROM";
                    pendingRomData = null;
                }
            }
            Array.Clear(wram, 0, wram.Length);
            ppu.Reset();
            apu.Reset();
            joypad.Reset();
            superFx.Reset();
            wmAdd = 0;
            nmitimen = 0;
            memsel = 0;
            hdmaen = 0;
            Array.Clear(hdmaActive, 0, 8);
            Array.Clear(hdmaDoTransfer, 0, 8);
            hvIrqActive = false;
            sfxIrqActive = false;
            rdnmi = 0x02; // CPU version 2
            timeup = 0;
            hvbjoy = 0;
            scanlineMasterAccum = 0;
            currentScanline = 0;
            audioSampleAccum = 0;
            audioReadPos = audioWritePos = 0;
            cpu?.SoftReset();
        }

        public void StartStreamServer(int port)
        {
            if(running) return;
            running = true;
            StartAudioPipe();
            tcpServer = new TcpListener(IPAddress.Loopback, port);
            tcpServer.Start();
            tcpThread = new Thread(() =>
            {
                while(running)
                {
                    try
                    {
                        using(var client = tcpServer.AcceptTcpClient())
                        {
                            client.NoDelay = true;
                            using(var stream = client.GetStream())
                            {
                                var rxBuf = new byte[256];
                                while(running && client.Connected)
                                {
                                    while(stream.DataAvailable)
                                    {
                                        int n = stream.Read(rxBuf, 0, rxBuf.Length);
                                        if(n <= 0) break;
                                        int i = 0;
                                        while(i < n)
                                        {
                                            byte op = rxBuf[i];
                                            if(op == 0x01 && i + 3 < n)
                                            {
                                                ushort mask = (ushort)(rxBuf[i + 2] | (rxBuf[i + 3] << 8));
                                                joypad.SetButtonState(rxBuf[i + 1], mask);
                                                i += 4;
                                            }
                                            else if(op == 0x02 && i + 1 < n)
                                            {
                                                audioMuted = rxBuf[i + 1] != 0;
                                                i += 2;
                                            }
                                            else if(op == 0x03 && i + 2 < n)
                                            {
                                                int plen = rxBuf[i + 1] | (rxBuf[i + 2] << 8);
                                                if(i + 3 + plen <= n)
                                                {
                                                    string rpath = System.Text.Encoding.UTF8.GetString(rxBuf, i + 3, plen);
                                                    if(File.Exists(rpath)) LoadRom(rpath);
                                                    i += 3 + plen;
                                                }
                                                else break;
                                            }
                                            else if(op == 0x04)
                                            {
                                                ResetSystem();
                                                i++;
                                            }
                                            else i++;
                                        }
                                    }

                                    if(frameReady.WaitOne(16))
                                    {
                                        readIdx = Interlocked.Exchange(ref readyIdx, readIdx);
                                        byte[] pkt = tripleBufs[readIdx];
                                        stream.Write(pkt, 0, pkt.Length);
                                    }
                                }
                            }
                        }
                    }
                    catch
                    {
                        if(running) Thread.Sleep(40);
                    }
                }
            }) { IsBackground = true };
            tcpThread.Start();
        }

        private void StartAudioPipe()
        {
            try
            {
                var psi = new ProcessStartInfo("pw-cat", "-p --rate 32000 --channels 2 --format s16 --latency 30ms -")
                {
                    UseShellExecute = false,
                    RedirectStandardInput = true,
                    RedirectStandardError = false,
                    CreateNoWindow = true,
                };
                audioProc = Process.Start(psi);
                audioStream = audioProc?.StandardInput.BaseStream;
                audioThread = new Thread(AudioPumpLoop) { IsBackground = true };
                audioThread.Start();
            }
            catch
            {
                audioStream = null;
            }
        }

        private void AudioPumpLoop()
        {
            var chunk = new byte[512];
            while(running && audioStream != null)
            {
                audioReady.WaitOne(8);
                while(running)
                {
                    int r = Volatile.Read(ref audioReadPos);
                    int w = Volatile.Read(ref audioWritePos);
                    int avail = (w - r) & (audioRing.Length - 1);
                    if(avail < chunk.Length) break;
                    int first = Math.Min(chunk.Length, audioRing.Length - r);
                    Buffer.BlockCopy(audioRing, r, chunk, 0, first);
                    if(first < chunk.Length)
                    {
                        Buffer.BlockCopy(audioRing, 0, chunk, first, chunk.Length - first);
                    }
                    Volatile.Write(ref audioReadPos, (r + chunk.Length) & (audioRing.Length - 1));
                    try { audioStream.Write(audioMuted ? Silence512 : chunk, 0, chunk.Length); }
                    catch { return; }
                }
            }
        }

        private void FlushApu()
        {
            if(pendingApuMasterCycles > 0)
            {
                apu.StepMasterCycles(pendingApuMasterCycles);
                pendingApuMasterCycles = 0;
                int w = Volatile.Read(ref audioWritePos);
                int rd = Volatile.Read(ref audioReadPos);
                if(((w - rd) & (audioRing.Length - 1)) >= 512)
                {
                    audioReady.Set();
                }
            }
        }

        private void UpdateIrqLine() => cpu?.SetIrq(hvIrqActive || sfxIrqActive);

        private void InitHdma()
        {
            for(int ch = 0; ch < 8; ch++)
            {
                bool en = (hdmaen & (1 << ch)) != 0;
                hdmaActive[ch] = en;
                hdmaDoTransfer[ch] = false;
                if(!en) continue;
                a2a[ch] = a1t[ch];
                byte cnt = Read8(((uint)a1b[ch] << 16) | a2a[ch]++);
                nltr[ch] = cnt;
                if(cnt == 0) { hdmaActive[ch] = false; continue; }
                if((dmap[ch] & 0x40) != 0)
                {
                    byte lo = Read8(((uint)a1b[ch] << 16) | a2a[ch]++);
                    byte hi = Read8(((uint)a1b[ch] << 16) | a2a[ch]++);
                    das[ch] = (ushort)(lo | (hi << 8));
                }
                hdmaDoTransfer[ch] = true;
            }
        }

        private void StepHdmaScanline()
        {
            if(hdmaen == 0) return;
            for(int ch = 0; ch < 8; ch++)
            {
                if(!hdmaActive[ch]) continue;
                if(hdmaDoTransfer[ch])
                {
                    int mode = dmap[ch] & 7;
                    ushort bBase = (ushort)(0x2100 | bbad[ch]);
                    int len = mode == 0 ? 1 : (mode == 1 || mode == 2 || mode == 6 ? 2 : 4);
                    bool indirect = (dmap[ch] & 0x40) != 0;
                    uint srcBank = (uint)(indirect ? dasb[ch] : a1b[ch]) << 16;
                    ushort srcAddr = indirect ? das[ch] : a2a[ch];

                    for(int i = 0; i < len; i++)
                    {
                        ushort bReg = bBase;
                        if(mode == 1) bReg = (ushort)(bBase + (i & 1));
                        else if(mode == 3 || mode == 7) bReg = (ushort)(bBase + ((i >> 1) & 1));
                        else if(mode == 4) bReg = (ushort)(bBase + (i & 3));
                        byte v = Read8(srcBank | srcAddr++);
                        if(bReg >= 0x2100 && bReg <= 0x213F) ppu.WriteRegister(bReg, v);
                        else if(bReg == 0x2180) Write8(0x2180, v);
                    }
                    if(indirect) das[ch] = srcAddr;
                    else a2a[ch] = srcAddr;
                }

                nltr[ch]--;
                hdmaDoTransfer[ch] = (nltr[ch] & 0x80) != 0;
                if((nltr[ch] & 0x7F) == 0)
                {
                    byte cnt = Read8(((uint)a1b[ch] << 16) | a2a[ch]++);
                    nltr[ch] = cnt;
                    if(cnt == 0) { hdmaActive[ch] = false; continue; }
                    if((dmap[ch] & 0x40) != 0)
                    {
                        byte lo = Read8(((uint)a1b[ch] << 16) | a2a[ch]++);
                        byte hi = Read8(((uint)a1b[ch] << 16) | a2a[ch]++);
                        das[ch] = (ushort)(lo | (hi << 8));
                    }
                    hdmaDoTransfer[ch] = true;
                }
            }
        }

        public void TickCycles(int masterCycles)
        {
            if(pendingReset)
            {
                ApplyPendingReset();
                return;
            }
            if(masterCycles <= 0) return;

            if(hasSuperFx) superFx.StepCycles(masterCycles);
            pendingApuMasterCycles += masterCycles;

            scanlineMasterAccum += masterCycles;
            while(scanlineMasterAccum >= MasterCyclesPerScanline)
            {
                scanlineMasterAccum -= MasterCyclesPerScanline;
                FlushApu();
                ppu.CurrentScanline = currentScanline;
                ppu.CurrentHPos = 0;

                if(currentScanline == 0)
                {
                    InitHdma();
                }

                if(currentScanline < 224)
                {
                    hvbjoy &= unchecked((byte)~0x80);
                    ppu.RenderScanline(currentScanline);
                    StepHdmaScanline();
                }
                else if(currentScanline == 225)
                {
                    hvbjoy |= 0x80; // VBlank
                    rdnmi |= 0x80;
                    if((nmitimen & 0x80) != 0)
                    {
                        cpu?.TriggerNmi();
                    }
                    PublishFrame();
                }

                // H-IRQ / V-IRQ / H+V IRQ ($4200 bits 5:4)
                int irqMode = (nmitimen >> 4) & 3;
                if(irqMode == 1 || (irqMode == 2 && currentScanline == vtime) || (irqMode == 3 && currentScanline == vtime))
                {
                    timeup = 0x80;
                    hvIrqActive = true;
                    UpdateIrqLine();
                }

                currentScanline++;
                if(currentScanline >= 262)
                {
                    currentScanline = 0;
                    rdnmi &= unchecked((byte)~0x80);
                    hvbjoy &= unchecked((byte)~0x80);
                }
            }
        }

        private void PublishFrame()
        {
            // Lock VBlank cadence to 60.0988 Hz using Thread.Sleep (no SpinWait CPU burn)
            long frameTicks = (long)(Stopwatch.Frequency / 60.0988);
            long now = framePacer.ElapsedTicks;
            if(nextFrameTicks == 0 || now - nextFrameTicks > frameTicks * 4)
            {
                nextFrameTicks = now + frameTicks;
            }
            else
            {
                long rem = nextFrameTicks - now;
                if(rem > 0)
                {
                    int ms = (int)((rem * 1000) / Stopwatch.Frequency);
                    if(ms >= 1) Thread.Sleep(ms);
                }
                nextFrameTicks += frameTicks;
            }

            byte[] pkt = tripleBufs[writeIdx];
            // 34-byte header: [0..3] "SN60" magic, [4..7] pc, [8..9] a, [10..11] x, [12..13] y, [14..15] sp,
            // [16] p, [17] dbr, [18] pbr, [19] bgMode, [20] inidisp, [21] tm, [22..24] apu/map
            pkt[0] = (byte)'S';
            pkt[1] = (byte)'N';
            pkt[2] = (byte)'6';
            pkt[3] = (byte)'0';
            uint pc24 = cpu != null ? (uint)cpu.PC : 0;
            pkt[4] = (byte)(pc24 & 0xFF);
            pkt[5] = (byte)((pc24 >> 8) & 0xFF);
            pkt[6] = (byte)((pc24 >> 16) & 0xFF);
            pkt[7] = (byte)(cpu != null && cpu.E ? 1 : 0);
            ushort a = cpu?.A ?? 0, x = cpu?.X ?? 0, y = cpu?.Y ?? 0, sp = cpu?.SP ?? 0;
            pkt[8] = (byte)a; pkt[9] = (byte)(a >> 8);
            pkt[10] = (byte)x; pkt[11] = (byte)(x >> 8);
            pkt[12] = (byte)y; pkt[13] = (byte)(y >> 8);
            pkt[14] = (byte)sp; pkt[15] = (byte)(sp >> 8);
            pkt[16] = cpu?.P ?? 0;
            pkt[17] = cpu?.DBR ?? 0;
            pkt[18] = cpu?.PBR ?? 0;
            pkt[19] = ppu.BgMode;
            pkt[20] = ppu.IniDisp;
            pkt[21] = ppu.Tm;
            pkt[22] = apu.ApuToCpu[0];
            pkt[23] = apu.ApuToCpu[1];
            pkt[24] = isHiRom ? (byte)1 : (byte)0;

            Buffer.BlockCopy(ppu.FrameBuffer, 0, pkt, 34, SnesPpu.Width * SnesPpu.Height * 4);
            writeIdx = Interlocked.Exchange(ref readyIdx, writeIdx);
            frameReady.Set();
        }

        // --- IBytePeripheral ---
        public byte ReadByte(long offset) => Read8((uint)offset);
        public void WriteByte(long offset, byte value) => Write8((uint)offset, value);

        private int MapRomOffset(byte bank, ushort addr)
        {
            if(romLength <= 0) return -1;
            if(!isHiRom)
            {
                int off = ((bank & 0x7F) * 0x8000) + (addr & 0x7FFF);
                return off & romMask;
            }
            else
            {
                int off = ((bank & 0x3F) * 0x10000) + addr;
                return off & romMask;
            }
        }

        public byte Read8(uint addr24)
        {
            byte bank = (byte)((addr24 >> 16) & 0xFF);
            ushort addr = (ushort)(addr24 & 0xFFFF);

            // Fast path: ROM in $80-$FF:$8000-$FFFF
            if(bank >= 0x80 && addr >= 0x8000 && !hasSuperFx)
            {
                int ro = MapRomOffset(bank, addr);
                return mdrOpenBus = (ro >= 0 ? rom[ro] : mdrOpenBus);
            }

            // WRAM banks $7E-$7F
            if(bank == 0x7E || bank == 0x7F)
            {
                return mdrOpenBus = wram[((bank & 1) << 16) | addr];
            }

            // Super FX Game Pak RAM ($70-$71:$0000-$FFFF) and LoROM SRAM ($70-$7D:$0000-$7FFF)
            if(hasSuperFx && (bank == 0x70 || bank == 0x71))
            {
                if(superFx.IsRunning && superFx.Ran) return mdrOpenBus;
                return mdrOpenBus = superFx.Ram[((bank & 1) << 16) | addr];
            }
            if(hasSuperFx && ((bank >= 0x40 && bank <= 0x5F) || (bank >= 0xC0 && bank <= 0xDF)))
            {
                if(superFx.IsRunning && superFx.Ron) return mdrOpenBus = SuperFxVec[addr & 0x0F];
                int off = ((bank & 0x1F) * 0x10000) + addr;
                return mdrOpenBus = (romLength > 0 ? rom[off & romMask] : mdrOpenBus);
            }
            if(isHiRom && ((bank >= 0x40 && bank <= 0x7D) || bank >= 0xC0))
            {
                int ro = MapRomOffset(bank, addr);
                return mdrOpenBus = (ro >= 0 ? rom[ro] : mdrOpenBus);
            }
            if(!isHiRom && bank >= 0x70 && bank <= 0x7D && addr < 0x8000)
            {
                return mdrOpenBus = sram[addr & 0x7FFF];
            }

            // System area ($00-$3F, $80-$BF)
            if((bank & 0x7F) < 0x40)
            {
                if(addr < 0x2000) return mdrOpenBus = wram[addr];
                if(addr >= 0x2100 && addr <= 0x213F) return mdrOpenBus = ppu.ReadRegister(addr);
                if(addr >= 0x2140 && addr <= 0x2143) { FlushApu(); return mdrOpenBus = apu.ReadPort(addr & 3); }
                if(addr == 0x2180) { byte v = wram[wmAdd & 0x1FFFF]; wmAdd = (wmAdd + 1) & 0x1FFFF; return mdrOpenBus = v; }
                if(hasSuperFx && addr >= 0x3000 && addr <= 0x32FF) return mdrOpenBus = superFx.ReadRegister(addr);
                if(hasSuperFx && addr >= 0x6000 && addr <= 0x7FFF) return superFx.IsRunning && superFx.Ran ? mdrOpenBus : (mdrOpenBus = superFx.Ram[addr & 0x1FFF]);
                if(addr == 0x4016) return mdrOpenBus = joypad.ReadPort(0);
                if(addr == 0x4017) return mdrOpenBus = joypad.ReadPort(1);
                if(addr >= 0x4200 && addr <= 0x421F) return mdrOpenBus = ReadCpuIo(addr);
                if(addr >= 0x4300 && addr <= 0x437F) return mdrOpenBus = ReadDmaReg(addr);
                if(addr >= 0x8000)
                {
                    if(hasSuperFx && superFx.IsRunning && superFx.Ron) return mdrOpenBus = SuperFxVec[addr & 0x0F];
                    int ro = MapRomOffset(bank, addr);
                    return mdrOpenBus = (ro >= 0 ? rom[ro] : mdrOpenBus);
                }
            }

            if(addr >= 0x8000)
            {
                int ro = MapRomOffset(bank, addr);
                return mdrOpenBus = (ro >= 0 ? rom[ro] : mdrOpenBus);
            }
            return mdrOpenBus;
        }

        public void Write8(uint addr24, byte value)
        {
            byte bank = (byte)((addr24 >> 16) & 0xFF);
            ushort addr = (ushort)(addr24 & 0xFFFF);

            if(bank == 0x7E || bank == 0x7F)
            {
                wram[((bank & 1) << 16) | addr] = value;
                return;
            }

            if(hasSuperFx && (bank == 0x70 || bank == 0x71))
            {
                superFx.Ram[((bank & 1) << 16) | addr] = value;
                return;
            }
            if(!isHiRom && bank >= 0x70 && bank <= 0x7D && addr < 0x8000)
            {
                sram[addr & 0x7FFF] = value;
                return;
            }

            if((bank & 0x7F) < 0x40)
            {
                if(addr < 0x2000) { wram[addr] = value; return; }
                if(addr >= 0x2100 && addr <= 0x213F) { ppu.WriteRegister(addr, value); return; }
                if(addr >= 0x2140 && addr <= 0x2143) { FlushApu(); apu.WritePort(addr & 3, value); return; }
                if(hasSuperFx && addr >= 0x3000 && addr <= 0x32FF) { superFx.WriteRegister(addr, value); return; }
                if(hasSuperFx && addr >= 0x6000 && addr <= 0x7FFF) { superFx.Ram[addr & 0x1FFF] = value; return; }
                if(addr == 0x2180) { wram[wmAdd & 0x1FFFF] = value; wmAdd = (wmAdd + 1) & 0x1FFFF; return; }
                if(addr == 0x2181) { wmAdd = (wmAdd & 0x1FF00) | value; return; }
                if(addr == 0x2182) { wmAdd = (wmAdd & 0x100FF) | ((uint)value << 8); return; }
                if(addr == 0x2183) { wmAdd = (wmAdd & 0x0FFFF) | (((uint)value & 1) << 16); return; }
                if(addr == 0x4016) { joypad.Write4016(value); return; }
                if(addr >= 0x4200 && addr <= 0x421F) { WriteCpuIo(addr, value); return; }
                if(addr >= 0x4300 && addr <= 0x437F) { WriteDmaReg(addr, value); return; }
            }
        }

        private byte ReadCpuIo(ushort addr)
        {
            switch(addr)
            {
                case 0x4210: { byte v = rdnmi; rdnmi &= 0x7F; return v; }
                case 0x4211: { byte v = timeup; timeup = 0; hvIrqActive = false; UpdateIrqLine(); return v; }
                case 0x4212: return hvbjoy;
                case 0x4214: return (byte)(rddiv & 0xFF);
                case 0x4215: return (byte)(rddiv >> 8);
                case 0x4216: return (byte)(rdmpy & 0xFF);
                case 0x4217: return (byte)(rdmpy >> 8);
                case 0x4218: return (byte)(joypad.GetAutoRead(0) & 0xFF);
                case 0x4219: return (byte)(joypad.GetAutoRead(0) >> 8);
                case 0x421A: return (byte)(joypad.GetAutoRead(1) & 0xFF);
                case 0x421B: return (byte)(joypad.GetAutoRead(1) >> 8);
                default: return 0;
            }
        }

        private void WriteCpuIo(ushort addr, byte val)
        {
            switch(addr)
            {
                case 0x4200:
                    if((nmitimen & 0x80) == 0 && (val & 0x80) != 0 && (rdnmi & 0x80) != 0)
                    {
                        cpu?.TriggerNmi();
                    }
                    nmitimen = val;
                    if((val & 0x30) == 0) { timeup = 0; hvIrqActive = false; UpdateIrqLine(); }
                    break;
                case 0x4201: wramIo = val; break;
                case 0x4202: wrmpya = val; break;
                case 0x4203: rdmpy = (ushort)(wrmpya * val); break;
                case 0x4204: wrdiva = (ushort)((wrdiva & 0xFF00) | val); break;
                case 0x4205: wrdiva = (ushort)((wrdiva & 0x00FF) | (val << 8)); break;
                case 0x4206:
                    if(val == 0) { rddiv = 0xFFFF; rdmpy = wrdiva; }
                    else { rddiv = (ushort)(wrdiva / val); rdmpy = (ushort)(wrdiva % val); }
                    break;
                case 0x4207: htime = (ushort)((htime & 0x100) | val); break;
                case 0x4208: htime = (ushort)((htime & 0x0FF) | ((val & 1) << 8)); break;
                case 0x4209: vtime = (ushort)((vtime & 0x100) | val); break;
                case 0x420A: vtime = (ushort)((vtime & 0x0FF) | ((val & 1) << 8)); break;
                case 0x420B: ExecuteDma(val); break;
                case 0x420C: hdmaen = val; break;
                case 0x420D: memsel = (byte)(val & 1); break;
            }
        }

        private byte ReadDmaReg(ushort addr)
        {
            int ch = (addr >> 4) & 7;
            switch(addr & 0xF)
            {
                case 0x0: return dmap[ch];
                case 0x1: return bbad[ch];
                case 0x2: return (byte)(a1t[ch] & 0xFF);
                case 0x3: return (byte)(a1t[ch] >> 8);
                case 0x4: return a1b[ch];
                case 0x5: return (byte)(das[ch] & 0xFF);
                case 0x6: return (byte)(das[ch] >> 8);
                case 0x7: return dasb[ch];
                case 0x8: return (byte)(a2a[ch] & 0xFF);
                case 0x9: return (byte)(a2a[ch] >> 8);
                case 0xA: return nltr[ch];
                default: return 0;
            }
        }

        private void WriteDmaReg(ushort addr, byte val)
        {
            int ch = (addr >> 4) & 7;
            switch(addr & 0xF)
            {
                case 0x0: dmap[ch] = val; break;
                case 0x1: bbad[ch] = val; break;
                case 0x2: a1t[ch] = (ushort)((a1t[ch] & 0xFF00) | val); break;
                case 0x3: a1t[ch] = (ushort)((a1t[ch] & 0x00FF) | (val << 8)); break;
                case 0x4: a1b[ch] = val; break;
                case 0x5: das[ch] = (ushort)((das[ch] & 0xFF00) | val); break;
                case 0x6: das[ch] = (ushort)((das[ch] & 0x00FF) | (val << 8)); break;
                case 0x7: dasb[ch] = val; break;
                case 0x8: a2a[ch] = (ushort)((a2a[ch] & 0xFF00) | val); break;
                case 0x9: a2a[ch] = (ushort)((a2a[ch] & 0x00FF) | (val << 8)); break;
                case 0xA: nltr[ch] = val; break;
            }
        }

        private void ExecuteDma(byte enableMask)
        {
            for(int ch = 0; ch < 8; ch++)
            {
                if((enableMask & (1 << ch)) == 0) continue;
                int mode = dmap[ch] & 7;
                bool toCpu = (dmap[ch] & 0x80) != 0;
                int step = (dmap[ch] & 0x08) != 0 ? 0 : ((dmap[ch] & 0x10) != 0 ? -1 : 1);
                int count = das[ch] == 0 ? 65536 : das[ch];
                ushort bBase = (ushort)(0x2100 | bbad[ch]);
                uint aAddr = ((uint)a1b[ch] << 16) | a1t[ch];

                for(int i = 0; i < count; i++)
                {
                    ushort bReg = bBase;
                    switch(mode)
                    {
                        case 1: bReg = (ushort)(bBase + (i & 1)); break;
                        case 2: case 6: bReg = bBase; break;
                        case 3: case 7: bReg = (ushort)(bBase + ((i >> 1) & 1)); break;
                        case 4: bReg = (ushort)(bBase + (i & 3)); break;
                    }
                    if(toCpu)
                    {
                        Write8(aAddr, ppu.ReadRegister(bReg));
                    }
                    else
                    {
                        byte v = Read8(aAddr);
                        if(bReg >= 0x2100 && bReg <= 0x213F) ppu.WriteRegister(bReg, v);
                        else if(bReg == 0x2180) Write8(0x2180, v);
                    }
                    aAddr = (aAddr & 0xFF0000u) | (ushort)(aAddr + step);
                }
                a1t[ch] = (ushort)aAddr;
                das[ch] = 0;
            }
        }

        public void Dispose()
        {
            running = false;
            frameReady.Set();
            audioReady.Set();
            try { tcpServer?.Stop(); } catch { }
            try { audioStream?.Close(); } catch { }
            try { if(audioProc != null && !audioProc.HasExited) audioProc.Kill(); } catch { }
        }
    }
}
