using System;
using System.IO;
using Antmicro.Migrant;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Memory
{
    /// <summary>
    /// Apple II 16KB Language Card (External Memory Expansion):
    /// - Control soft-switches at $C080-$C08F (Slot 0)
    /// - Bank-switched 16KB RAM vs System ROM at $D000-$FFFF
    ///   ($D000-$DFFF has two 4KB banks: Bank 1 & Bank 2; $E000-$FFFF is 8KB)
    /// </summary>
    public class Apple2LanguageCard : IBytePeripheral, IKnownSize
    {
        public Apple2LanguageCard(IMachine machine)
        {
            ramBank1 = new byte[0x1000];
            ramBank2 = new byte[0x1000];
            ramUpper = new byte[0x2000];
            romImage = new byte[0x3000];
            Reset();
        }

        public long Size => 0x3000; // Mapped at $D000-$FFFF

        public bool ReadRamEnabled { get; private set; }
        public bool WriteRamEnabled { get; private set; }
        public bool Bank2Selected { get; private set; }
        public bool PreWrite { get; private set; }

        public void Reset()
        {
            lock(syncLock)
            {
                ReadRamEnabled = false;
                WriteRamEnabled = false;
                Bank2Selected = true;
                PreWrite = false;
            }
        }

        public void LoadRomBytes(byte[] data, int offset = 0)
        {
            lock(syncLock)
            {
                int count = Math.Min(data.Length, romImage.Length - offset);
                if(count > 0)
                {
                    Array.Copy(data, 0, romImage, offset, count);
                }
            }
        }

        public void LoadRomFromFile(string path, int offset = 0)
        {
            LoadRomBytes(File.ReadAllBytes(path), offset);
        }

        public byte ReadByte(long offset)
        {
            if(offset < 0 || offset >= Size) return 0x00;
            lock(syncLock)
            {
                if(!ReadRamEnabled)
                {
                    return romImage[offset];
                }
                if(offset < 0x1000)
                {
                    return Bank2Selected ? ramBank2[offset] : ramBank1[offset];
                }
                return ramUpper[offset - 0x1000];
            }
        }

        public void WriteByte(long offset, byte value)
        {
            if(offset < 0 || offset >= Size) return;
            lock(syncLock)
            {
                if(WriteRamEnabled)
                {
                    if(offset < 0x1000)
                    {
                        if(Bank2Selected) ramBank2[offset] = value;
                        else ramBank1[offset] = value;
                    }
                    else
                    {
                        ramUpper[offset - 0x1000] = value;
                    }
                }
            }
        }

        public void ApplyControlSwitch(long sw, bool isWrite)
        {
            lock(syncLock)
            {
                ApplySwitch(sw, isWrite);
            }
        }

        private void ApplySwitch(long sw, bool isWrite)
        {
            // Bit 3: 0 = Bank 2 ($D000-$DFFF), 1 = Bank 1
            Bank2Selected = (sw & 0x08) == 0;

            // Bits 1..0:
            // 00: Read RAM, Write Protect
            // 01: Read ROM, Write Enable (on two consecutive reads)
            // 10: Read ROM, Write Protect
            // 11: Read RAM, Write Enable (on two consecutive reads)
            long mode = sw & 0x03;
            ReadRamEnabled = (mode == 0x00 || mode == 0x03);

            if((sw & 0x01) != 0)
            {
                if(!isWrite && PreWrite)
                {
                    WriteRamEnabled = true;
                }
                PreWrite = !isWrite;
            }
            else
            {
                WriteRamEnabled = false;
                PreWrite = false;
            }
        }

        private readonly byte[] ramBank1;
        private readonly byte[] ramBank2;
        private readonly byte[] ramUpper;
        private readonly byte[] romImage;
        private readonly object syncLock = new object();
    }

    /// <summary>
    /// Soft-switch control register block ($C080-$C08F) linked to Apple2LanguageCard.
    /// </summary>
    public class Apple2LanguageCardControl : IBytePeripheral, IKnownSize
    {
        public Apple2LanguageCardControl(Apple2LanguageCard card)
        {
            this.card = card;
        }

        public long Size => 0x10;

        public void Reset()
        {
            card.Reset();
        }

        public byte ReadByte(long offset)
        {
            card.ApplyControlSwitch(offset & 0x0F, isWrite: false);
            return 0x00;
        }

        public void WriteByte(long offset, byte value)
        {
            card.ApplyControlSwitch(offset & 0x0F, isWrite: true);
        }

        private readonly Apple2LanguageCard card;
    }
}
