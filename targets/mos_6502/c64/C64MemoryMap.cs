using System;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Threading;
using Antmicro.Migrant;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.CPU;
using Antmicro.Renode.Peripherals.Miscellaneous;
using Antmicro.Renode.Peripherals.Sound;
using Antmicro.Renode.Peripherals.Storage;
using Antmicro.Renode.Peripherals.Video;

namespace Antmicro.Renode.Peripherals.Memory
{
    /// <summary>
    /// Commodore 64 PLA (906114-01) + 64KB RAM + ROMs + I/O Bank Router.
    /// Exposes 6510 port ($0000/$0001) and routes $A000-$FFFF dynamically according to
    /// LORAM (bit 0), HIRAM (bit 1), and CHAREN (bit 2).
    /// </summary>
    public class C64MemoryMap : IBytePeripheral, IKnownSize
    {
        public C64MemoryMap(
            IMachine machine,
            VicIi6567 vic,
            Sid6581 sid,
            Cia6526 cia1,
            Cia6526 cia2,
            C64Reu1750 reu = null)
        {
            this.vic = vic;
            this.sid = sid;
            this.cia1 = cia1;
            this.cia2 = cia2;
            this.reu = reu;
            ram = new byte[0x10000];
            colorRam = new byte[0x400];
            basicRom = new byte[0x2000];
            kernalRom = new byte[0x2000];
            charRom = new byte[0x1000];
            if(this.reu != null)
            {
                this.reu.HostReadRam = addr => ram[addr & 0xFFFF];
                this.reu.HostWriteRam = (addr, val) => ram[addr & 0xFFFF] = val;
            }
            this.vic.OnVBlank = CaptureFrameAtVBlank;
            Reset();
        }

        public long Size => 0x10000;

        public byte PortDdr => portDdr;
        public byte PortData => portData;
        public byte EffectivePort => (byte)((portData & portDdr) | (0x37 & ~portDdr));

        public void Reset()
        {
            lock(syncLock)
            {
                portDdr = 0x00;
                portData = 0x00; // With DDR=0, external pull-ups yield EffectivePort=0x37 (LORAM=1,HIRAM=1,CHAREN=1)
                Array.Fill(colorRam, (byte)0x0E);
            }
        }

        public void LoadBasicRom(string path) { lock(syncLock) LoadSlice(path, basicRom); }
        public void LoadKernalRom(string path) { lock(syncLock) LoadSlice(path, kernalRom); }
        public void LoadCharRom(string path) { lock(syncLock) LoadSlice(path, charRom); }

