using System;
using System.Diagnostics;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Threading;
using Antmicro.Migrant;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.CPU;
using Antmicro.Renode.Peripherals.Input;
using Antmicro.Renode.Peripherals.Sound;
using Antmicro.Renode.Peripherals.Video;

namespace Antmicro.Renode.Peripherals.Memory
{
    /// <summary>
    /// Sega Mega Drive / Genesis Full System Bus &amp; Hardware Bridge.
    /// Connects M68000 (7.67 MHz), Z80 (3.58 MHz), VDP (YM7101), YM2612 (OPN2),
    /// SN76489 (PSG), DE-9 Joypads, Cartridge ROM (up to 4 MB), and 64 KB Work RAM.
    /// Streams 60 FPS VBlank triple-buffered ARGB video + FM/PSG telemetry over binary TCP,
    /// and synthesizes 44.1 kHz audio continuously to pw-cat.
    /// </summary>
    public class MegaDriveMemoryMap : IBytePeripheral, IKnownSize, IM68kBus, IDisposable
    {
        private readonly IMachine machine;
        private readonly byte[] rom = new byte[8 * 1024 * 1024]; // Up to 8 MB cart ROM (SSF2 bank-mapped)
        private readonly byte[] sram = new byte[65536];          // 64 KB battery-backed SRAM ($200000-$3FFFFF)
        private readonly byte[] wram = new byte[65536];
        private int romLength;
        private bool tmssUnlocked;
        private bool sramEnabled;
        private readonly byte[] ssf2Banks = { 0, 1, 2, 3, 4, 5, 6, 7 };
        private byte regionByte = 0xA0; // 0x20=JP NTSC, 0xA0=US NTSC, 0xE0=EU PAL

        private readonly MegaDriveVdp vdp = new MegaDriveVdp();
        private readonly MegaDriveYm2612 ym = new MegaDriveYm2612();
        private readonly MegaDrivePsg psg = new MegaDrivePsg();
        private readonly MegaDriveJoypad joypad = new MegaDriveJoypad();
        private readonly MegaDriveZ80 z80;
        private M68000 cpu;

        // Scanline & Audio cycle accumulators (NTSC: 7,670,454 Hz / 60 Hz / 262 lines ≈ 488 cycles/line)
        private int scanlineCycleAccum;
        private int z80CycleAccum;
        private double audioSampleAccum;
        private double dcPrevInL, dcPrevOutL, dcPrevInR, dcPrevOutR;
        private const int CyclesPerScanline = 488;
        private const double CyclesPerAudioSample = 7670454.0 / 44100.0;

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

        // Audio pipe (pw-cat) + lock-free SPSC ring buffer + dedicated audio thread
        private Process audioProc;
        private Stream audioStream;
        private readonly byte[] audioRing = new byte[32768];
        private volatile int audioWritePos;
        private volatile int audioReadPos;
        private Thread audioThread;
        [field: Transient]
        private readonly AutoResetEvent audioReady = new AutoResetEvent(false);

        // Thread-safe pending ROM load / reset (avoids Monitor/CPU deadlocks)
        private readonly object romLock = new object();
        private byte[] pendingRomData;
        private string pendingRomTitle;
        private volatile bool pendingReset;

        public MegaDriveMemoryMap(IMachine machine)
        {
            this.machine = machine;
            this.z80 = new MegaDriveZ80(ym, psg);
            this.z80.Read68kByte = Read8;
            this.z80.OnZ80Reset = () => ym.Reset();
            this.vdp.Read68kWord = Read16;
            for(int i = 0; i < 3; i++) tripleBufs[i] = new byte[34 + MegaDriveVdp.MaxWidth * MegaDriveVdp.MaxHeight * 4];
        }

        public long Size => 0x1000000;
        public string RomTitle { get; private set; } = "No ROM Loaded";

        public void AttachCpu(M68000 target)
        {
            cpu = target;
            cpu.DirectBus = this;
            cpu.DisableTasMemoryWrite = true;
        }

