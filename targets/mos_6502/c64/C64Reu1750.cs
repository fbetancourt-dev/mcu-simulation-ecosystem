using System;
using Antmicro.Migrant;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Memory
{
    /// <summary>
    /// Commodore 1750 REU (RAM Expansion Unit, 512KB, MOS 8726R1 DMA) at $DF00-$DF0A.
    /// Supports C64->REU, REU->C64, Swap, and Verify DMA transfers.
    /// </summary>
    public class C64Reu1750 : IBytePeripheral, IKnownSize
    {
        public C64Reu1750(IMachine machine)
        {
            reuRam = new byte[512 * 1024]; // 512 KB (8 x 64KB banks)
            Reset();
        }

        public long Size => 0x100;

        public Func<int, byte> HostReadRam { get; set; }
        public Action<int, byte> HostWriteRam { get; set; }

        public byte Status => status;
        public byte Command => command;
        public ushort C64Base => c64Addr;
        public uint ReuAddress => (uint)(reuAddrLow | (reuBank << 16));
        public ushort TransferLength => txLen;
        public ulong DmaTransferCount => dmaCount;

        public void Reset()
        {
            lock(syncLock)
            {
                status = 0x10; // Version 0, 512KB size bit (bit 4 = 1)
                command = 0x10;
                c64Addr = 0x0000;
                reuAddrLow = 0x0000;
                reuBank = 0x00;
                txLen = 0xFFFF;
                irqMask = 0x1F;
                addrCtrl = 0x3F;
                dmaCount = 0;
            }
        }

        public byte ReadByte(long offset)
        {
            lock(syncLock)
            {
                switch(offset & 0x1F)
                {
                    case 0x00:
                    {
                        byte s = status;
                        status &= 0x1F; // Reading status clears EOB, FAULT, INT
                        return s;
                    }
                    case 0x01: return command;
                    case 0x02: return (byte)(c64Addr & 0xFF);
                    case 0x03: return (byte)(c64Addr >> 8);
                    case 0x04: return (byte)(reuAddrLow & 0xFF);
                    case 0x05: return (byte)(reuAddrLow >> 8);
                    case 0x06: return (byte)(reuBank | 0xF8);
                    case 0x07: return (byte)(txLen & 0xFF);
                    case 0x08: return (byte)(txLen >> 8);
                    case 0x09: return (byte)(irqMask | 0x1F);
                    case 0x0A: return (byte)(addrCtrl | 0x3F);
                    default: return 0xFF;
                }
            }
        }

        public void WriteByte(long offset, byte value)
        {
            lock(syncLock)
            {
                switch(offset & 0x1F)
                {
                    case 0x01:
                        command = value;
                        if((value & 0x80) != 0) // EXECUTE
                        {
                            ExecuteDma();
                        }
                        break;
                    case 0x02: c64Addr = (ushort)((c64Addr & 0xFF00) | value); break;
                    case 0x03: c64Addr = (ushort)((c64Addr & 0x00FF) | (value << 8)); break;
                    case 0x04: reuAddrLow = (ushort)((reuAddrLow & 0xFF00) | value); break;
                    case 0x05: reuAddrLow = (ushort)((reuAddrLow & 0x00FF) | (value << 8)); break;
                    case 0x06: reuBank = (byte)(value & 0x07); break;
                    case 0x07: txLen = (ushort)((txLen & 0xFF00) | value); break;
                    case 0x08: txLen = (ushort)((txLen & 0x00FF) | (value << 8)); break;
                    case 0x09: irqMask = (byte)(value & 0xE0); break;
                    case 0x0A: addrCtrl = (byte)(value & 0xC0); break;
                }
            }
        }

        private void ExecuteDma()
        {
            if(HostReadRam == null || HostWriteRam == null) return;
            int len = txLen == 0 ? 65536 : txLen;
            int mode = command & 0x03;
            bool fixC64 = (addrCtrl & 0x80) != 0;
            bool fixReu = (addrCtrl & 0x40) != 0;
            uint rAddr = (uint)(reuAddrLow | (reuBank << 16));
            ushort cAddr = c64Addr;
            bool verifyOk = true;

            for(int i = 0; i < len; i++)
            {
                uint rIdx = rAddr % (uint)reuRam.Length;
                if(mode == 0) // C64 -> REU
                {
                    reuRam[rIdx] = HostReadRam(cAddr);
                }
                else if(mode == 1) // REU -> C64
                {
                    HostWriteRam(cAddr, reuRam[rIdx]);
                }
                else if(mode == 2) // Swap
                {
                    byte tmp = HostReadRam(cAddr);
                    HostWriteRam(cAddr, reuRam[rIdx]);
                    reuRam[rIdx] = tmp;
                }
                else // Verify
                {
                    if(HostReadRam(cAddr) != reuRam[rIdx])
                    {
                        verifyOk = false;
                        break;
                    }
                }
                if(!fixC64) cAddr++;
                if(!fixReu) rAddr = (rAddr + 1) & 0x7FFFF;
            }

            if((command & 0x20) == 0) // Autoload disabled -> update pointers
            {
                c64Addr = cAddr;
                reuAddrLow = (ushort)(rAddr & 0xFFFF);
                reuBank = (byte)((rAddr >> 16) & 0x07);
                txLen = 1;
            }
            command &= 0x7F;
            status = (byte)((status & 0x1F) | 0x40 | (verifyOk ? 0x00 : 0x20)); // EOB=1
            dmaCount++;
        }

        private readonly byte[] reuRam;
        private readonly object syncLock = new object();
        private byte status, command, reuBank, irqMask, addrCtrl;
        private ushort c64Addr, reuAddrLow, txLen;
        private ulong dmaCount;
    }
}
