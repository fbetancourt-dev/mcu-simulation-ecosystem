using System;
using Antmicro.Migrant;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    /// <summary>
    /// MOS Technology 6526 CIA (Complex Interface Adapter) for Commodore 64.
    /// Supports CIA1 ($DC00: 8x8 Keyboard matrix + Joystick 1/2 + System 60Hz Timer IRQ)
    /// and CIA2 ($DD00: VIC-II 16KB bank + IEC serial + User Port + NMI).
    /// </summary>
    public class Cia6526 : IBytePeripheral, IKnownSize
    {
        public Cia6526(IMachine machine)
        {
            IRQ = new GPIO();
            keyMatrix = new byte[8];
            Reset();
            machine.ClockSource.AddClockEntry(new ClockEntry(17045, 1022727, () => TickTimer(17045), this, "CIA-6526 Timer"));
        }

        public long Size => 0x100;
        public GPIO IRQ { get; }

        public byte PortAOut => pra;
        public byte PortBOut => prb;
        public byte Joystick1 { get; set; } = 0xFF; // Active-low bits: Up,Down,Left,Right,Fire
        public byte Joystick2 { get; set; } = 0xFF;

        public void Reset()
        {
            lock(syncLock)
            {
                pra = 0xFF;
                prb = 0xFF;
                ddra = 0x00;
                ddrb = 0x00;
                taLatch = 0xFFFF;
                tbLatch = 0xFFFF;
                taCounter = 0xFFFF;
                tbCounter = 0xFFFF;
                icrData = 0x00;
                icrMask = 0x00;
                cra = 0x00;
                crb = 0x00;
                sdr = 0x00;
                Array.Fill(keyMatrix, (byte)0xFF);
                IRQ.Unset();
            }
        }

        public void SetKey(int row, int col, bool pressed)
        {
            if(row < 0 || row > 7 || col < 0 || col > 7) return;
            lock(syncLock)
            {
                if(pressed) keyMatrix[row] &= (byte)~(1 << col);
                else keyMatrix[row] |= (byte)(1 << col);
            }
        }

        public void ClearMatrix()
        {
            lock(syncLock)
            {
                Array.Fill(keyMatrix, (byte)0xFF);
            }
        }

        public void TickTimer(uint cycles = 1)
        {
            lock(syncLock)
            {
                bool fireIrq = false;
                if((cra & 0x01) != 0)
                {
                    if(taCounter <= cycles)
                    {
                        taCounter = taLatch;
                        icrData |= 0x01;
                        if((cra & 0x08) != 0) cra &= 0xFE; // one-shot
                        if((icrMask & 0x01) != 0) { icrData |= 0x80; fireIrq = true; }
                    }
                    else taCounter -= (ushort)cycles;
                }
                if((crb & 0x01) != 0)
                {
                    if(tbCounter <= cycles)
                    {
                        tbCounter = tbLatch;
                        icrData |= 0x02;
                        if((crb & 0x08) != 0) crb &= 0xFE;
                        if((icrMask & 0x02) != 0) { icrData |= 0x80; fireIrq = true; }
                    }
                    else tbCounter -= (ushort)cycles;
                }
                if(fireIrq) IRQ.Set();
            }
        }

        public byte ReadByte(long offset)
        {
            lock(syncLock)
            {
                switch(offset & 0x0F)
                {
                    case 0x00: return (byte)((pra & ddra) | (Joystick2 & ~ddra));
                    case 0x01:
                    {
                        byte rowSelect = (byte)(pra | ~ddra);
                        byte cols = Joystick1;
                        for(int r = 0; r < 8; r++)
                        {
                            if((rowSelect & (1 << r)) == 0) cols &= keyMatrix[r];
                        }
                        return (byte)((prb & ddrb) | (cols & ~ddrb));
                    }
                    case 0x02: return ddra;
                    case 0x03: return ddrb;
                    case 0x04: return (byte)(taCounter & 0xFF);
                    case 0x05: return (byte)(taCounter >> 8);
                    case 0x06: return (byte)(tbCounter & 0xFF);
                    case 0x07: return (byte)(tbCounter >> 8);
                    case 0x08: return tod10ths;
                    case 0x09: return todSec;
                    case 0x0A: return todMin;
                    case 0x0B: return todHr;
                    case 0x0C: return sdr;
                    case 0x0D:
                    {
                        byte val = icrData;
                        icrData = 0x00;
                        IRQ.Unset();
                        return val;
                    }
                    case 0x0E: return cra;
                    case 0x0F: return crb;
                    default: return 0xFF;
                }
            }
        }

        public void WriteByte(long offset, byte value)
        {
            lock(syncLock)
            {
                switch(offset & 0x0F)
                {
                    case 0x00: pra = value; break;
                    case 0x01: prb = value; break;
                    case 0x02: ddra = value; break;
                    case 0x03: ddrb = value; break;
                    case 0x04: taLatch = (ushort)((taLatch & 0xFF00) | value); break;
                    case 0x05:
                        taLatch = (ushort)((taLatch & 0x00FF) | (value << 8));
                        if((cra & 0x01) == 0) taCounter = taLatch;
                        break;
                    case 0x06: tbLatch = (ushort)((tbLatch & 0xFF00) | value); break;
                    case 0x07:
                        tbLatch = (ushort)((tbLatch & 0x00FF) | (value << 8));
                        if((crb & 0x01) == 0) tbCounter = tbLatch;
                        break;
                    case 0x08: tod10ths = value; break;
                    case 0x09: todSec = value; break;
                    case 0x0A: todMin = value; break;
                    case 0x0B: todHr = value; break;
                    case 0x0C: sdr = value; break;
                    case 0x0D:
                        if((value & 0x80) != 0) icrMask |= (byte)(value & 0x1F);
                        else icrMask &= (byte)~(value & 0x1F);
                        if((icrData & icrMask) != 0) { icrData |= 0x80; IRQ.Set(); }
                        break;
                    case 0x0E:
                        cra = (byte)(value & 0xEF);
                        if((value & 0x10) != 0) taCounter = taLatch;
                        break;
                    case 0x0F:
                        crb = (byte)(value & 0xEF);
                        if((value & 0x10) != 0) tbCounter = tbLatch;
                        break;
                }
            }
        }

        private readonly byte[] keyMatrix;
        private readonly object syncLock = new object();
        private byte pra, prb, ddra, ddrb, icrData, icrMask, cra, crb, sdr;
        private byte tod10ths, todSec, todMin, todHr;
        private ushort taLatch, tbLatch, taCounter, tbCounter;
    }
}