        public void LoadRom(string path)
        {
            byte[] data = File.ReadAllBytes(path);
            string title = Path.GetFileName(path);
            byte reg = 0xA0;
            if(data.Length >= 0x150)
            {
                string t = System.Text.Encoding.ASCII.GetString(data, 0x120, 48).Trim();
                if(!string.IsNullOrEmpty(t)) title = t;
            }
            if(data.Length >= 0x200)
            {
                string regStr = System.Text.Encoding.ASCII.GetString(data, 0x1F0, 16);
                if(regStr.Contains("J") && !regStr.Contains("U")) reg = 0x20;
                else if(regStr.Contains("U")) reg = 0xA0;
                else if(regStr.Contains("E")) reg = 0xE0;
            }
            lock(romLock)
            {
                pendingRomData = data;
                pendingRomTitle = title;
                regionByte = reg;
                pendingReset = true;
            }
            this.Log(LogLevel.Info, "Mega Drive: Queued ROM '{0}' ({1} bytes, region=0x{2:X2}) — {3}", Path.GetFileName(path), data.Length, reg, title);
        }

        public void ResetSystem()
        {
            pendingReset = true;
        }

        private void ApplyPendingResetIfNeeded()
        {
            if(!pendingReset) return;
            lock(romLock)
            {
                if(!pendingReset) return;
                pendingReset = false;
                if(pendingRomData != null)
                {
                    Array.Clear(rom, 0, rom.Length);
                    Array.Clear(sram, 0, sram.Length);
                    romLength = Math.Min(pendingRomData.Length, rom.Length);
                    Array.Copy(pendingRomData, 0, rom, 0, romLength);
                    RomTitle = pendingRomTitle ?? "Loaded ROM";
                    pendingRomData = null;
                }
            }
            Array.Clear(wram, 0, wram.Length);
            vdp.Reset();
            ym.Reset();
            psg.Reset();
            joypad.Reset();
            z80.HardReset();
            tmssUnlocked = false;
            sramEnabled = false;
            for(int b = 0; b < 8; b++) ssf2Banks[b] = (byte)b;
            scanlineCycleAccum = 0;
            z80CycleAccum = 0;
            audioSampleAccum = 0;
            dcPrevInL = dcPrevOutL = dcPrevInR = dcPrevOutR = 0.0;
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
                                            if(op == 0x01 && i + 3 < n) // Joypad state: [0x01, port, lo, hi]
                                            {
                                                ushort mask = (ushort)(rxBuf[i + 2] | (rxBuf[i + 3] << 8));
                                                joypad.SetButtonState(rxBuf[i + 1], mask);
                                                i += 4;
                                            }
                                            else if(op == 0x02 && i + 1 < n) // Mute toggle
                                            {
                                                audioMuted = rxBuf[i + 1] != 0;
                                                i += 2;
                                            }
                                            else if(op == 0x03 && i + 2 < n) // Fast binary LoadRom: [0x03, lenLo, lenHi, utf8_path...]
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
                                            else if(op == 0x04) // Fast binary Reset
                                            {
                                                ResetSystem();
                                                i++;
                                            }
                                            else
                                            {
                                                i++;
                                            }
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
                var psi = new ProcessStartInfo("pw-cat", "-p --rate 44100 --channels 2 --format s16 --latency 30ms -")
                {
                    UseShellExecute = false,
                    RedirectStandardInput = true,
                    RedirectStandardError = false,
                    CreateNoWindow = true,
                };
                audioProc = Process.Start(psi);
                audioStream = audioProc?.StandardInput.BaseStream;
            }
            catch
            {
                audioStream = null;
            }

