//
// Copyright (c) 2026 Antmicro / MCU Simulation Ecosystem
//
// This file is licensed under the MIT License.
// Full license text is available in 'licenses/MIT.txt'.
//
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Memory;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_PRCCU : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_PRCCU(IMachine machine, MappedMemory flash = null, MappedMemory sram = null) : base(machine)
        {
            this.flash = flash;
            this.sram = sram;
            IRQ = new GPIO();
            DefineRegisters();
            Reset();
        }

        public override void Reset()
        {
            base.Reset();
            ccr = 0x00000000;
            cfr = 0x00008008;
            pll1cr = 0x00000007;
            per = 0x0000001F;
            smr = 0x00000001;
            mdivr = 0x00000000;
            pdivr = 0x00000000;
            rstr = 0x00000000;
            pll2cr = 0x00000000;
            bootcr = 0x00000000;
            pwrcr = 0x00000000;
            IRQ.Unset();
        }

        public GPIO IRQ { get; }

        public long Size => 0x1000;

        private void DefineRegisters()
        {
            Registers.RCCU_CCR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => ccr,
                    writeCallback: (_, val) => ccr = (uint)val,
                    name: "RCCU_CCR");

            Registers.RCCU_CFR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => cfr,
                    writeCallback: (_, val) =>
                    {
                        var v = (uint)val;
                        if((v & 0x1u) != 0 && ((cfr & 0x2u) == 0 || (pll1cr & 0x7u) == 0x7u))
                        {
                            v &= ~0x1u;
                        }
                        cfr = (cfr & 0x0000800Au) | (v & ~0x0000800Au);
                    }, name: "RCCU_CFR");

            Registers.RCCU_PLL1CR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => pll1cr,
                    writeCallback: (_, val) =>
                    {
                        pll1cr = (uint)val;
                        if((pll1cr & 0x7u) != 0x7u)
                        {
                            cfr |= 0x2u;
                        }
                        else
                        {
                            cfr &= ~0x3u;
                        }
                    }, name: "RCCU_PLL1CR");

            Registers.RCCU_PER.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => per,
                    writeCallback: (_, val) => per = (uint)val,
                    name: "RCCU_PER");

            Registers.RCCU_SMR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => smr,
                    writeCallback: (_, val) => smr = (uint)val & 0x0003u,
                    name: "RCCU_SMR");

            Registers.PCU_MDIVR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => mdivr,
                    writeCallback: (_, val) => mdivr = (uint)val & 0x0003u,
                    name: "PCU_MDIVR");

            Registers.PCU_PDIVR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => pdivr,
                    writeCallback: (_, val) => pdivr = (uint)val & 0x0303u,
                    name: "PCU_PDIVR");

            Registers.PCU_RSTR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => rstr,
                    writeCallback: (_, val) => rstr = (uint)val & 0x0004u,
                    name: "PCU_RSTR");

            Registers.PCU_PLL2CR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => pll2cr,
                    writeCallback: (_, val) =>
                    {
                        pll2cr = (uint)val & 0x07FFu;
                        if((pll2cr & (1u << 7)) != 0)
                        {
                            pll2cr |= (1u << 15);
                        }
                    }, name: "PCU_PLL2CR");

            Registers.PCU_BOOTCR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => bootcr,
                    writeCallback: (_, val) =>
                    {
                        var roBits = bootcr & 0x0070u;
                        var next = ((uint)val & 0xFF8Fu) | roBits;
                        var nextBm = next & 0x3u;
                        if(nextBm != (bootcr & 0x3u))
                        {
                            this.Log(LogLevel.Info, "BOOTCR boot mode changed to 0x{0:X}", nextBm);
                            ApplyBootRemap(nextBm);
                        }
                        bootcr = next;
                    }, name: "PCU_BOOTCR");

            Registers.PCU_PWRCR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => pwrcr,
                    writeCallback: (_, val) => pwrcr = (uint)val & 0xFFFFu,
                    name: "PCU_PWRCR");
        }

        private void ApplyBootRemap(uint bootMode)
        {
            var sysbus = machine.GetSystemBus(this);
            MappedMemory target = null;
            if(bootMode == 0x2u && sram != null)
            {
                target = sram;
            }
            else if(bootMode != 0x3u && flash != null)
            {
                target = flash;
            }
            if(target == null)
            {
                return;
            }

            if(sysbus.WhatIsAt(0x00000000) != null)
            {
                sysbus.UnregisterFromAddress(0x00000000);
            }
            sysbus.Register(target, new BusPointRegistration(0x00000000));
        }

        private readonly MappedMemory flash;
        private readonly MappedMemory sram;

        private uint ccr;
        private uint cfr;
        private uint pll1cr;
        private uint per;
        private uint smr;
        private uint mdivr;
        private uint pdivr;
        private uint rstr;
        private uint pll2cr;
        private uint bootcr;
        private uint pwrcr;

        private enum Registers : long
        {
            RCCU_CCR    = 0x00,
            RCCU_CFR    = 0x08,
            RCCU_PLL1CR = 0x18,
            RCCU_PER    = 0x1C,
            RCCU_SMR    = 0x20,
            PCU_MDIVR   = 0x40,
            PCU_PDIVR   = 0x44,
            PCU_RSTR    = 0x48,
            PCU_PLL2CR  = 0x4C,
            PCU_BOOTCR  = 0x50,
            PCU_PWRCR   = 0x54,
        }
    }
}