        /// <summary>
        /// Starts a lightweight binary telemetry server (30 FPS, ~2KB/frame) so the host UI
        /// can render Screen/Color RAM without telnet ASCII polling jitter.
        /// </summary>
        private void CaptureFrameAtVBlank()
        {
            if(!telemetryRunning) return;
            byte[] pkt = tripleBufs[writeIdx];
            int vicBank = ((~cia2.ReadByte(0)) & 0x03) * 0x4000;
            byte d018 = vic.MemoryPointers;
            byte d011 = vic.Control1;
            byte d016 = vic.Control2;
            int screenOff = ((d018 >> 4) & 0x0F) * 0x0400;
            Array.Copy(ram, (vicBank + screenOff) & 0xFC00, pkt, 0, 1000);
            Array.Copy(colorRam, 0, pkt, 1000, 1000);
            pkt[2000] = vic.BorderColor;
            pkt[2001] = vic.BackgroundColor;
            pkt[2002] = d018;
            pkt[2003] = EffectivePort;
            pkt[2004] = cia2.ReadByte(0);
            pkt[2005] = cia2.ReadByte(1);
            pkt[2006] = cia2.ReadByte(3);
            pkt[2007] = sid.MasterVolume;
            for(int s = 0; s < 25; s++) pkt[2008 + s] = sid.PeekReg(s);
            if(reu != null)
            {
                pkt[2033] = reu.Status;
                pkt[2034] = (byte)(reu.C64Base & 0xFF);
                pkt[2035] = (byte)(reu.C64Base >> 8);
                uint ra = reu.ReuAddress;
                pkt[2036] = (byte)(ra & 0xFF);
                pkt[2037] = (byte)((ra >> 8) & 0xFF);
                pkt[2038] = (byte)((ra >> 16) & 0x07);
                pkt[2039] = (byte)(reu.TransferLength & 0xFF);
                pkt[2040] = (byte)(reu.TransferLength >> 8);
                uint dc = (uint)reu.DmaTransferCount;
                pkt[2041] = (byte)(dc & 0xFF);
                pkt[2042] = (byte)((dc >> 8) & 0xFF);
            }
            pkt[2043] = sid.GateTriggerCount;
            pkt[2044] = d011;
            pkt[2045] = d016;
            pkt[2046] = vic.BackgroundColor1;
            pkt[2047] = (byte)((vic.BackgroundColor2 & 0x0F) | ((vicBank >> 14) << 4));
            vic.CopyLineModes(pkt, 10048);

            int bmLine = -1, customChLine = -1;
            for(int y = 0; y < 200; y++)
            {
                if((pkt[10048 + y] & 0x20) != 0 && bmLine < 0) bmLine = y;
                int chSel = (pkt[10048 + 400 + y] >> 1) & 0x07;
                bool isRom = (vicBank == 0x0000 || vicBank == 0x8000) && (chSel == 2 || chSel == 3);
                if(!isRom && customChLine < 0) customChLine = y;
            }
            if(bmLine >= 0)
            {
                int bmOff = ((pkt[10048 + 400 + bmLine] >> 3) & 0x01) * 0x2000;
                Array.Copy(ram, (vicBank + bmOff) & 0xE000, pkt, 2048, 8000);
            }
            else if(customChLine >= 0)
            {
                int chOff = ((pkt[10048 + 400 + customChLine] >> 1) & 0x07) * 0x0800;
                Array.Copy(ram, (vicBank + chOff) & 0xF800, pkt, 2048, 2048);
            }
            else
            {
                int chOff = ((d018 >> 1) & 0x07) * 0x0800;
                Array.Copy(charRom, chOff == 0x1000 ? 0 : 2048, pkt, 2048, 2048);
            }

            for(int i = 0; i <= 16; i++) pkt[10848 + i] = vic.PeekReg(i);
            pkt[10865] = vic.PeekReg(0x15);
            pkt[10866] = vic.PeekReg(0x17);
            pkt[10867] = vic.PeekReg(0x1B);
            pkt[10868] = vic.PeekReg(0x1C);
            pkt[10869] = vic.PeekReg(0x1D);
            pkt[10870] = vic.PeekReg(0x25);
            pkt[10871] = vic.PeekReg(0x26);
            for(int s = 0; s < 8; s++) pkt[10872 + s] = vic.PeekReg(0x27 + s);

            int ptrBase = (vicBank + screenOff + 0x03F8) & 0xFFFF;
            for(int s = 0; s < 8; s++)
            {
                int sprPtr = ram[(ptrBase + s) & 0xFFFF];
                int sprAddr = (vicBank + sprPtr * 64) & 0xFFC0;
                Array.Copy(ram, sprAddr, pkt, 10880 + s * 64, Math.Min(64, 0x10000 - sprAddr));
            }
            writeIdx = Interlocked.Exchange(ref readyIdx, writeIdx);
            frameReady.Set();
        }