            if(audioThread == null)
            {
                audioThread = new Thread(() =>
                {
                    var chunk = new byte[2048];
                    var silence = new byte[512];
                    while(running)
                    {
                        int w = Volatile.Read(ref audioWritePos);
                        int r = Volatile.Read(ref audioReadPos);
                        int avail = (w - r) & 0x7FFF;
                        if(avail >= 512 && audioStream != null)
                        {
                            int toRead = Math.Min(avail & ~3, chunk.Length);
                            for(int k = 0; k < toRead; k++)
                            {
                                chunk[k] = audioRing[(r + k) & 0x7FFF];
                            }
                            Volatile.Write(ref audioReadPos, (r + toRead) & 0x7FFF);
                            try { audioStream.Write(chunk, 0, toRead); }
                            catch { audioStream = null; }
                        }
                        else if(audioStream != null)
                        {
                            // Wait up to 15ms for CPU batch; only inject silence on true underrun (avail == 0)
                            audioReady.WaitOne(15);
                            if(((Volatile.Read(ref audioWritePos) - Volatile.Read(ref audioReadPos)) & 0x7FFF) == 0)
                            {
                                try { audioStream.Write(silence, 0, 256); }
                                catch { audioStream = null; }
                            }
                        }
                        else
                        {
                            audioReady.WaitOne(16);
                        }
                    }
                }) { IsBackground = true, Priority = ThreadPriority.AboveNormal };
                audioThread.Start();
            }
        }

        public void TickCycles(int cycles)
        {
            ApplyPendingResetIfNeeded();
            if(cycles <= 0) return;
            cycles += vdp.ConsumeDmaStallCycles();

            // Batch Z80 & YM2612 timer ticks every >=64 68K cycles to keep CPU hot loop fast
            z80CycleAccum += cycles;
            if(z80CycleAccum >= 64)
            {
                int batch = z80CycleAccum;
                z80CycleAccum = 0;
                z80.StepCycles((batch * 7) / 15);
                ym.Tick68kCycles(batch);
            }

            // Non-blocking lock-free SPSC audio ring buffer enqueue (CPU never stalls on pw-cat pipe)
            audioSampleAccum += cycles;
            int wPos = Volatile.Read(ref audioWritePos);
            int rPos = Volatile.Read(ref audioReadPos);
            int enqueued = 0;
            while(audioSampleAccum >= CyclesPerAudioSample)
            {
                audioSampleAccum -= CyclesPerAudioSample;
                double l = 0.0, r = 0.0;
                if(!audioMuted)
                {
                    ym.NextStereoSample(out double ymL, out double ymR);
                    double p = psg.NextSample();
                    double rawL = ymL + p;
                    double rawR = ymR + p;
                    // DC-blocker high-pass filter removes DAC/key-on DC thumps cleanly
                    double fltL = rawL - dcPrevInL + 0.995 * dcPrevOutL;
                    dcPrevInL = rawL; dcPrevOutL = fltL;
                    double fltR = rawR - dcPrevInR + 0.995 * dcPrevOutR;
                    dcPrevInR = rawR; dcPrevOutR = fltR;
                    l = Math.Max(-1.0, Math.Min(1.0, fltL));
                    r = Math.Max(-1.0, Math.Min(1.0, fltR));
                }
                int free = (rPos - wPos - 1) & 0x7FFF;
                if(free >= 4)
                {
                    short pcmL = (short)(l * 24000.0);
                    short pcmR = (short)(r * 24000.0);
                    audioRing[wPos & 0x7FFF] = (byte)(pcmL & 0xFF);
                    audioRing[(wPos + 1) & 0x7FFF] = (byte)(pcmL >> 8);
                    audioRing[(wPos + 2) & 0x7FFF] = (byte)(pcmR & 0xFF);
                    audioRing[(wPos + 3) & 0x7FFF] = (byte)(pcmR >> 8);
                    wPos = (wPos + 4) & 0x7FFF;
                    enqueued += 4;
                }
            }
            if(enqueued > 0)
            {
                Volatile.Write(ref audioWritePos, wPos);
                if(((wPos - rPos) & 0x7FFF) >= 512) audioReady.Set();
            }

            // VDP Scanline + VBlank/HBlank IRQs
            scanlineCycleAccum += cycles;
            while(scanlineCycleAccum >= CyclesPerScanline)
            {
                scanlineCycleAccum -= CyclesPerScanline;
                joypad.TickScanline();
                bool vblank = vdp.StepScanline();
                if(vdp.ConsumeVBlankIrq())
                {
                    cpu?.RaiseInterrupt(6);
                }
                if(vdp.ConsumeHBlankIrq())
                {
                    cpu?.RaiseInterrupt(4);
                }
                if(vblank)
                {
                    z80.TriggerVBlankIrq();
                    vdp.WriteTelemetryFramePacket(
                        tripleBufs[writeIdx],
                        ym.GetTelemetry(),
                        psg.GetTelemetry(),
                        joypad.GetButtonState(0),
                        joypad.GetButtonState(1)
                    );
                    writeIdx = Interlocked.Exchange(ref readyIdx, writeIdx);
                    frameReady.Set();
                }
            }
        }

