using System;
using Antmicro.Migrant;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    /// <summary>
    /// Apple II Centronics Parallel Interface Card (Slot 1, $C090-$C09F).
    /// Exposes 8 data pins (D0-D7), STROBE, ACK, and BUSY for pin tabulation and I/O.
    ///
    /// +0x00: Data Register (Write = latch D0-D7 + pulse STROBE; Read = input pins)
    /// +0x01: Status Register (bit 7 = BUSY, bit 6 = ACK, bit 0 = STROBE)
    /// +0x02: Control Register
    /// </summary>
    public class Apple2ParallelCard : IBytePeripheral, IKnownSize
    {
        public Apple2ParallelCard(IMachine machine)
        {
            Reset();
        }

        public long Size => 0x10;

        public byte DataOut { get; private set; }
        public byte DataIn { get; set; }
        public bool Strobe { get; private set; }
        public bool Ack { get; set; }
        public bool Busy { get; set; }
        public ulong StrobeCount { get; private set; }

        [field: Transient]
        public event Action<byte, bool> DataLatched;

        public void Reset()
        {
            lock(syncLock)
            {
                DataOut = 0x00;
                DataIn = 0x00;
                Strobe = false;
                Ack = true;
                Busy = false;
                StrobeCount = 0;
            }
        }

        public byte ReadByte(long offset)
        {
            lock(syncLock)
            {
                switch(offset & 0x03)
                {
                    case 0x00:
                        return DataIn;
                    case 0x01:
                        return (byte)((Busy ? 0x80 : 0x00) | (Ack ? 0x40 : 0x00) | (Strobe ? 0x01 : 0x00));
                    case 0x02:
                        return controlReg;
                    default:
                        return 0x00;
                }
            }
        }

        public void WriteByte(long offset, byte value)
        {
            byte latched = 0;
            bool fire = false;
            lock(syncLock)
            {
                switch(offset & 0x03)
                {
                    case 0x00:
                        DataOut = value;
                        Strobe = true;
                        StrobeCount++;
                        latched = value;
                        fire = true;
                        break;
                    case 0x01:
                        Strobe = (value & 0x01) != 0;
                        break;
                    case 0x02:
                        controlReg = value;
                        break;
                }
            }
            if(fire)
            {
                DataLatched?.Invoke(latched, true);
            }
        }

        private byte controlReg;
        private readonly object syncLock = new object();
    }
}
