using System;
using System.Collections.Generic;
using Antmicro.Migrant;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.UART;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    /// <summary>
    /// Motorola MC6821 PIA (Peripheral Interface Adapter) wired as the Apple I
    /// keyboard &amp; display interface decoded across $D000-$D0FF ($D010-$D013 and mirrors e.g. $D0F2).
    ///
    /// $D010 (reg 0): KBD   - Keyboard data (bit 7 always set on Apple I hardware)
    /// $D011 (reg 1): KBDCR - Keyboard control (bit 7 = key ready)
    /// $D012 (reg 2): DSP   - Display data (bit 7 cleared on output, sent to UART analyzer)
    /// $D013 (reg 3): DSPCR - Display control
    /// </summary>
    public class Mc6821Pia : IBytePeripheral, IUART, IKnownSize
    {
        public Mc6821Pia(IMachine machine)
        {
            rxQueue = new Queue<byte>();
            Reset();
        }

        public long Size => 0x100;

        public uint BaudRate => 9600;
        public Bits StopBits => Bits.One;
        public Parity ParityBit => Parity.None;

        [field: Transient]
        public event Action<byte> CharReceived;

        public void Reset()
        {
            lock(syncLock)
            {
                rxQueue.Clear();
                kbdData = 0x80;
                kbdDdr = 0x00;
                kbdCr = 0x00;
                dspData = 0x00;
                dspDdr = 0x00;
                dspCr = 0x00;
                lastWasCr = false;
            }
        }

        public void WriteChar(byte value)
        {
            // Apple I keyboard produces uppercase ASCII with bit 7 set, CR for Enter, '_' for rubout
            lock(syncLock)
            {
                if(value == '\r')
                {
                    lastWasCr = true;
                }
                else if(value == '\n')
                {
                    if(lastWasCr)
                    {
                        lastWasCr = false;
                        return;
                    }
                    value = (byte)'\r';
                }
                else
                {
                    lastWasCr = false;
                }

                if(value == 0x08 || value == 0x7F)
                {
                    value = (byte)'_';
                }
                else if(value >= 'a' && value <= 'z')
                {
                    value = (byte)(value - 'a' + 'A');
                }

                rxQueue.Enqueue((byte)(value | 0x80));
                if((kbdCr & 0x80) == 0 && rxQueue.Count > 0)
                {
                    kbdData = rxQueue.Dequeue();
                    kbdCr |= 0x80;
                }
            }
        }

        public byte ReadByte(long offset)
        {
            if(offset < 0 || offset >= Size)
            {
                this.LogUnhandledRead(offset);
                return 0x00;
            }

            lock(syncLock)
            {
                switch(offset & 0x03)
                {
                    case 0x00: // KBD ($D010) or DDRA when KBDCR bit 2 == 0
                    {
                        if((kbdCr & 0x04) == 0)
                        {
                            return kbdDdr;
                        }
                        byte val = kbdData;
                        if(rxQueue.Count > 0)
                        {
                            kbdData = rxQueue.Dequeue();
                            kbdCr |= 0x80;
                        }
                        else
                        {
                            kbdCr &= 0x3F;
                        }
                        return val;
                    }
                    case 0x01: // KBDCR ($D011)
                        return kbdCr;
                    case 0x02: // DSP ($D012) or DDRB when DSPCR bit 2 == 0
                        if((dspCr & 0x04) == 0)
                        {
                            return dspDdr;
                        }
                        dspCr &= 0x3F;
                        return (byte)(dspData & 0x7F);
                    case 0x03: // DSPCR ($D013)
                        return dspCr;
                    default:
                        this.LogUnhandledRead(offset);
                        return 0x00;
                }
            }
        }

        public void WriteByte(long offset, byte value)
        {
            if(offset < 0 || offset >= Size)
            {
                this.LogUnhandledWrite(offset, value);
                return;
            }

            byte? charToEmit = null;

            lock(syncLock)
            {
                switch(offset & 0x03)
                {
                    case 0x00: // ORA / DDRA
                        if((kbdCr & 0x04) == 0)
                        {
                            kbdDdr = value;
                        }
                        break;
                    case 0x01: // KBDCR (bits 7..6 are read-only)
                        kbdCr = (byte)((kbdCr & 0xC0) | (value & 0x3F));
                        break;
                    case 0x02: // DSP ($D012) or DDRB when DSPCR bit 2 == 0
                    {
                        if((dspCr & 0x04) == 0)
                        {
                            dspDdr = value;
                            break;
                        }
                        dspData = value;
                        byte ascii = (byte)(value & 0x7F);
                        if(ascii == '\r')
                        {
                            charToEmit = (byte)'\n';
                        }
                        else if(ascii == 0x07)
                        {
                            charToEmit = ascii;
                        }
                        else if(ascii >= 0x20 && ascii < 0x7F)
                        {
                            charToEmit = ascii;
                        }
                        break;
                    }
                    case 0x03: // DSPCR (bits 7..6 are read-only)
                        dspCr = (byte)((dspCr & 0xC0) | (value & 0x3F));
                        break;
                    default:
                        this.LogUnhandledWrite(offset, value);
                        break;
                }
            }

            if(charToEmit.HasValue)
            {
                if(charToEmit.Value == '\n')
                {
                    CharReceived?.Invoke((byte)'\r');
                }
                CharReceived?.Invoke(charToEmit.Value);
            }
        }

        private readonly Queue<byte> rxQueue;
        private readonly object syncLock = new object();
        private byte kbdData;
        private byte kbdDdr;
        private byte kbdCr;
        private byte dspData;
        private byte dspDdr;
        private byte dspCr;
        private bool lastWasCr;
    }
}