        // --- IBytePeripheral (Renode SystemBus fallback) ---
        public byte ReadByte(long offset) => Read8((uint)offset);
        public void WriteByte(long offset, byte value) => Write8((uint)offset, value);
        public void Reset() => ResetSystem();

        // --- IM68kBus (Fast-path Big-Endian 24-bit bus) ---
        private uint MapRomAddr(uint addr)
        {
            if(romLength <= 0x400000u) return addr;
            return ((uint)ssf2Banks[(addr >> 19) & 7] << 19) | (addr & 0x7FFFFu);
        }

        public byte Read8(uint addr)
        {
            addr &= 0x00FFFFFFu;
            if(addr < 0x400000u)
            {
                if(sramEnabled && addr >= 0x200000u) return sram[addr & 0xFFFFu];
                uint phys = MapRomAddr(addr);
                return phys < romLength ? rom[phys] : (byte)0xFF;
            }
            if(addr >= 0xE00000u) return wram[addr & 0xFFFFu];
            if(addr >= 0xA00000u && addr <= 0xA0FFFFu) return z80.Read68kWindow((ushort)(addr & 0xFFFFu));
            if(addr == 0xA10000u || addr == 0xA10001u) return regionByte; // Auto-detected JP/US/EU region
            if(addr == 0xA10002u || addr == 0xA10003u) return joypad.ReadData(0);
            if(addr == 0xA10004u || addr == 0xA10005u) return joypad.ReadData(1);
            if(addr == 0xA10008u || addr == 0xA10009u) return joypad.ReadCtrl(0);
            if(addr == 0xA1000Au || addr == 0xA1000Bu) return joypad.ReadCtrl(1);
            if(addr == 0xA11100u) return (byte)(z80.BusGranted ? 0x00 : 0x01);
            if(addr == 0xA11101u) return 0x00;
            if(addr >= 0xC00000u && addr <= 0xC0001Fu)
            {
                ushort w = ReadVdp16(addr & 0xFEu);
                return (addr & 1) == 0 ? (byte)(w >> 8) : (byte)(w & 0xFF);
            }
            return 0xFF;
        }

        public ushort Read16(uint addr)
        {
            addr &= 0x00FFFFFEu;
            if(addr < 0x400000u)
            {
                if(sramEnabled && addr >= 0x200000u)
                {
                    uint sOff = addr & 0xFFFFu;
                    return (ushort)((sram[sOff] << 8) | sram[(sOff + 1) & 0xFFFFu]);
                }
                uint phys = MapRomAddr(addr);
                if(phys + 1 < romLength) return (ushort)((rom[phys] << 8) | rom[phys + 1]);
                return 0xFFFF;
            }
            if(addr >= 0xE00000u)
            {
                uint off = addr & 0xFFFFu;
                return (ushort)((wram[off] << 8) | wram[(off + 1) & 0xFFFFu]);
            }
            if(addr >= 0xC00000u && addr <= 0xC0001Fu) return ReadVdp16(addr);
            if(addr >= 0xA00000u && addr <= 0xA0FFFFu)
            {
                byte b = z80.Read68kWindow((ushort)(addr & 0xFFFFu));
                return (ushort)((b << 8) | b);
            }
            if(addr == 0xA11100u) return (ushort)(z80.BusGranted ? 0x0000 : 0x0100);
            return (ushort)((Read8(addr) << 8) | Read8(addr + 1));
        }

        public uint Read32(uint addr) => ((uint)Read16(addr) << 16) | Read16(addr + 2);

