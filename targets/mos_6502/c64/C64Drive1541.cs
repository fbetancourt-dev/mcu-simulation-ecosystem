using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Storage
{
    /// <summary>
    /// Commodore 1541 Floppy Disk Drive (IEC Serial Bus, Device #8).
    /// Supports 35-track .d64 disk images (174,848 bytes), BAM/directory parsing,
    /// and Commodore DOS file loading ($ directory + PRG/SEQ chain reader).
    /// </summary>
    public class C64Drive1541 : IBytePeripheral, IKnownSize
    {
        public C64Drive1541(IMachine machine)
        {
            Reset();
        }

        public long Size => 0x10;
        public byte DeviceNumber { get; set; } = 8;
        public bool RealisticDelay { get; set; } = true;
        public bool DiskLoaded => d64Image != null && d64Image.Length > 0;
        public int CurrentTrack { get; private set; } = 18;
        public bool ActivityLed { get; private set; }

        public void Reset()
        {
            CurrentTrack = 18; // Directory track
            ActivityLed = false;
            atnIn = false;
            clkOut = true;
            dataOut = true;
        }

        public void LoadD64(string path)
        {
            d64Path = path;
            d64Image = File.ReadAllBytes(path);
            CurrentTrack = 18;
            channels.Clear();
            this.Log(LogLevel.Info, "1541 Drive #{0}: Loaded {1} ({2} bytes)", DeviceNumber, path, d64Image.Length);
        }

        public int ComputeTransferCycles(int byteCount)
        {
            if(!RealisticDelay || byteCount <= 0) return 0;
            // Authentic 1541 IEC speed (~550 B/s => ~1800 cycles/byte at 1.00 MHz)
            return Math.Min(45000000, Math.Max(40000, byteCount * 1800));
        }

        public int ComputeByteCycles()
        {
            return RealisticDelay ? 1800 : 0;
        }

        public int ComputeCommandCycles()
        {
            return RealisticDelay ? 35000 : 0;
        }

        private static int SectorsInTrack(int track)
        {
            if(track >= 1 && track <= 17) return 21;
            if(track >= 18 && track <= 24) return 19;
            if(track >= 25 && track <= 30) return 18;
            if(track >= 31 && track <= 40) return 17;
            return 0;
        }

        private int SectorOffset(int track, int sector)
        {
            if(track < 1 || track > 40 || sector < 0 || sector >= SectorsInTrack(track))
            {
                return -1;
            }
            int idx = 0;
            for(int t = 1; t < track; t++)
            {
                idx += SectorsInTrack(t);
            }
            idx += sector;
            int off = idx * 256;
            return (d64Image != null && off + 256 <= d64Image.Length) ? off : -1;
        }

        private byte[] ReadSector(int track, int sector)
        {
            int off = SectorOffset(track, sector);
            if(off < 0) return null;
            CurrentTrack = track;
            byte[] sec = new byte[256];
            Array.Copy(d64Image, off, sec, 0, 256);
            return sec;
        }

        public byte[] BuildDirectoryPrg(ushort loadAddr = 0x0801)
        {
            if(!DiskLoaded) return null;
            byte[] bam = ReadSector(18, 0);
            if(bam == null) return null;

            var prg = new List<byte>();
            ushort ptr = loadAddr;

            void AddBasicLine(ushort lineNum, byte[] textBytes)
            {
                ushort nextPtr = (ushort)(ptr + 4 + textBytes.Length + 1);
                prg.Add((byte)(nextPtr & 0xFF));
                prg.Add((byte)(nextPtr >> 8));
                prg.Add((byte)(lineNum & 0xFF));
                prg.Add((byte)(lineNum >> 8));
                prg.AddRange(textBytes);
                prg.Add(0x00);
                ptr = nextPtr;
            }

            // Disk header line: 0 "<DISK NAME>    " ID 2A
            var hdr = new List<byte> { 0x12, (byte)'"' };
            for(int i = 0; i < 16; i++)
            {
                byte c = bam[0x90 + i];
                hdr.Add(c == 0xA0 ? (byte)' ' : c);
            }
            hdr.Add((byte)'"');
            hdr.Add((byte)' ');
            for(int i = 0; i < 5; i++)
            {
                byte c = bam[0xA2 + i];
                hdr.Add(c == 0xA0 ? (byte)' ' : c);
            }
            AddBasicLine(0, hdr.ToArray());

            int freeBlocks = 0;
            for(int t = 1; t <= 35; t++)
            {
                if(t == 18) continue;
                freeBlocks += bam[4 * t];
            }

            int trk = bam[0];
            int sec = bam[1];
            int guard = 0;
            while(trk != 0 && guard++ < 64)
            {
                byte[] dir = ReadSector(trk, sec);
                if(dir == null) break;
                for(int slot = 0; slot < 8; slot++)
                {
                    int off = slot * 32;
                    byte ftype = dir[off + 2];
                    if((ftype & 0x07) == 0) continue;
                    int blocks = dir[off + 30] | (dir[off + 31] << 8);
                    var line = new List<byte>();
                    string pad = blocks < 10 ? "   " : (blocks < 100 ? "  " : (blocks < 1000 ? " " : ""));
                    foreach(char ch in pad) line.Add((byte)ch);
                    line.Add((byte)'"');
                    for(int i = 0; i < 16; i++)
                    {
                        byte c = dir[off + 5 + i];
                        line.Add(c == 0xA0 ? (byte)' ' : c);
                    }
                    line.Add((byte)'"');
                    string kind = (ftype & 0x07) switch
                    {
                        1 => " SEQ",
                        2 => " PRG",
                        3 => " USR",
                        4 => " REL",
                        _ => " DEL",
                    };
                    foreach(char ch in kind) line.Add((byte)ch);
                    AddBasicLine((ushort)blocks, line.ToArray());
                }
                trk = dir[0];
                sec = dir[1];
            }

            var footer = Encoding.ASCII.GetBytes("BLOCKS FREE.");
            AddBasicLine((ushort)freeBlocks, footer);
            prg.Add(0x00);
            prg.Add(0x00);
            return prg.ToArray();
        }

        private static bool MatchPattern(string pattern, string candidate)
        {
            if(string.IsNullOrEmpty(pattern) || pattern == "*") return true;
            int pi = 0, ci = 0;
            while(pi < pattern.Length && ci < candidate.Length)
            {
                if(pattern[pi] == '*') return true;
                if(pattern[pi] == '?' || pattern[pi] == candidate[ci])
                {
                    pi++;
                    ci++;
                    continue;
                }
                return false;
            }
            while(pi < pattern.Length && pattern[pi] == '*') pi++;
            return pi == pattern.Length && ci == candidate.Length;
        }

        public bool TryLoadFile(string rawPattern, out ushort fileLoadAddr, out byte[] payload)
        {
            fileLoadAddr = 0x0801;
            payload = null;
            if(!DiskLoaded) return false;

            string pattern = (rawPattern ?? "*").Trim();
            int colon = pattern.IndexOf(':');
            if(colon >= 0) pattern = pattern.Substring(colon + 1);
            int comma = pattern.IndexOf(',');
            if(comma >= 0) pattern = pattern.Substring(0, comma);
            if(string.IsNullOrEmpty(pattern)) pattern = "*";

            byte[] bam = ReadSector(18, 0);
            if(bam == null) return false;
            int trk = bam[0];
            int sec = bam[1];
            int guard = 0;

            while(trk != 0 && guard++ < 64)
            {
                byte[] dir = ReadSector(trk, sec);
                if(dir == null) break;
                for(int slot = 0; slot < 8; slot++)
                {
                    int off = slot * 32;
                    byte ftype = dir[off + 2];
                    if((ftype & 0x07) == 0) continue; // Scratched/empty
                    int startTrk = dir[off + 3];
                    int startSec = dir[off + 4];
                    if(startTrk == 0) continue;

                    var sb = new StringBuilder(16);
                    for(int i = 0; i < 16; i++)
                    {
                        byte c = dir[off + 5 + i];
                        if(c == 0xA0 || c == 0x00) break;
                        sb.Append((char)c);
                    }
                    string fname = sb.ToString();
                    if(!MatchPattern(pattern, fname)) continue;

                    // Follow sector chain
                    var raw = new List<byte>();
                    int ft = startTrk;
                    int fs = startSec;
                    int chainGuard = 0;
                    while(ft != 0 && chainGuard++ < 800)
                    {
                        byte[] sdata = ReadSector(ft, fs);
                        if(sdata == null) break;
                        int nextTrk = sdata[0];
                        int nextSec = sdata[1];
                        int dataBytes = (nextTrk == 0) ? Math.Max(0, nextSec - 1) : 254;
                        dataBytes = Math.Min(dataBytes, 254);
                        for(int i = 0; i < dataBytes; i++)
                        {
                            raw.Add(sdata[2 + i]);
                        }
                        ft = nextTrk;
                        fs = nextSec;
                    }
                    if(raw.Count < 2) return false;
                    fileLoadAddr = (ushort)(raw[0] | (raw[1] << 8));
                    payload = new byte[raw.Count - 2];
                    raw.CopyTo(2, payload, 0, payload.Length);
                    ActivityLed = false;
                    return true;
                }
                trk = dir[0];
                sec = dir[1];
            }
            return false;
        }

        public void SetIecLines(bool atn, bool clkIn, bool dataIn)
        {
            atnIn = atn;
            ActivityLed = atn && DiskLoaded;
        }

        public byte ReadByte(long offset)
        {
            return (byte)((clkOut ? 0x40 : 0x00) | (dataOut ? 0x80 : 0x00) | (ActivityLed ? 0x01 : 0x00));
        }

        public void WriteByte(long offset, byte value)
        {
            atnIn = (value & 0x08) != 0;
            ActivityLed = atnIn && DiskLoaded;
        }

        private sealed class DosChannel
        {
            public bool IsWrite;
            public bool IsCommand;
            public bool IsBuffer;
            public bool CollectingName;
            public string FileName;
            public byte FileType;
            public byte[] ReadBuf;
            public int ReadPos;
            public List<byte> WriteBuf;
        }

        private bool iecActive;
        private bool iecTalking;
        private int iecChannel;
        private readonly List<byte> iecNameBuf = new List<byte>();

        public bool IecListen(byte devByte)
        {
            int dev = devByte & 0x1F;
            iecActive = (dev == DeviceNumber) && DiskLoaded;
            iecTalking = false;
            return iecActive;
        }

        public bool IecTalk(byte devByte)
        {
            int dev = devByte & 0x1F;
            iecActive = (dev == DeviceNumber) && DiskLoaded;
            iecTalking = iecActive;
            return iecActive;
        }

        public bool IecSecond(byte cmdByte)
        {
            if(!iecActive) return false;
            int mode = cmdByte & 0xF0;
            int ch = cmdByte & 0x0F;
            iecChannel = ch;
            if(mode == 0xF0)
            {
                iecNameBuf.Clear();
                channels[ch] = new DosChannel { CollectingName = true, IsCommand = (ch == 15), WriteBuf = new List<byte>() };
            }
            else if(mode == 0xE0)
            {
                CloseChannel(ch);
            }
            return true;
        }

        public bool IecTksa(byte cmdByte)
        {
            if(!iecActive) return false;
            iecChannel = cmdByte & 0x0F;
            iecTalking = true;
            return true;
        }

        public bool IecCiout(byte value, out byte st)
        {
            st = 0x00;
            if(!iecActive) return false;
            if(channels.TryGetValue(iecChannel, out var ch) && ch.CollectingName)
            {
                iecNameBuf.Add(value);
                return true;
            }
            if(iecChannel == 15)
            {
                iecNameBuf.Add(value);
                return true;
            }
            if(ch != null && ch.IsBuffer && ch.ReadBuf != null)
            {
                ch.ReadBuf[ch.ReadPos & 0xFF] = value;
                ch.ReadPos = (ch.ReadPos + 1) & 0xFF;
                return true;
            }
            WriteChannelByte(iecChannel, value);
            return true;
        }

        public bool IecUnlsn()
        {
            if(!iecActive) return false;
            if(iecNameBuf.Count > 0)
            {
                string s = Encoding.ASCII.GetString(iecNameBuf.ToArray()).TrimEnd('\r', '\n');
                iecNameBuf.Clear();
                if(iecChannel == 15)
                {
                    ExecuteDosCommand(s);
                }
                else if(channels.TryGetValue(iecChannel, out var ch) && ch.CollectingName)
                {
                    OpenChannel(iecChannel, s);
                }
            }
            else if(channels.TryGetValue(iecChannel, out var ch) && ch.CollectingName)
            {
                ch.CollectingName = false;
            }
            iecActive = false;
            return true;
        }

        public bool IecUntlk()
        {
            if(!iecActive) return false;
            iecTalking = false;
            iecActive = false;
            return true;
        }

        public bool IecAcptr(out byte value, out byte st)
        {
            value = 0x0D;
            st = 0x40;
            if(!iecActive && !iecTalking) return false;
            if(ReadChannelByte(iecChannel, out value, out bool eof))
            {
                st = eof ? (byte)0x40 : (byte)0x00;
                return true;
            }
            st = 0x42; // Timeout / File not found
            return true;
        }

        private void SetStatus(string msg)
        {
            var b = Encoding.ASCII.GetBytes(msg + "\r");
            channels[15] = new DosChannel { IsCommand = true, ReadBuf = b, ReadPos = 0, WriteBuf = new List<byte>() };
        }

        public void ExecuteDosCommand(string rawCmd)
        {
            string cmd = (rawCmd ?? "").Trim('\r', '\n', ' ');
            if(string.IsNullOrEmpty(cmd))
            {
                SetStatus("00, OK,00,00");
                return;
            }
            int colon = cmd.IndexOf(':');
            string verb = (colon >= 0 ? cmd.Substring(0, colon) : cmd).Trim().ToUpperInvariant();
            string argsStr = (colon >= 0 ? cmd.Substring(colon + 1) : "").Trim();
            string[] toks = argsStr.Split(new[] { ',', ' ' }, StringSplitOptions.RemoveEmptyEntries);

            if((verb == "U1" || verb == "UA" || verb == "B-R") && toks.Length >= 4)
            {
                if(int.TryParse(toks[0], out int chNum) && int.TryParse(toks[2], out int trk) && int.TryParse(toks[3], out int sec))
                {
                    chNum &= 0x0F;
                    byte[] secData = ReadSector(trk, sec);
                    if(secData == null) { SetStatus("66,ILLEGAL TRACK OR SECTOR,00,00"); return; }
                    if(!channels.TryGetValue(chNum, out var ch) || !ch.IsBuffer)
                    {
                        channels[chNum] = new DosChannel { IsBuffer = true, ReadBuf = secData, ReadPos = 0 };
                    }
                    else
                    {
                        Array.Copy(secData, 0, ch.ReadBuf, 0, 256);
                        ch.ReadPos = 0;
                    }
                    SetStatus("00, OK,00,00");
                    return;
                }
            }
            else if((verb == "U2" || verb == "UB" || verb == "B-W") && toks.Length >= 4)
            {
                if(int.TryParse(toks[0], out int chNum) && int.TryParse(toks[2], out int trk) && int.TryParse(toks[3], out int sec))
                {
                    chNum &= 0x0F;
                    int off = SectorOffset(trk, sec);
                    if(off < 0) { SetStatus("66,ILLEGAL TRACK OR SECTOR,00,00"); return; }
                    if(channels.TryGetValue(chNum, out var ch) && ch.ReadBuf != null)
                    {
                        Array.Copy(ch.ReadBuf, 0, d64Image, off, 256);
                        if(!string.IsNullOrEmpty(d64Path)) { try { File.WriteAllBytes(d64Path, d64Image); } catch { } }
                        SetStatus("00, OK,00,00");
                        return;
                    }
                }
            }
            else if(verb == "B-P" && toks.Length >= 2)
            {
                if(int.TryParse(toks[0], out int chNum) && int.TryParse(toks[1], out int pos))
                {
                    chNum &= 0x0F;
                    if(channels.TryGetValue(chNum, out var ch))
                    {
                        ch.ReadPos = pos & 0xFF;
                        SetStatus("00, OK,00,00");
                        return;
                    }
                    SetStatus("70,NO CHANNEL,00,00");
                    return;
                }
            }
            SetStatus("00, OK,00,00");
        }

        public bool OpenChannel(int sa, string rawName)
        {
            sa &= 0x0F;
            if(!DiskLoaded) return false;
            if(sa == 15)
            {
                ExecuteDosCommand(rawName);
                return true;
            }

            string clean = (rawName ?? "").Trim();
            if(clean == "#")
            {
                channels[sa] = new DosChannel { IsBuffer = true, ReadBuf = new byte[256], ReadPos = 0 };
                return true;
            }
            int colon = clean.IndexOf(':');
            if(colon >= 0) clean = clean.Substring(colon + 1);
            var parts = clean.Split(',');
            string fname = parts[0];
            bool isWrite = (sa == 1);
            byte ftype = 0x82; // PRG
            for(int i = 1; i < parts.Length; i++)
            {
                string p = parts[i].ToUpperInvariant();
                if(p == "W") isWrite = true;
                else if(p == "R") isWrite = false;
                else if(p == "S" || p == "SEQ") ftype = 0x81;
                else if(p == "U" || p == "USR") ftype = 0x83;
                else if(p == "P" || p == "PRG") ftype = 0x82;
            }

            if(isWrite)
            {
                channels[sa] = new DosChannel { IsWrite = true, FileName = fname, FileType = ftype, WriteBuf = new List<byte>() };
                return true;
            }

            byte[] data;
            if(fname == "$")
            {
                var dirPrg = BuildDirectoryPrg(0x0801);
                if(dirPrg == null) return false;
                data = new byte[dirPrg.Length + 2];
                data[0] = 0x01;
                data[1] = 0x08;
                Array.Copy(dirPrg, 0, data, 2, dirPrg.Length);
            }
            else
            {
                if(!TryLoadRawChain(fname, out data)) return false;
            }
            channels[sa] = new DosChannel { IsWrite = false, FileName = fname, ReadBuf = data, ReadPos = 0 };
            return true;
        }

        public bool ReadChannelByte(int sa, out byte value, out bool eof)
        {
            sa &= 0x0F;
            value = 0;
            eof = true;
            if(!channels.TryGetValue(sa, out var ch) || ch.IsWrite || ch.ReadBuf == null)
            {
                return false;
            }
            if(ch.ReadPos >= ch.ReadBuf.Length)
            {
                return true;
            }
            value = ch.ReadBuf[ch.ReadPos++];
            eof = ch.ReadPos >= ch.ReadBuf.Length;
            return true;
        }

        public bool WriteChannelByte(int sa, byte value)
        {
            sa &= 0x0F;
            if(!channels.TryGetValue(sa, out var ch)) return false;
            if(ch.IsCommand || ch.IsWrite)
            {
                ch.WriteBuf.Add(value);
                return true;
            }
            return false;
        }

        public void CloseChannel(int sa)
        {
            sa &= 0x0F;
            if(!channels.TryGetValue(sa, out var ch)) return;
            channels.Remove(sa);
            if(ch.IsWrite && ch.WriteBuf != null && !string.IsNullOrEmpty(ch.FileName))
            {
                WriteFileToD64(ch.FileName, ch.FileType, ch.WriteBuf.ToArray());
            }
        }

        public bool SavePrg(string rawName, ushort startAddr, byte[] data)
        {
            if(!DiskLoaded || data == null) return false;
            string fname = (rawName ?? "OUT").Trim();
            int colon = fname.IndexOf(':');
            if(colon >= 0) fname = fname.Substring(colon + 1);
            int comma = fname.IndexOf(',');
            if(comma >= 0) fname = fname.Substring(0, comma);
            var full = new byte[data.Length + 2];
            full[0] = (byte)(startAddr & 0xFF);
            full[1] = (byte)(startAddr >> 8);
            Array.Copy(data, 0, full, 2, data.Length);
            return WriteFileToD64(fname, 0x82, full);
        }

        private bool TryLoadRawChain(string rawPattern, out byte[] rawBytes)
        {
            rawBytes = null;
            if(!DiskLoaded) return false;
            string pattern = (rawPattern ?? "*").Trim();
            int colon = pattern.IndexOf(':');
            if(colon >= 0) pattern = pattern.Substring(colon + 1);
            int comma = pattern.IndexOf(',');
            if(comma >= 0) pattern = pattern.Substring(0, comma);
            if(string.IsNullOrEmpty(pattern)) pattern = "*";

            byte[] bam = ReadSector(18, 0);
            if(bam == null) return false;
            int trk = bam[0];
            int sec = bam[1];
            int guard = 0;

            while(trk != 0 && guard++ < 64)
            {
                byte[] dir = ReadSector(trk, sec);
                if(dir == null) break;
                for(int slot = 0; slot < 8; slot++)
                {
                    int off = slot * 32;
                    byte ftype = dir[off + 2];
                    if((ftype & 0x07) == 0) continue;
                    int startTrk = dir[off + 3];
                    int startSec = dir[off + 4];
                    if(startTrk == 0) continue;

                    var sb = new StringBuilder(16);
                    for(int i = 0; i < 16; i++)
                    {
                        byte c = dir[off + 5 + i];
                        if(c == 0xA0 || c == 0x00) break;
                        sb.Append((char)c);
                    }
                    if(!MatchPattern(pattern, sb.ToString())) continue;

                    var raw = new List<byte>();
                    int ft = startTrk, fs = startSec, chainGuard = 0;
                    while(ft != 0 && chainGuard++ < 800)
                    {
                        byte[] sdata = ReadSector(ft, fs);
                        if(sdata == null) break;
                        int nextTrk = sdata[0], nextSec = sdata[1];
                        int dataBytes = (nextTrk == 0) ? Math.Max(0, nextSec - 1) : 254;
                        dataBytes = Math.Min(dataBytes, 254);
                        for(int i = 0; i < dataBytes; i++) raw.Add(sdata[2 + i]);
                        ft = nextTrk;
                        fs = nextSec;
                    }
                    rawBytes = raw.ToArray();
                    ActivityLed = false;
                    return true;
                }
                trk = dir[0];
                sec = dir[1];
            }
            return false;
        }

        private bool WriteFileToD64(string fname, byte ftype, byte[] data)
        {
            if(!DiskLoaded || data == null || data.Length == 0) return false;
            int bamOff = SectorOffset(18, 0);
            if(bamOff < 0) return false;

            // Allocate free sectors using BAM (tracks 1..35, skipping 18)
            var allocated = new List<(int t, int s)>();
            int needed = (data.Length + 253) / 254;
            for(int t = 1; t <= 35 && allocated.Count < needed; t++)
            {
                if(t == 18) continue;
                int entry = bamOff + 4 * t;
                if(d64Image[entry] == 0) continue;
                int nsec = SectorsInTrack(t);
                for(int s = 0; s < nsec && allocated.Count < needed; s++)
                {
                    int bIdx = entry + 1 + (s >> 3);
                    byte mask = (byte)(1 << (s & 7));
                    if((d64Image[bIdx] & mask) != 0)
                    {
                        d64Image[bIdx] &= (byte)~mask;
                        if(d64Image[entry] > 0) d64Image[entry]--;
                        allocated.Add((t, s));
                    }
                }
            }
            if(allocated.Count < needed) return false;

            for(int i = 0; i < allocated.Count; i++)
            {
                int off = SectorOffset(allocated[i].t, allocated[i].s);
                int srcOff = i * 254;
                int chunk = Math.Min(254, data.Length - srcOff);
                if(i + 1 < allocated.Count)
                {
                    d64Image[off] = (byte)allocated[i + 1].t;
                    d64Image[off + 1] = (byte)allocated[i + 1].s;
                }
                else
                {
                    d64Image[off] = 0;
                    d64Image[off + 1] = (byte)(chunk + 1);
                }
                Array.Copy(data, srcOff, d64Image, off + 2, chunk);
            }

            // Find empty slot in directory track 18
            int dt = d64Image[bamOff], ds = d64Image[bamOff + 1], guard = 0;
            while(dt != 0 && guard++ < 64)
            {
                int dirOff = SectorOffset(dt, ds);
                if(dirOff < 0) break;
                for(int slot = 0; slot < 8; slot++)
                {
                    int so = dirOff + slot * 32;
                    if((d64Image[so + 2] & 0x07) == 0)
                    {
                        d64Image[so + 2] = ftype;
                        d64Image[so + 3] = (byte)allocated[0].t;
                        d64Image[so + 4] = (byte)allocated[0].s;
                        for(int k = 0; k < 16; k++)
                        {
                            d64Image[so + 5 + k] = k < fname.Length ? (byte)fname[k] : (byte)0xA0;
                        }
                        d64Image[so + 30] = (byte)(allocated.Count & 0xFF);
                        d64Image[so + 31] = (byte)(allocated.Count >> 8);
                        if(!string.IsNullOrEmpty(d64Path))
                        {
                            try { File.WriteAllBytes(d64Path, d64Image); } catch { }
                        }
                        return true;
                    }
                }
                dt = d64Image[dirOff];
                ds = d64Image[dirOff + 1];
            }
            return false;
        }

        private byte[] d64Image;
        private string d64Path;
        private readonly Dictionary<int, DosChannel> channels = new Dictionary<int, DosChannel>();
        private bool atnIn;
        private bool clkOut = true;
        private bool dataOut = true;
    }
}
