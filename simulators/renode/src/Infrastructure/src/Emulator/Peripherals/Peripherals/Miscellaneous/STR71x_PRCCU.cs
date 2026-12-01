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

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_PRCCU : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_PRCCU(IMachine machine, MappedMemory flash = null, MappedMemory sram = null, MappedMemory emi = null, ulong baseOscillatorHz = 16000000, MemoryControllers.STR71x_EMI emiController = null) : base(machine)
        {
            this.flash = flash;
            this.sram = sram;
            this.emi = emi;
            this.baseOscillatorHz = baseOscillatorHz;
            this.EmiController = emiController;
            IRQ = new GPIO();
            DefineRegisters();
            Reset();
        }

        public event Action<ulong> PeripheralClockChanged;

        public ulong CurrentApb2ClockHz { get; private set; }

        public bool IsInLowPowerMode { get; private set; }

        public void RecordResetCause(uint rstrMask)
        {
            rstr |= (rstrMask & 0x0007u);
        }

        public void WakeupFromLowPower()
        {
            if(IsInLowPowerMode)
            {
                IsInLowPowerMode = false;
                ccr &= ~0x0006u;
                pwrcr &= ~(1u << 6);
            }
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
            IsInLowPowerMode = false;
            if(currentBootMode != 0x0u)
            {
                ApplyBootRemap(0x0u);
            }
            RecalculateClocks();
            IRQ.Unset();
        }

        public GPIO IRQ { get; }

        public MemoryControllers.STR71x_EMI EmiController { get; set; }

        public long Size => 0x1000;

        private void RecalculateClocks()
        {
            var rclk = baseOscillatorHz;
            if((cfr & (1u << 15)) != 0) // DIV2
            {
                rclk /= 2;
            }
            var clk2 = rclk;
            if((cfr & (1u << 3)) == 0) // CK2_16 = 0 -> CLK2 / 16 (RM0002 §2.4.2)
            {
                clk2 = Math.Max(1ul, rclk / 16ul);
            }
            var sysClk = clk2;
            if((cfr & 0x1u) != 0 && (cfr & 0x2u) != 0) // CSU_CKSEL & LOCK
            {
                var mulIdx = (pll1cr >> 4) & 0x3u;
                uint[] mulTable = { 20, 12, 24, 16 };
                var div = (pll1cr & 0x7u) + 1u;
                if((pll1cr & 0x7u) != 0x7u)
                {
                    sysClk = (rclk * mulTable[mulIdx]) / div;
                }
            }
            var pdiv2 = 1u << (int)((pdivr >> 8) & 0x3u);
            var apb2 = Math.Max(1ul, sysClk / pdiv2);
            if(apb2 != CurrentApb2ClockHz)
            {
                CurrentApb2ClockHz = apb2;
                PeripheralClockChanged?.Invoke(apb2);
            }
        }

        private void ApplyBootRemap(uint bootMode)
        {
            if(bootMode == currentBootMode)
            {
                return;
            }
            var sysbus = machine.GetSystemBus(this);
            MappedMemory target = null;
            if(bootMode == 0x2u && sram != null)
            {
                target = sram;
            }
            else if(bootMode == 0x3u && emi != null)
            {
                target = emi;
            }
            else if(flash != null)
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
            if(flash != null && sysbus.WhatIsAt(0x40000000) == null)
            {
                sysbus.Register(flash, new BusPointRegistration(0x40000000));
            }
            if(sram != null && sysbus.WhatIsAt(0x20000000) == null)
            {
                sysbus.Register(sram, new BusPointRegistration(0x20000000));
            }
            if(emi != null && sysbus.WhatIsAt(0x60000000) == null)
            {
                sysbus.Register(emi, new BusPointRegistration(0x60000000));
            }
            currentBootMode = bootMode;
        }

        private void DefineRegisters()
        {
            Registers.RCCU_CCR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => ccr,
                    writeCallback: (_, val) =>
                    {
                        ccr = (uint)val;
                        IsInLowPowerMode = (ccr & 0x0006u) != 0 || (pwrcr & (1u << 6)) != 0;
                    }, name: "RCCU_CCR");

            Registers.RCCU_CFR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => cfr,
                    writeCallback: (_, val) =>
                    {
                        var v = (uint)val;
                        if((v & (1u << 3)) == 0) // CK2_16 = 0 selects CK/16 bypass (forces CSU_CKSEL = 0)
                        {
                            v &= ~0x1u;
                        }
                        if((v & 0x1u) != 0 && ((cfr & 0x2u) == 0 || (pll1cr & 0x7u) == 0x7u))
                        {
                            v &= ~0x1u;
                        }
                        cfr = (cfr & 0x00000002u) | (v & ~0x00000002u);
                        RecalculateClocks();
                    }, name: "RCCU_CFR");

            Registers.RCCU_PLL1CR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => pll1cr,
                    writeCallback: (_, val) =>
                    {
                        pll1cr = (uint)val & 0x00FFu;
                        if((pll1cr & 0x7u) != 0x7u)
                        {
                            cfr |= 0x2u;
                        }
                        else
                        {
                            cfr &= ~0x3u;
                        }
                        RecalculateClocks();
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
                    writeCallback: (_, val) =>
                    {
                        mdivr = (uint)val & 0x0003u;
                        RecalculateClocks();
                    }, name: "PCU_MDIVR");

            Registers.PCU_PDIVR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => pdivr,
                    writeCallback: (_, val) =>
                    {
                        pdivr = (uint)val & 0x0303u;
                        RecalculateClocks();
                    }, name: "PCU_PDIVR");

            Registers.PCU_RSTR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => rstr,
                    writeCallback: (_, val) =>
                    {
                        rstr = (uint)val & 0x0007u;
                        if((rstr & 0x0004u) != 0)
                        {
                            EmiController?.Reset();
                        }
                    },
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
                        if(nextBm != currentBootMode)
                        {
                            this.Log(LogLevel.Info, "BOOTCR boot mode changed to 0x{0:X}", nextBm);
                            ApplyBootRemap(nextBm);
                        }
                        bootcr = next;
                    }, name: "PCU_BOOTCR");

            Registers.PCU_PWRCR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => pwrcr,
                    writeCallback: (_, val) =>
                    {
                        var v = (uint)val & 0xFFFFu;
                        var wren = ((v & (1u << 15)) != 0) || ((pwrcr & (1u << 15)) != 0);
                        if(wren)
                        {
                            pwrcr = v;
                            IsInLowPowerMode = (ccr & 0x0006u) != 0 || (pwrcr & (1u << 6)) != 0;
                        }
                    }, name: "PCU_PWRCR");
        }

        private readonly MappedMemory flash;
        private readonly MappedMemory sram;
        private readonly MappedMemory emi;
        private readonly ulong baseOscillatorHz;
        private uint currentBootMode = 0x0u;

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
