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
using Antmicro.Renode.Peripherals.CPU;
using Antmicro.Renode.Peripherals.IRQControllers;
using Antmicro.Renode.Peripherals.Memory;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_PRCCU : BasicDoubleWordPeripheral, IKnownSize
    {
        public enum LowPowerMode
        {
            None,
            Wfi,
            LpWfi,
            Stop,
            Standby
        }

        public STR71x_PRCCU(IMachine machine, MappedMemory flash = null, MappedMemory sram = null, MappedMemory emi = null, ulong baseOscillatorHz = 16000000, MemoryControllers.STR71x_EMI emiController = null, uint bootPins = 0, bool pkg64 = false, STR71x_EIC eicController = null) : base(machine)
        {
            this.flash = flash;
            this.sram = sram;
            this.emi = emi;
            this.baseOscillatorHz = baseOscillatorHz;
            this.EmiController = emiController;
            this.EicController = eicController;
            this.bootPins = bootPins & 0x3u;
            this.pkg64 = pkg64;
            IRQ = new GPIO();

            wrenTimer = new LimitTimer(machine.ClockSource, baseOscillatorHz, this, "wren_timer", 64, direction: Direction.Ascending, enabled: false, workMode: WorkMode.OneShot, eventEnabled: true);
            wrenTimer.LimitReached += () =>
            {
                pwrcr &= ~(1u << 15);
                wrenTimer.Enabled = false;
            };

            pll2LockTimer = new LimitTimer(machine.ClockSource, 1000000, this, "pll2_lock_timer", 100, direction: Direction.Ascending, enabled: false, workMode: WorkMode.OneShot, eventEnabled: true);
            pll2LockTimer.LimitReached += () =>
            {
                if((pll2cr & (1u << 7)) != 0)
                {
                    pll2cr |= (1u << 15);
                }
                pll2LockTimer.Enabled = false;
            };

            DefineRegisters();
            Reset();
        }

        public event Action<ulong> PeripheralClockChanged;

        public ulong CurrentApb2ClockHz { get; private set; }

        public bool IsInLowPowerMode { get; private set; }

        public LowPowerMode CurrentLowPowerMode { get; private set; }

        // RM0002 §2.5.5: the RTC alarm in the backup domain is the only
        // deterministic STANDBY wake source. The .repl wires the RTC here.
        public STR71x_RTC Rtc
        {
            get => rtc;
            set
            {
                if(rtc != null)
                {
                    rtc.Alarm -= OnRtcAlarm;
                }
                rtc = value;
                if(rtc != null)
                {
                    rtc.Alarm += OnRtcAlarm;
                }
            }
        }

        public void AttachRtc(STR71x_RTC value) => Rtc = value;

        public bool IsUsbClockEnabled => (pll2cr & (1u << 8)) != 0;

        public bool IsPll2Locked => (pll2cr & (1u << 15)) != 0;

        public bool IsPeripheralPowerDown(int bit) => (bit == 0 || bit == 1 || bit == 3) && (per & (1u << bit)) == 0;

        public uint PerPowerDownMask => (~per) & 0x0Bu;

        public STR71x_EIC EicController { get; set; }

        public void RecordResetCause(uint rstrMask)
        {
            rstr |= (rstrMask & 0x0007u);
        }

        public void WakeupFromLowPower()
        {
            if(IsInLowPowerMode)
            {
                var wasStandby = CurrentLowPowerMode == LowPowerMode.Standby;
                IsInLowPowerMode = false;
                CurrentLowPowerMode = LowPowerMode.None;
                ccr &= ~0x0006u;
                smr |= 0x0001u;
                pwrcr &= ~(1u << 6);
                standbyPending = false;
                SetCpusClocked(true);
                if(wasStandby)
                {
                    RecordResetCause(0x0001u);
                }
            }
        }

        private void SetCpusClocked(bool clocked)
        {
            foreach(var cpu in machine.GetSystemBus(this).GetCPUs())
            {
                cpu.Clocked = clocked;
            }
        }

        private void OnRtcAlarm()
        {
            if(standbyPending)
            {
                CompleteStandbyWake();
            }
        }

        private void EnterStandbyIfDeterministic()
        {
            if(standbyPending)
            {
                return;
            }
            if(Rtc == null || !Rtc.IsAlarmArmed)
            {
                this.Log(LogLevel.Warning,
                    "STANDBY requested without an armed RTC alarm (no deterministic wake source); core keeps running");
                return;
            }
            standbyPending = true;
            if(Rtc.Counter >= Rtc.AlarmValue)
            {
                // The alarm condition is already met, so the wake is immediate.
                CompleteStandbyWake();
                return;
            }
            // Freeze the core; Renode fast-forwards virtual time to the RTC alarm.
            SetCpusClocked(false);
        }

        private void CompleteStandbyWake()
        {
            // RM0002 §2.5.5: leaving STANDBY restarts the V18 domain from reset
            // while the backup domain (RTC counter/alarm) retains its value.
            standbyPending = false;
            standbyWakePending = true;
            SetCpusClocked(true);
            Rtc?.PrepareStandbyWake();
            machine.RequestReset();
        }

        public bool IsEmiAddressEnabled(uint address) => EmiController?.IsAddressEnabled(address) ?? true;

        // RM0002 §2.6.10: BOOTCR.ADC_EN (bit 5) gates only the ADC analog front end.
        public bool IsAdcEnabled => (bootcr & AdcEnableBit) != 0;
        public event Action<bool> AdcPowerChanged;

        public override void Reset()
        {
            base.Reset();
            var standbyWake = standbyWakePending;
            standbyWakePending = false;
            ccr = 0x00000000;
            cfr = standbyWake ? 0x00008088u : 0x00008008u;
            pll1cr = 0x00000007;
            per = 0x0000001F;
            smr = 0x00000001;
            mdivr = 0x00000000;
            pdivr = 0x00000000;
            rstr = 0x00000000;
            pll2cr = 0x00000000;
            var adcWas = (bootcr & AdcEnableBit) != 0;
            bootcr = 0x01C0u | (pkg64 ? 0x0200u : 0u) | (bootPins & 0x3u);
            if(adcWas && (bootcr & AdcEnableBit) == 0)
            {
                // Keep the ADC model in sync even if its own Reset ran before ours.
                AdcPowerChanged?.Invoke(false);
            }
            pwrcr = 0x00000000;
            wrenTimer.Enabled = false;
            pll2LockTimer.Enabled = false;
            standbyPending = false;
            IsInLowPowerMode = false;
            CurrentLowPowerMode = LowPowerMode.None;
            if(!bootRemapInitialized)
            {
                // First Reset runs from the constructor, before the .repl registration pass:
                // registering memories here would collide with that pass. The platform
                // descriptions already alias the boot memory at 0x00000000, so just adopt
                // the boot-pin mode as active; later resets/BOOTCR writes go through
                // ApplyBootRemap normally.
                bootRemapInitialized = true;
                currentBootMode = bootPins & 0x3u;
            }
            else if(currentBootMode != (bootPins & 0x3u) || !IsBootMemoryAliased(bootPins & 0x3u))
            {
                // Also remap when the mode matches but the alias at 0x00000000 is not
                // actually installed (platforms whose .repl does not alias the boot memory)
                if(!ApplyBootRemap(bootPins & 0x3u))
                {
                    bootcr = (bootcr & ~0x3u) | (currentBootMode & 0x3u);
                }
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
            var mdiv = 1u << (int)(mdivr & 0x3u);
            var mclk = Math.Max(1ul, sysClk / mdiv);
            wrenTimer.Frequency = mclk;

            var pdiv2 = 1u << (int)((pdivr >> 8) & 0x3u);
            var apb2 = Math.Max(1ul, sysClk / pdiv2);
            if(apb2 != CurrentApb2ClockHz)
            {
                CurrentApb2ClockHz = apb2;
                PeripheralClockChanged?.Invoke(apb2);
            }
        }

        private void UpdateLowPowerState()
        {
            if((pwrcr & (1u << 6)) != 0)
            {
                CurrentLowPowerMode = LowPowerMode.Standby;
                IsInLowPowerMode = true;
            }
            else if((ccr & 0x0004u) != 0)
            {
                CurrentLowPowerMode = LowPowerMode.LpWfi;
                IsInLowPowerMode = true;
            }
            else if((ccr & 0x0002u) != 0)
            {
                CurrentLowPowerMode = LowPowerMode.Wfi;
                IsInLowPowerMode = true;
            }
            else if((smr & 0x0001u) == 0)
            {
                CurrentLowPowerMode = LowPowerMode.Stop;
                IsInLowPowerMode = true;
            }
            else
            {
                CurrentLowPowerMode = LowPowerMode.None;
                IsInLowPowerMode = false;
            }
        }

        private bool IsBootMemoryAliased(uint bootMode)
        {
            var target = bootMode == 0x2u ? sram : bootMode == 0x3u ? emi : flash;
            if(target == null)
            {
                return true; // no boot memory to alias in this platform
            }
            var atZero = machine.GetSystemBus(this).WhatIsAt(0x00000000);
            return atZero != null && ReferenceEquals(atZero.Peripheral, target);
        }

        private bool ApplyBootRemap(uint bootMode)
        {
            if(bootMode == currentBootMode)
            {
                return true;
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
            else if(bootMode <= 0x1u && flash != null)
            {
                target = flash;
            }
            if(target == null)
            {
                this.Log(LogLevel.Warning, "BOOTCR boot mode 0x{0:X} ignored: target memory is absent; keeping active mode 0x{1:X}", bootMode, currentBootMode);
                return false;
            }

            var bootWindowSize = Math.Min((ulong)target.Size, 0x00040000UL);
            if(sysbus.WhatIsAt(0x00000000) != null)
            {
                sysbus.UnregisterFromAddress(0x00000000);
            }
            sysbus.Register(target, new BusRangeRegistration(0x00000000, bootWindowSize));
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

            try
            {
                foreach(var cpu in sysbus.GetCPUs())
                {
                    if(cpu is TranslationCPU tcpu)
                    {
                        tcpu.InvalidateTranslationBlocks();
                    }
                }
            }
            catch(Exception ex)
            {
                this.Log(LogLevel.Debug, "Failed to invalidate CPU translation blocks on boot remap: {0}", ex.Message);
            }
            return true;
        }

        private void DefineRegisters()
        {
            Registers.RCCU_CCR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => ccr,
                    writeCallback: (_, val) =>
                    {
                        ccr = (uint)val;
                        UpdateLowPowerState();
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
                        // Bits [14:11] are W1C (rc_w1), bit 1 (LOCK) is RO
                        const uint w1cMask = 0x7800u;
                        var clearedFlags = cfr & ~(v & w1cMask);
                        cfr = (clearedFlags & (0x00000002u | w1cMask)) | (v & ~(0x00000002u | w1cMask));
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
                    writeCallback: (_, val) =>
                    {
                        var v = (uint)val & 0x0003u;
                        if((v & 0x1u) == 0 && (EicController?.HasPendingInterruptWithoutIvrRead ?? false))
                        {
                            this.Log(LogLevel.Warning, "RCCU_SMR.HALT blocked by pending interrupt without EIC_IVR read (silicon erratum)");
                            v |= 0x1u;
                        }
                        smr = v;
                        UpdateLowPowerState();
                    }, name: "RCCU_SMR");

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
                        var prevLock = pll2cr & (1u << 15);
                        pll2cr = ((uint)val & 0x07FFu) | prevLock;
                        if((pll2cr & (1u << 7)) != 0)
                        {
                            if((pll2cr & (1u << 15)) == 0)
                            {
                                pll2LockTimer.Reset();
                                pll2LockTimer.Enabled = true;
                            }
                        }
                        else
                        {
                            pll2LockTimer.Enabled = false;
                            pll2cr &= ~(1u << 15);
                        }
                    }, name: "PCU_PLL2CR");

            Registers.PCU_BOOTCR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => bootcr,
                    writeCallback: (_, val) =>
                    {
                        // RM0002 §2.6.10: [15:10] reserved RAZ/WI, bit 9 PKG64 RO,
                        // bit 8 reserved RO fixed 1, bits 7:6 HDLC/CAN RO, bits 5:0 R/W.
                        const uint roMask = 0x02C0u; // PKG64 + HDLC + CAN
                        var roBits = bootcr & roMask;
                        var next = roBits | 0x0100u | ((uint)val & 0x003Fu);
                        var nextBm = next & 0x3u;
                        var adcWas = (bootcr & AdcEnableBit) != 0;
                        if(nextBm != currentBootMode)
                        {
                            this.Log(LogLevel.Info, "BOOTCR boot mode changed to 0x{0:X}", nextBm);
                            if(!ApplyBootRemap(nextBm))
                            {
                                next = (next & ~0x3u) | (currentBootMode & 0x3u);
                            }
                        }
                        bootcr = next;
                        var adcNow = (bootcr & AdcEnableBit) != 0;
                        if(adcNow != adcWas)
                        {
                            AdcPowerChanged?.Invoke(adcNow);
                        }
                    }, name: "PCU_BOOTCR");

            Registers.PCU_PWRCR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => pwrcr,
                    writeCallback: (_, val) =>
                    {
                        var v = (uint)val & 0xFFFFu;
                        if((pwrcr & (1u << 15)) == 0)
                        {
                            if((v & (1u << 15)) != 0)
                            {
                                pwrcr |= (1u << 15);
                                wrenTimer.Reset();
                                wrenTimer.Enabled = true;
                            }
                            return;
                        }

                        // WREN=1: bits 14:10 are read-only, bits 9:3 are writable, and
                        // WREN itself is set-only (hardware clears it after 64 MCLK cycles).
                        pwrcr = (pwrcr & 0x7C00u) | (v & 0x03F8u) | (1u << 15);
                        UpdateLowPowerState();
                        if((pwrcr & (1u << 6)) != 0)
                        {
                            EnterStandbyIfDeterministic();
                        }
                    }, name: "PCU_PWRCR");
        }

        private readonly MappedMemory flash;
        private readonly MappedMemory sram;
        private readonly MappedMemory emi;
        private readonly ulong baseOscillatorHz;
        private readonly uint bootPins;
        private readonly bool pkg64;
        private readonly LimitTimer wrenTimer;
        private readonly LimitTimer pll2LockTimer;
        private const uint AdcEnableBit = 1u << 5; // RM0002 §2.6.10 PCU_BOOTCR.ADC_EN
        private uint currentBootMode = 0x0u;
        private bool bootRemapInitialized;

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
        private STR71x_RTC rtc;
        private bool standbyPending;
        private bool standbyWakePending;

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