        public void StartTelemetryServer(int port)
        {
            StopTelemetryServer();
            telemetryRunning = true;
            telemetryListener = new TcpListener(IPAddress.Loopback, port);
            telemetryListener.Start();
            telemetryThread = new Thread(() =>
            {
                while(telemetryRunning)
                {
                    try
                    {
                        using(var client = telemetryListener.AcceptTcpClient())
                        using(var stream = client.GetStream())
                        {
                            var pkt = new byte[10692];
                            var rxBuf = new byte[256];
                            var keyQueue = new System.Collections.Generic.Queue<byte>();
                            while(telemetryRunning && client.Connected)
                            {
                                // Drain low-latency host commands: [0x01, key], [0x02, port, mask]
                                while(stream.DataAvailable)
                                {
                                    int n = stream.Read(rxBuf, 0, rxBuf.Length);
                                    for(int i = 0; i < n; )
                                    {
                                        byte op = rxBuf[i];
                                        if(op == 0x01 && i + 1 < n)
                                        {
                                            keyQueue.Enqueue(rxBuf[i + 1]);
                                            i += 2;
                                        }
                                        else if(op == 0x02 && i + 2 < n)
                                        {
                                            if(rxBuf[i + 1] == 1) cia1.Joystick1 = rxBuf[i + 2];
                                            else cia1.Joystick2 = rxBuf[i + 2];
                                            i += 3;
                                        }
                                        else if(op == 0x03 && i + 2 < n)
                                        {
                                            sid.WriteByte(rxBuf[i + 1], rxBuf[i + 2]);
                                            i += 3;
                                        }
                                        else if(op == 0x04 && i + 3 < n)
                                        {
                                            // Only drive CIA1 matrix directly when a game overrides the KERNAL IRQ ($EA31)
                                            if(ram[0x0314] != 0x31 || ram[0x0315] != 0xEA)
                                            {
                                                cia1.SetKey(rxBuf[i + 1], rxBuf[i + 2], rxBuf[i + 3] != 0);
                                            }
                                            i += 4;
                                        }
                                        else if(op == 0x05)
                                        {
                                            cia1.ClearMatrix();
                                            i++;
                                        }
                                        else if(op == 0x06 && i + 1 < n)
                                        {
                                            if(drive1541 != null) drive1541.RealisticDelay = rxBuf[i + 1] != 0;
                                            i += 2;
                                        }
                                        else
                                        {
                                            i++;
                                        }
                                    }
                                }
                                if(keyQueue.Count > 0 && ram[0x00C6] == 0)
                                {
                                    int count = Math.Min(keyQueue.Count, 10);
                                    for(int k = 0; k < count; k++)
                                    {
                                        ram[0x0277 + k] = keyQueue.Dequeue();
                                    }
                                    ram[0x00C6] = (byte)count;
                                }

                                if(frameReady.WaitOne(16))
                                {
                                    readIdx = Interlocked.Exchange(ref readyIdx, readIdx);
                                    byte[] sendPkt = tripleBufs[readIdx];
                                    stream.Write(sendPkt, 0, sendPkt.Length);
                                }
                            }
                        }
                    }
                    catch
                    {
                        if(telemetryRunning) Thread.Sleep(50);
                    }
                }
            }) { IsBackground = true };
            telemetryThread.Start();
        }

        public void StopTelemetryServer()
        {
            telemetryRunning = false;
            frameReady.Set();
            try { telemetryListener?.Stop(); } catch { }
            telemetryListener = null;
        }

        public void AttachDrive(C64Drive1541 drive)
        {
            drive1541 = drive;
        }

        public void AttachCpuTrap(Mos6510 cpu)
        {
            if(cpu != null)
            {
                cpu.KernalTrap = TryHandleKernalTrap;
            }
        }

        private string ReadKernalFilename()
        {
            int fnLen = ram[0xB7];
            ushort fnPtr = (ushort)(ram[0xBB] | (ram[0xBC] << 8));
            var sb = new System.Text.StringBuilder(fnLen);
            for(int i = 0; i < fnLen; i++)
            {
                sb.Append((char)ram[(fnPtr + i) & 0xFFFF]);
            }
            return sb.ToString();
        }

