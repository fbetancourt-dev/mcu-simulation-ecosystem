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
using Antmicro.Renode.Peripherals.Miscellaneous;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Timers
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_WDG : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_WDG(IMachine machine, ulong frequency = 48000000, STR71x_PRCCU prccu = null, STR71x_APBBridge apb2 = null, int apbBit = -1) : base(machine)
        {
            this.prccu = prccu;
            this.defaultFrequency = frequency;
            IRQ = new GPIO();
            timer = new LimitTimer(
                machine.ClockSource,
                frequency,
                this,
                "STR71x_WDG",
                limit: 0xFFFF,
                direction: Direction.Descending,
                workMode: WorkMode.Periodic,
                enabled: false,
                eventEnabled: true,
                autoUpdate: true,
                divider: 256);
            timer.LimitReached += OnLimitReached;
            if(prccu != null)
            {
                prccu.PeripheralClockChanged += f => UpdateTimerFrequency();
            }
            if(apb2 != null && apbBit >= 0)
            {
                apb2.ClockGatingChanged += ckdis =>
                {
                    clockGated = (ckdis & (1u << apbBit)) != 0;
                    timer.Enabled = (!clockGated || (cr & 0x0004) != 0) && (cr & 0x0003) != 0;
                };
            }
            DefineRegisters();
            Reset();
        }

        public override void Reset()
        {
            base.Reset();
            timer.Reset();
            timer.Limit = 0xFFFF;
            timer.Value = 0xFFFF;
            timer.Divider = 0x00FF + 1;
            cr = 0x0000;
            pr = 0x00FF;
            vr = 0xFFFF;
            sr = 0x0000;
            mr = 0x0000;
            armed = false;
            clockGated = false;
            UpdateTimerFrequency();
            UpdateInterrupt();
        }

        public GPIO IRQ { get; }

        public long Size => 0x1000;

        private void OnLimitReached()
        {
            sr |= 0x0001;
            if((cr & 0x0001) != 0)
            {
                this.Log(LogLevel.Warning, "STR71x_WDG expired in watchdog mode, requesting machine reset");
                prccu?.RecordResetCause(0x0004u);
                UpdateInterrupt();
                machine.RequestReset();
                return;
            }
            if((cr & 0x0002) != 0)
            {
                timer.Value = vr;
            }
            UpdateInterrupt();
        }

        private void UpdateTimerFrequency()
        {
            if((cr & 0x0004) != 0) // EE (bit 2): 1 = 32.768 kHz RTC clock
            {
                timer.Frequency = 32768;
            }
            else
            {
                timer.Frequency = (prccu != null && prccu.CurrentApb2ClockHz > 0) ? prccu.CurrentApb2ClockHz : defaultFrequency;
            }
        }

        private void UpdateInterrupt()
        {
            IRQ.Set((sr & 0x0001) != 0 && (mr & 0x0001) != 0);
        }

        private void DefineRegisters()
        {
            Registers.CR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => cr,
                    writeCallback: (_, val) =>
                    {
                        var oldWe = (cr & 0x0001) != 0;
                        var stickyWe = (ushort)(cr & 0x0001);
                        // EE (bit 2) is write-protected once WE (bit 0) is set
                        var newEe = oldWe ? (ushort)(cr & 0x0004) : (ushort)(val & 0x0004);
                        cr = (ushort)(((ushort)val & 0x0003) | stickyWe | newEe);
                        var newWe = (cr & 0x0001) != 0;
                        UpdateTimerFrequency();
                        // Reload on SC=1 in free-running mode (!WE), or on 0->1 transition of WE
                        if((!oldWe && newWe) || (!newWe && (val & 0x0002) != 0))
                        {
                            timer.Value = vr;
                        }
                        timer.Enabled = (!clockGated || (cr & 0x0004) != 0) && (cr & 0x0003) != 0;
                    }, name: "WDG_CR")
                .WithReservedBits(16, 16);

            Registers.PR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => pr,
                    writeCallback: (_, val) =>
                    {
                        pr = (ushort)(val & 0x00FF);
                        timer.Divider = (ulong)(pr + 1);
                    }, name: "WDG_PR")
                .WithReservedBits(16, 16);

            Registers.VR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => vr,
                    writeCallback: (_, val) =>
                    {
                        vr = (ushort)val;
                        timer.Limit = System.Math.Max(1u, vr);
                        timer.Value = vr;
                    }, name: "WDG_VR")
                .WithReservedBits(16, 16);

            Registers.CNT.Define(this)
                .WithValueField(0, 16, FieldMode.Read,
                    valueProviderCallback: _ => (ushort)timer.Value,
                    name: "WDG_CNT")
                .WithReservedBits(16, 16);

            Registers.SR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => sr,
                    writeCallback: (_, val) =>
                    {
                        sr &= (ushort)val; // rc_w0
                        UpdateInterrupt();
                    }, name: "WDG_SR")
                .WithReservedBits(16, 16);

            Registers.MR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => mr,
                    writeCallback: (_, val) =>
                    {
                        mr = (ushort)(val & 0x0001);
                        UpdateInterrupt();
                    }, name: "WDG_MR")
                .WithReservedBits(16, 16);

            Registers.KR.Define(this)
                .WithValueField(0, 16, FieldMode.Write,
                    writeCallback: (_, val) =>
                    {
                        var v = (ushort)val;
                        if((cr & 0x0001) == 0)
                        {
                            armed = false;
                        }
                        else if(v == 0xA55A)
                        {
                            armed = true;
                        }
                        else if(v == 0x5AA5 && armed)
                        {
                            armed = false;
                            timer.Value = vr;
                        }
                        else
                        {
                            armed = false;
                        }
                    }, name: "WDG_KR")
                .WithReservedBits(16, 16);
        }

        private readonly STR71x_PRCCU prccu;
        private readonly ulong defaultFrequency;
        private readonly LimitTimer timer;
        private bool clockGated;
        private ushort cr;
        private ushort pr;
        private ushort vr;
        private ushort sr;
        private ushort mr;
        private bool armed;

        private enum Registers : long
        {
            CR  = 0x00,
            PR  = 0x04,
            VR  = 0x08,
            CNT = 0x0C,
            SR  = 0x10,
            MR  = 0x14,
            KR  = 0x18,
        }
    }
}
