using System;
using Antmicro.Migrant;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Sound
{
    /// <summary>
    /// MOS Technology 6581 SID (Sound Interface Device) mapped at $D400-$D7FF.
    /// Implements all 29 registers ($00-$1C): 3 voices (Freq, PW, Control, AD, SR),
    /// Filter/Volume ($15-$18), and read-only POTX/POTY/OSC3/ENV3 ($19-$1C).
    /// </summary>
    public class Sid6581 : IBytePeripheral, IKnownSize
    {
        public Sid6581(IMachine machine)
        {
            regs = new byte[0x20];
            Reset();
        }

        public long Size => 0x400;

        public byte PotX { get; set; } = 0xFF;
        public byte PotY { get; set; } = 0xFF;
        public byte MasterVolume => (byte)(regs[0x18] & 0x0F);
        public byte GateTriggerCount { get; private set; }
        public byte PeekReg(int index) => (index >= 0 && index < regs.Length) ? regs[index] : (byte)0x00;

        public void Reset()
        {
            lock(syncLock)
            {
                Array.Clear(regs, 0, regs.Length);
                lastWritten = 0x00;
                GateTriggerCount = 0x00;
            }
        }

        public byte ReadByte(long offset)
        {
            lock(syncLock)
            {
                switch(offset & 0x1F)
                {
                    case 0x19: return PotX;
                    case 0x1A: return PotY;
                    case 0x1B: return (byte)((regs[0x0E] ^ regs[0x0F]) & 0xFF); // OSC3 snapshot
                    case 0x1C: return (byte)((regs[0x12] & 0x01) != 0 ? 0xFF : 0x00); // ENV3
                    default: return lastWritten; // Write-only regs return bus decay / last written
                }
            }
        }

        public void WriteByte(long offset, byte value)
        {
            lock(syncLock)
            {
                int r = (int)(offset & 0x1F);
                lastWritten = value;
                if(r <= 0x18)
                {
                    if((r == 0x04 || r == 0x0B || r == 0x12) && (regs[r] & 0x01) == 0 && (value & 0x01) != 0)
                    {
                        GateTriggerCount++;
                    }
                    regs[r] = value;
                }
            }
        }

        private readonly byte[] regs;
        private readonly object syncLock = new object();
        private byte lastWritten;
    }
}