        public void Write8(uint addr, byte val)
        {
            addr &= 0x00FFFFFFu;
            if(addr >= 0xE00000u) { wram[addr & 0xFFFFu] = val; return; }
            if(sramEnabled && addr >= 0x200000u && addr <= 0x3FFFFFu) { sram[addr & 0xFFFFu] = val; return; }
            if(addr == 0xA130F1u) { sramEnabled = (val & 0x01) != 0; return; }
            if(addr >= 0xA130F3u && addr <= 0xA130FFu && (addr & 1u) != 0)
            {
                ssf2Banks[((addr - 0xA130F1u) >> 1) & 7] = (byte)(val & 0x3F);
                return;
            }
            if(addr >= 0xA00000u && addr <= 0xA0FFFFu) { z80.Write68kWindow((ushort)(addr & 0xFFFFu), val); return; }
            if(addr == 0xA10002u || addr == 0xA10003u) { joypad.WriteData(0, val); return; }
            if(addr == 0xA10004u || addr == 0xA10005u) { joypad.WriteData(1, val); return; }
            if(addr == 0xA10008u || addr == 0xA10009u) { joypad.WriteCtrl(0, val); return; }
            if(addr == 0xA1000Au || addr == 0xA1000Bu) { joypad.WriteCtrl(1, val); return; }
            if(addr == 0xA11100u) { z80.WriteBusReq(val != 0); return; }
            if(addr == 0xA11200u) { z80.WriteReset(val != 0); return; }
            if(addr == 0xA14000u) { tmssUnlocked = true; return; }
            if(addr >= 0xC00010u && addr <= 0xC00017u && (addr & 1u) != 0) { psg.Write(val); return; }
            if(addr >= 0xC00000u && addr <= 0xC0000Fu) { WriteVdp16(addr & 0xFEu, (ushort)((val << 8) | val)); }
        }

        public void Write16(uint addr, ushort val)
        {
            addr &= 0x00FFFFFEu;
            if(addr >= 0xE00000u)
            {
                uint off = addr & 0xFFFFu;
                wram[off] = (byte)(val >> 8);
                wram[(off + 1) & 0xFFFFu] = (byte)val;
                return;
            }
            if(addr >= 0xA00000u && addr <= 0xA0FFFFu) { z80.Write68kWindow((ushort)(addr & 0xFFFFu), (byte)(val >> 8)); return; }
            if(addr >= 0xC00000u && addr <= 0xC0001Eu) { WriteVdp16(addr, val); return; }
            if(addr == 0xA11100u) { z80.WriteBusReq((val & 0x0100) != 0); return; }
            if(addr == 0xA11200u) { z80.WriteReset((val & 0x0100) != 0); return; }
            if(addr == 0xA14000u || addr == 0xA14002u) { tmssUnlocked = true; return; }
            Write8(addr, (byte)(val >> 8));
            Write8(addr + 1, (byte)val);
        }

        public void Write32(uint addr, uint val)
        {
            Write16(addr, (ushort)(val >> 16));
            Write16(addr + 2, (ushort)val);
        }

        private ushort ReadVdp16(uint addr)
        {
            uint reg = addr & 0x1Eu;
            if(reg <= 0x02u) return vdp.ReadData16();
            if(reg <= 0x06u) return vdp.ReadControl16();
            if(reg <= 0x0Eu) return vdp.ReadHvCounter16();
            return 0xFFFF;
        }

        private void WriteVdp16(uint addr, ushort val)
        {
            uint reg = addr & 0x1Eu;
            if(reg <= 0x02u) vdp.WriteData16(val);
            else if(reg <= 0x06u) vdp.WriteControl16(val);
            else if(reg >= 0x10u && reg <= 0x16u) psg.Write((byte)(val & 0xFF));
        }

        public void Dispose()
        {
            running = false;
            try { tcpServer?.Stop(); } catch { }
            try { audioStream?.Close(); } catch { }
            try { if(audioProc != null && !audioProc.HasExited) audioProc.Kill(); } catch { }
        }
    }
}
