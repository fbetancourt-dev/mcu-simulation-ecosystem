//
// Copyright (c) 2026 Antmicro / MCU Simulation Ecosystem
//
// This file is licensed under the MIT License.
// Full license text is available in 'licenses/MIT.txt'.
//
using System;

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Memory;

namespace Antmicro.Renode.Peripherals.MemoryControllers
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_FMI : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_FMI(IMachine machine, MappedMemory flash = null, MappedMemory dflash = null) : base(machine)
        {
            this.flash = flash;
            this.dflash = dflash;
            IRQ = new GPIO();
            DefineRegisters();
            Reset();
        }

        public override void Reset()
        {
            base.Reset();
            cr0 = 0x00000000;
            cr1 = 0x00000000;
            dr0 = 0xFFFFFFFF;
            dr1 = 0xFFFFFFFF;
            ar = 0x00000000;
            er = 0x00000000;
            nvwpr0 = 0xFFFFFFFF;
            nvwpr1 = 0xFFFFFFFF;
            nvapr0 = 0xFFFFFFFF;
            nvapr1 = 0xFFFFFFFF;
            ActiveOperationBank = -1;
            IRQ.Unset();
        }

        public GPIO IRQ { get; }

        public long Size => 0x1000;

        public bool IsPowerDown => (cr0 & BitPWD) != 0;

        public bool IsBank0Busy => (cr0 & BitBSYA0) != 0;

        public bool IsBank1Busy => (cr0 & BitBSYA1) != 0;

        public int ActiveOperationBank { get; private set; } = -1;

        public bool CanReadBank(int bank)
        {
            if(IsPowerDown)
            {
                return false;
            }
            if(bank == 0)
            {
                return !IsBank0Busy;
            }
            if(bank == 1)
            {
                return !IsBank1Busy;
            }
            return false;
        }

        private void ExecuteCommand(uint v)
        {
            if((cr0 & BitPWD) != 0)
            {
                er |= BitRESER | BitERR;
                cr0 &= ~(BitSER | BitWPG | BitDWPG);
                if((cr0 & BitINTM) != 0)
                {
                    IRQ.Set(true);
                }
                return;
            }

            if((er & BitERR) != 0)
            {
                cr0 &= ~(BitSER | BitWPG | BitDWPG);
                return;
            }

            var ops = ((v & BitSER) != 0 ? 1 : 0) + ((v & BitWPG) != 0 ? 1 : 0) + ((v & BitDWPG) != 0 ? 1 : 0);
            if(ops > 1)
            {
                er |= BitSEQER | BitERR;
                cr0 &= ~(BitSER | BitWPG | BitDWPG);
                return;
            }

            var bank0Active = false;
            var bank1Active = false;

            if((v & BitSER) != 0)
            {
                bank0Active = flash != null && (cr1 & 0xFFu) != 0;
                bank1Active = dflash != null && (cr1 & 0x30000u) != 0;
            }
            else if((v & (BitWPG | BitDWPG)) != 0)
            {
                if(IsBank1Address(ar))
                {
                    bank1Active = true;
                }
                else if(IsBank0Address(ar))
                {
                    bank0Active = true;
                }
            }

            if(bank0Active)
            {
                cr0 |= BitBSYA0;
                ActiveOperationBank = 0;
            }
            if(bank1Active)
            {
                cr0 |= BitBSYA1;
                ActiveOperationBank = bank0Active ? 0 : 1;
            }

            try
            {
                if((v & BitSER) != 0)
                {
                    var prevErr = er & BitERR;
                    if(dflash != null)
                    {
                        if((cr1 & (1u << 16)) != 0)
                        {
                            if((nvwpr1 & (1u << 0)) == 0)
                            {
                                er |= BitWPERR | BitERR;
                            }
                            else
                            {
                                EraseRange(dflash, 0x0000, 0x2000);
                            }
                        }
                        if((cr1 & (1u << 17)) != 0)
                        {
                            if((nvwpr1 & (1u << 1)) == 0)
                            {
                                er |= BitWPERR | BitERR;
                            }
                            else
                            {
                                EraseRange(dflash, 0x2000, 0x2000);
                            }
                        }
                    }
                    if(flash != null && (cr1 & 0xFFu) != 0)
                    {
                        for(var sec = 0; sec < 8; sec++)
                        {
                            if((cr1 & (1u << sec)) != 0)
                            {
                                if((nvwpr0 & (1u << sec)) == 0)
                                {
                                    er |= BitWPERR | BitERR;
                                    this.Log(LogLevel.Warning, "Sector {0} is write-protected in NVWPR0", sec);
                                }
                                else
                                {
                                    EraseRange(flash, SectorOffsets[sec], SectorLengths[sec]);
                                }
                            }
                        }
                    }
                    if((er & BitERR) == 0 && prevErr == 0)
                    {
                        cr1 &= ~0x000300FFu;
                    }
                }
                else if((v & BitWPG) != 0)
                {
                    if((ar & 0x3u) != 0)
                    {
                        er |= BitSEQER | BitERR;
                    }
                    else
                    {
                        ProgramBytes(ar, dr0, 4);
                    }
                }
                else if((v & BitDWPG) != 0)
                {
                    if((ar & 0x7u) != 0)
                    {
                        er |= BitSEQER | BitERR;
                    }
                    else
                    {
                        if(ProgramBytes(ar, dr0, 4))
                        {
                            ProgramBytes(ar + 4, dr1, 4);
                        }
                    }
                }
            }
            finally
            {
                cr0 &= ~(BitSER | BitWPG | BitDWPG | BitBSYA0 | BitBSYA1);
                ActiveOperationBank = -1;
            }

            if((cr0 & BitINTM) != 0)
            {
                IRQ.Set(true);
            }
        }

        private static bool IsBank0Address(uint addr)
        {
            return (addr >= 0x40000000u && addr < 0x40040000u) || addr < 0x00040000u;
        }

        private static bool IsBank1Address(uint addr)
        {
            return (addr >= 0x400C0000u && addr < 0x400C4000u) || (addr >= 0x000C0000u && addr < 0x000C4000u);
        }

        private void EraseRange(MappedMemory mem, uint offset, uint length)
        {
            if(offset + length > (uint)mem.Size)
            {
                return;
            }
            var erased = new byte[length];
            for(var i = 0; i < erased.Length; i++)
            {
                erased[i] = 0xFF;
            }
            mem.WriteBytes(offset, erased);
        }

        private bool ProgramBytes(uint addr, uint dataWord, int count)
        {
            MappedMemory target = null;
            uint rel = 0;
            if(dflash != null && IsBank1Address(addr))
            {
                target = dflash;
                rel = addr >= 0x400C0000u ? (addr - 0x400C0000u) : (addr - 0x000C0000u);
                var dsec = rel < 0x2000u ? 0 : 1;
                if((nvwpr1 & (1u << dsec)) == 0)
                {
                    er |= BitWPERR | BitERR;
                    return false;
                }
            }
            else if(flash != null && IsBank0Address(addr))
            {
                target = flash;
                rel = addr >= 0x40000000u ? (addr - 0x40000000u) : addr;
                var sec = FindMainSector(rel);
                if(sec >= 0 && (nvwpr0 & (1u << sec)) == 0)
                {
                    er |= BitWPERR | BitERR;
                    return false;
                }
            }
            else
            {
                er |= BitSEQER | BitERR;
                return false;
            }

            if(rel + (uint)count > (ulong)target.Size)
            {
                er |= BitSEQER | BitERR;
                return false;
            }
            var buf = new byte[count];
            target.ReadBytes(rel, count, buf, 0);
            for(var i = 0; i < count; i++)
            {
                var b = (byte)((dataWord >> (i * 8)) & 0xFFu);
                buf[i] &= b; // NOR 1->0 programming
            }
            target.WriteBytes(rel, buf);
            return true;
        }

        private static int FindMainSector(uint rel)
        {
            for(var i = 0; i < SectorOffsets.Length; i++)
            {
                if(rel >= SectorOffsets[i] && rel < SectorOffsets[i] + SectorLengths[i])
                {
                    return i;
                }
            }
            return -1;
        }

        private void DefineRegisters()
        {
            Registers.CR0.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => cr0,
                    writeCallback: (_, val) =>
                    {
                        var v = (uint)val;
                        // BSYA0 (bit 1) and BSYA1 (bit 2) are hardware status bits
                        cr0 = (v & ~(BitWMS | BitBSYA0 | BitBSYA1)) | (cr0 & (BitBSYA0 | BitBSYA1));
                        if((cr0 & BitINTM) == 0)
                        {
                            IRQ.Unset();
                        }
                        if((v & BitWMS) != 0)
                        {
                            ExecuteCommand(v);
                        }
                    }, name: "FLASH_CR0");

            Registers.CR1.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => cr1,
                    writeCallback: (_, val) => cr1 = (uint)val,
                    name: "FLASH_CR1");

            Registers.DR0.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => dr0,
                    writeCallback: (_, val) => dr0 = (uint)val,
                    name: "FLASH_DR0");

            Registers.DR1.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => dr1,
                    writeCallback: (_, val) => dr1 = (uint)val,
                    name: "FLASH_DR1");

            Registers.AR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => ar,
                    writeCallback: (_, val) => ar = (uint)val,
                    name: "FLASH_AR");

            Registers.ER.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => er,
                    writeCallback: (_, val) =>
                    {
                        // W1C on error flags (including ERR, WPERR, SEQER, RESER)
                        er &= ~(uint)val;
                        if((er & BitERR) == 0)
                        {
                            IRQ.Unset();
                        }
                    }, name: "FLASH_ER");

            Registers.NVWPR0.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => nvwpr0,
                    writeCallback: (_, val) => nvwpr0 &= (uint)val,
                    name: "FLASH_NVWPR0");

            Registers.NVWPR1.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => nvwpr1,
                    writeCallback: (_, val) => nvwpr1 &= (uint)val,
                    name: "FLASH_NVWPR1");

            Registers.NVAPR0.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => nvapr0,
                    writeCallback: (_, val) => nvapr0 &= (uint)val,
                    name: "FLASH_NVAPR0");

            Registers.NVAPR1.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => nvapr1,
                    writeCallback: (_, val) => nvapr1 &= (uint)val,
                    name: "FLASH_NVAPR1");
        }

        private readonly MappedMemory flash;
        private readonly MappedMemory dflash;
        private uint cr0;
        private uint cr1;
        private uint dr0;
        private uint dr1;
        private uint ar;
        private uint er;
        private uint nvwpr0;
        private uint nvwpr1;
        private uint nvapr0;
        private uint nvapr1;

        private const uint BitERR    = 1u << 0;
        private const uint BitWPERR  = 1u << 2;
        private const uint BitSEQER  = 1u << 7;
        private const uint BitRESER  = 1u << 8;

        private const uint BitBSYA0  = 1u << 1;
        private const uint BitBSYA1  = 1u << 2;
        private const uint BitPWD    = 1u << 15;
        private const uint BitINTM   = 1u << 20;
        private const uint BitSER    = 1u << 27;
        private const uint BitDWPG   = 1u << 28;
        private const uint BitWPG    = 1u << 29;
        private const uint BitWMS    = 1u << 31;

        private static readonly uint[] SectorOffsets =
        {
            0x00000, 0x02000, 0x04000, 0x06000,
            0x08000, 0x10000, 0x20000, 0x30000
        };

        private static readonly uint[] SectorLengths =
        {
            0x02000, 0x02000, 0x02000, 0x02000,
            0x08000, 0x10000, 0x10000, 0x10000
        };

        private enum Registers : long
        {
            CR0    = 0x00,
            CR1    = 0x04,
            DR0    = 0x08,
            DR1    = 0x0C,
            AR     = 0x10,
            ER     = 0x14,
            NVWPR0 = 0x18,
            NVWPR1 = 0x1C,
            NVAPR0 = 0x20,
            NVAPR1 = 0x24,
        }
    }
}