        private bool TryHandleKernalTrap(ushort pc, ref byte a, ref byte x, ref byte y, out bool carry, out int delayCycles)
        {
            carry = false;
            delayCycles = 0;
            if((EffectivePort & 0x02) == 0 || drive1541 == null || !drive1541.DiskLoaded)
            {
                return false;
            }

            // Low-level IEC bus traps for Device #8 (1541 direct sector / U1 / B-P access)
            if(pc == 0xED0C) // LISTEN (A = device)
            {
                if((a & 0x1F) == 8)
                {
                    drive1541.IecListen(a);
                    ram[0x90] = 0x00;
                    carry = false;
                    return true;
                }
                return false;
            }
            if(pc == 0xED09) // TALK (A = device)
            {
                if((a & 0x1F) == 8)
                {
                    drive1541.IecTalk(a);
                    ram[0x90] = 0x00;
                    carry = false;
                    return true;
                }
                return false;
            }
            if(pc == 0xEDB9 && drive1541.IecSecond(a)) // SECOND
            {
                ram[0x90] = 0x00;
                carry = false;
                return true;
            }
            if(pc == 0xEDC7 && drive1541.IecTksa(a)) // TKSA
            {
                ram[0x90] = 0x00;
                carry = false;
                return true;
            }
            if(pc == 0xEDDD && drive1541.IecCiout(a, out byte cioutSt)) // CIOUT
            {
                ram[0x90] = cioutSt;
                carry = false;
                return true;
            }
            if(pc == 0xEDFE && drive1541.IecUnlsn()) // UNLSN
            {
                delayCycles = drive1541.ComputeCommandCycles();
                ram[0x90] = 0x00;
                carry = false;
                return true;
            }
            if(pc == 0xEDEF && drive1541.IecUntlk()) // UNTLK
            {
                ram[0x90] = 0x00;
                carry = false;
                return true;
            }
            if(pc == 0xEE13 && drive1541.IecAcptr(out byte acptrByte, out byte acptrSt)) // ACPTR
            {
                delayCycles = drive1541.ComputeByteCycles();
                a = acptrByte;
                ram[0x90] |= acptrSt;
                carry = false;
                return true;
            }

            // $F4A5: KERNAL serial LOAD (Device #8)
            if(pc == 0xF4A5 && ram[0xBA] == 8 && ram[0x93] == 0)
            {
                string fname = ReadKernalFilename();
                byte sa = ram[0xB9];
                ushort reqAddr = (ushort)(ram[0xC3] | (ram[0xC4] << 8));

                ushort destAddr;
                byte[] payload;
                if(fname == "$")
                {
                    destAddr = (sa == 0) ? reqAddr : (ushort)0x0801;
                    payload = drive1541.BuildDirectoryPrg(destAddr);
                    if(payload == null)
                    {
                        carry = true;
                        a = 0x04;
                        return true;
                    }
                }
                else
                {
                    if(!drive1541.TryLoadFile(fname, out ushort fileAddr, out payload))
                    {
                        carry = true;
                        a = 0x04; // FILE NOT FOUND
                        return true;
                    }
                    destAddr = (sa == 0) ? reqAddr : fileAddr;
                }

                int endAddr = Math.Min(0x10000, destAddr + payload.Length);
                delayCycles = drive1541.ComputeTransferCycles(endAddr - destAddr);
                Array.Copy(payload, 0, ram, destAddr, endAddr - destAddr);
                ram[0xAE] = (byte)(endAddr & 0xFF);
                ram[0xAF] = (byte)((endAddr >> 8) & 0xFF);
                ram[0x90] = 0x40; // EOI OK
                x = ram[0xAE];
                y = ram[0xAF];
                a = 0x00;
                carry = false;
                return true;
            }

            // $F3D5: KERNAL serial OPEN (Device #8)
            if(pc == 0xF3D5 && ram[0xBA] == 8)
            {
                string fname = ReadKernalFilename();
                bool ok = drive1541.OpenChannel(ram[0xB9], fname);
                delayCycles = drive1541.ComputeCommandCycles();
                ram[0x90] = ok ? (byte)0x00 : (byte)0x80;
                carry = !ok;
                a = ok ? (byte)0x00 : (byte)0x04;
                return true;
            }

            // $F642: KERNAL serial CLOSE (Device #8)
            if(pc == 0xF642 && ram[0xBA] == 8)
            {
                drive1541.CloseChannel(ram[0xB9]);
                ram[0x90] = 0x00;
                carry = false;
                return true;
            }

            // $F157: KERNAL CHRIN / BASIN when current input device ($99) == 8
            if(pc == 0xF157 && ram[0x99] == 8)
            {
                if(drive1541.ReadChannelByte(ram[0xB9], out byte val, out bool eof))
                {
                    delayCycles = drive1541.ComputeByteCycles();
                    a = val;
                    ram[0x90] = eof ? (byte)0x40 : (byte)0x00;
                    carry = false;
                    return true;
                }
                ram[0x90] = 0x42;
                carry = true;
                return true;
            }

            // $F1CA: KERNAL CHROUT / BSOUT when current output device ($9A) == 8
            if(pc == 0xF1CA && ram[0x9A] == 8)
            {
                bool ok = drive1541.WriteChannelByte(ram[0xB9], a);
                ram[0x90] = ok ? (byte)0x00 : (byte)0x80;
                carry = !ok;
                return true;
            }

            // $F5ED: KERNAL SAVE (Device #8)
            if(pc == 0xF5ED && ram[0xBA] == 8)
            {
                string fname = ReadKernalFilename();
                ushort startAddr = (ushort)(ram[0xC1] | (ram[0xC2] << 8));
                ushort endAddr = (ushort)(ram[0xAE] | (ram[0xAF] << 8));
                int len = Math.Max(0, endAddr - startAddr);
                byte[] buf = new byte[len];
                if(len > 0) Array.Copy(ram, startAddr, buf, 0, Math.Min(len, 0x10000 - startAddr));
                bool ok = drive1541.SavePrg(fname, startAddr, buf);
                ram[0x90] = ok ? (byte)0x00 : (byte)0x80;
                carry = !ok;
                a = ok ? (byte)0x00 : (byte)0x05;
                return true;
            }

            return false;
        }

