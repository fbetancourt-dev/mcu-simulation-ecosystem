using System;
using Antmicro.Migrant;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Video
{
    /// <summary>
    /// MOS Technology 6567/6569 VIC-II Video Interface Controller ($D000-$D3FF, 64-byte mirrored).
    /// Supports 47 registers ($00-$2E), raster line tracking, raster compare IRQ,
    /// border/background colors, sprite coordinates/enable, and video mode flags.
    /// </summary>
    public class VicIi6567 : IBytePeripheral, IKnownSize
    {
        public VicIi6567(IMachine machine)
        {
            regs = new byte[0x40];
            IRQ = new GPIO();
            Reset();
            machine.ClockSource.AddClockEntry(new ClockEntry(1, 15700, () => AdvanceRasterLines(1), this, "VIC-II Raster"));
        }

        public long Size => 0x400;
        public GPIO IRQ { get; }
        public Action OnVBlank { get; set; }

        public ushort RasterLine => rasterLine;
        public byte BorderColor => (byte)(regs[0x20] & 0x0F);
        public byte BackgroundColor => (byte)(regs[0x21] & 0x0F);
        public byte BackgroundColor1 => (byte)(regs[0x22] & 0x0F);
        public byte BackgroundColor2 => (byte)(regs[0x23] & 0x0F);
        public byte Control1 => regs[0x11];
        public byte Control2 => regs[0x16];
        public byte MemoryPointers => regs[0x18];
        public byte PeekReg(int index) => (index >= 0 && index < regs.Length) ? regs[index] : (byte)0x00;

        public void Reset()
        {
            lock(syncLock)
            {
                Array.Clear(regs, 0, regs.Length);
                regs[0x11] = 0x1B; // DEN=1, RSEL=1, YSCROLL=3
                regs[0x16] = 0xC8;
                regs[0x18] = 0x14;
                regs[0x20] = 0x0E; // Light blue border
                regs[0x21] = 0x06; // Blue background
                for(int r = 0; r < 200; r++)
                {
                    lineD011[r] = 0x1B;
                    lineD016[r] = 0xC8;
                    lineD018[r] = 0x14;
                    lineBg0[r] = 0x06;
                }
                rasterLine = 0;
                rasterCompare = 0;
                irqStatus = 0x00;
                irqEnable = 0x00;
                IRQ.Unset();
            }
        }

        public void AdvanceRasterLines(int count, ushort totalLines = 263)
        {
            bool vblank = false;
            lock(syncLock)
            {
                for(int i = 0; i < count; i++)
                {
                    rasterLine = (ushort)((rasterLine + 1) % totalLines);
                    if(rasterLine >= 51 && rasterLine < 251 && ((rasterLine - 51) & 7) == 7)
                    {
                        int yBase = (rasterLine - 51) & ~7;
                        byte d11 = regs[0x11];
                        byte d16 = regs[0x16];
                        byte d18 = regs[0x18];
                        byte bg0 = (byte)(regs[0x21] & 0x0F);
                        for(int k = 0; k < 8; k++)
                        {
                            lineD011[yBase + k] = d11;
                            lineD016[yBase + k] = d16;
                            lineD018[yBase + k] = d18;
                            lineBg0[yBase + k] = bg0;
                        }
                    }
                    if(rasterLine == 251) vblank = true;
                    CheckRasterCompareLocked();
                }
            }
            if(vblank) OnVBlank?.Invoke();
        }

        public void AdvanceRasterLine(ushort totalLines = 263)
        {
            AdvanceRasterLines(1, totalLines);
        }

        private void CheckRasterCompareLocked()
        {
            if(rasterLine == rasterCompare)
            {
                irqStatus |= 0x01;
                if((irqEnable & 0x01) != 0)
                {
                    irqStatus |= 0x80;
                    IRQ.Set();
                }
            }
        }

        public byte ReadByte(long offset)
        {
            lock(syncLock)
            {
                int r = (int)(offset & 0x3F);
                switch(r)
                {
                    case 0x11:
                        return (byte)((regs[0x11] & 0x7F) | ((rasterLine & 0x100) != 0 ? 0x80 : 0x00));
                    case 0x12:
                        return (byte)(rasterLine & 0xFF);
                    case 0x19:
                        return (byte)(irqStatus | 0x70);
                    case 0x1A:
                        return (byte)(irqEnable | 0xF0);
                    case 0x1E:
                    case 0x1F:
                    {
                        byte v = regs[r];
                        regs[r] = 0x00; // Reading collision registers clears them
                        return v;
                    }
                    default:
                        return r <= 0x2E ? regs[r] : (byte)0xFF;
                }
            }
        }

        public void WriteByte(long offset, byte value)
        {
            lock(syncLock)
            {
                int r = (int)(offset & 0x3F);
                if(r > 0x2E) return;
                switch(r)
                {
                    case 0x11:
                        regs[0x11] = value;
                        rasterCompare = (ushort)((rasterCompare & 0x00FF) | ((value & 0x80) << 1));
                        CheckRasterCompareLocked();
                        break;
                    case 0x12:
                        rasterCompare = (ushort)((rasterCompare & 0x0100) | value);
                        CheckRasterCompareLocked();
                        break;
                    case 0x13:
                    case 0x14:
                    case 0x1E:
                    case 0x1F:
                        // Read-only light-pen and sprite collision latches ignore CPU writes
                        break;
                    case 0x19:
                        // Write 1 to clear IRQ flags (bits 0..3)
                        irqStatus &= (byte)~(value & 0x0F);
                        if((irqStatus & irqEnable & 0x0F) == 0)
                        {
                            irqStatus &= 0x7F;
                            IRQ.Unset();
                        }
                        break;
                    case 0x1A:
                        irqEnable = (byte)(value & 0x0F);
                        if((irqStatus & irqEnable & 0x0F) != 0)
                        {
                            irqStatus |= 0x80;
                            IRQ.Set();
                        }
                        else
                        {
                            irqStatus &= 0x7F;
                            IRQ.Unset();
                        }
                        break;
                    default:
                        regs[r] = value;
                        break;
                }
                if((r == 0x11 || r == 0x16 || r == 0x18 || r == 0x21) && rasterLine >= 51 && rasterLine < 251)
                {
                    int yBase = (rasterLine - 51) & ~7;
                    byte d11 = regs[0x11];
                    byte d16 = regs[0x16];
                    byte d18 = regs[0x18];
                    byte bg0 = (byte)(regs[0x21] & 0x0F);
                    for(int k = 0; k < 8; k++)
                    {
                        lineD011[yBase + k] = d11;
                        lineD016[yBase + k] = d16;
                        lineD018[yBase + k] = d18;
                        lineBg0[yBase + k] = bg0;
                    }
                }
            }
        }

        public void CopyLineModes(byte[] dst, int offset)
        {
            lock(syncLock)
            {
                Array.Copy(lineD011, 0, dst, offset, 200);
                Array.Copy(lineD016, 0, dst, offset + 200, 200);
                Array.Copy(lineD018, 0, dst, offset + 400, 200);
                Array.Copy(lineBg0, 0, dst, offset + 600, 200);
            }
        }

        private readonly byte[] regs;
        private readonly byte[] lineD011 = new byte[200];
        private readonly byte[] lineD016 = new byte[200];
        private readonly byte[] lineD018 = new byte[200];
        private readonly byte[] lineBg0 = new byte[200];
        private readonly object syncLock = new object();
        private ushort rasterLine;
        private ushort rasterCompare;
        private byte irqStatus;
        private byte irqEnable;
    }
}