        private static void LoadSlice(string path, byte[] dst)
        {
            byte[] data = File.ReadAllBytes(path);
            Array.Copy(data, 0, dst, 0, Math.Min(data.Length, dst.Length));
        }

        public byte ReadByte(long offset)
        {
            int addr = (int)(offset & 0xFFFF);
            if(addr == 0x0000) return portDdr;
            if(addr == 0x0001) return EffectivePort;

            byte cfg = (byte)(EffectivePort & 0x07);
            bool loram = (cfg & 0x01) != 0;
            bool hiram = (cfg & 0x02) != 0;
            bool charen = (cfg & 0x04) != 0;

            if(addr >= 0xA000 && addr <= 0xBFFF && loram && hiram)
            {
                return basicRom[addr - 0xA000];
            }
            if(addr >= 0xE000 && hiram)
            {
                return kernalRom[addr - 0xE000];
            }
            if(addr >= 0xD000 && addr <= 0xDFFF && (loram || hiram))
            {
                if(!charen)
                {
                    return charRom[addr - 0xD000];
                }
                if(addr < 0xD400) return vic.ReadByte(addr - 0xD000);
                if(addr < 0xD800) return sid.ReadByte(addr - 0xD400);
                if(addr < 0xDC00) return (byte)(colorRam[addr - 0xD800] | 0xF0);
                if(addr < 0xDD00) return cia1.ReadByte(addr - 0xDC00);
                if(addr < 0xDE00) return cia2.ReadByte(addr - 0xDD00);
                if(addr >= 0xDF00 && reu != null) return reu.ReadByte(addr - 0xDF00);
                return 0xFF;
            }
            return ram[addr];
        }

        public void WriteByte(long offset, byte value)
        {
            int addr = (int)(offset & 0xFFFF);
            if(addr == 0x0000) { portDdr = value; return; }
            if(addr == 0x0001) { portData = value; return; }

            byte cfg = (byte)(EffectivePort & 0x07);
            bool loram = (cfg & 0x01) != 0;
            bool hiram = (cfg & 0x02) != 0;
            bool charen = (cfg & 0x04) != 0;

            if(addr >= 0xD000 && addr <= 0xDFFF && (loram || hiram) && charen)
            {
                if(addr < 0xD400) { vic.WriteByte(addr - 0xD000, value); return; }
                if(addr < 0xD800) { sid.WriteByte(addr - 0xD400, value); return; }
                if(addr < 0xDC00) { colorRam[addr - 0xD800] = (byte)(value & 0x0F); return; }
                if(addr < 0xDD00) { cia1.WriteByte(addr - 0xDC00, value); return; }
                if(addr < 0xDE00) { cia2.WriteByte(addr - 0xDD00, value); return; }
                if(addr >= 0xDF00 && reu != null) { reu.WriteByte(addr - 0xDF00, value); return; }
                return;
            }
            ram[addr] = value;
        }

        private readonly VicIi6567 vic;
        private readonly Sid6581 sid;
        private readonly Cia6526 cia1;
        private readonly Cia6526 cia2;
        private readonly C64Reu1750 reu;
        private C64Drive1541 drive1541;
        private readonly byte[] ram;
        private readonly byte[] colorRam;
        private readonly byte[] basicRom;
        private readonly byte[] kernalRom;
        private readonly byte[] charRom;
        private readonly object syncLock = new object();
        private byte portDdr;
        private byte portData;
        private readonly byte[][] tripleBufs = { new byte[11392], new byte[11392], new byte[11392] };
        private int writeIdx = 0;
        private int readyIdx = 1;
        private int readIdx = 2;
        [Transient]
        private readonly AutoResetEvent frameReady = new AutoResetEvent(false);
        [Transient]
        private TcpListener telemetryListener;
        [Transient]
        private Thread telemetryThread;
        [Transient]
        private volatile bool telemetryRunning;
    }
}
