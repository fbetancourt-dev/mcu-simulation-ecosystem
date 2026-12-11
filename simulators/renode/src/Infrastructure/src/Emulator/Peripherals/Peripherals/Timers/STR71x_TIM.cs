//
// Copyright (c) 2026 Antmicro / MCU Simulation Ecosystem
//
// This file is licensed under the MIT License.
// Full license text is available in 'licenses/MIT.txt'.
//
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Miscellaneous;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Timers
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_TIM : BasicDoubleWordPeripheral, IGPIOReceiver, IKnownSize
    {
        public STR71x_TIM(IMachine machine, ulong frequency = 48000000, STR71x_PRCCU prccu = null, STR71x_APBBridge apb2 = null, int apbBit = -1, bool hasDedicatedOutputs = false) : base(machine)
        {
            this.prccu = prccu;
            this.apb2 = apb2;
            this.apbBit = apbBit;
            this.hasDedicatedOutputs = hasDedicatedOutputs;
            IRQ = new GPIO();
            OverflowIRQ = new GPIO();
            OutputCompare1IRQ = new GPIO();
            OutputCompare2IRQ = new GPIO();
            PwmA = new GPIO();
            PwmB = new GPIO();

            timer = new LimitTimer(
                machine.ClockSource,
                frequency,
                this,
                "STR71x_TIM",
                limit: 0x10000,
                direction: Direction.Ascending,
                workMode: WorkMode.Periodic,
                enabled: false,
                eventEnabled: true,
                autoUpdate: true);
            timer.LimitReached += OnLimitReached;

            compareTimerA = new LimitTimer(
                machine.ClockSource,
                frequency,
                this,
                "STR71x_TIM_OCA",
                limit: 0xFFFF,
                direction: Direction.Ascending,
                workMode: WorkMode.OneShot,
                enabled: false,
                eventEnabled: true,
                autoUpdate: false);
            compareTimerA.LimitReached += () =>
            {
                if((cr1 & BitPWM) == 0)
                {
                    sr |= BitOCFA;
                }
                if((cr1 & BitOCAE) != 0)
                {
                    PwmA.Set((cr1 & BitOLVLA) != 0);
                }
                if((cr1 & BitOPM) != 0)
                {
                    opmActive = false;
                }
                UpdateInterrupts();
            };

            compareTimerB = new LimitTimer(
                machine.ClockSource,
                frequency,
                this,
                "STR71x_TIM_OCB",
                limit: 0xFFFF,
                direction: Direction.Ascending,
                workMode: WorkMode.OneShot,
                enabled: false,
                eventEnabled: true,
                autoUpdate: false);
            compareTimerB.LimitReached += () =>
            {
                if((cr1 & BitPWM) == 0)
                {
                    sr |= BitOCFB;
                }
                if((cr1 & BitOCBE) != 0)
                {
                    PwmB.Set((cr1 & BitOLVLB) != 0);
                }
                if((cr1 & (BitPWM | BitOPM)) != 0)
                {
                    timer.Value = 0xFFFC;
                    if((cr1 & BitPWM) != 0 && (cr1 & BitOCAE) != 0)
                    {
                        PwmA.Set((cr1 & BitOLVLA) == 0);
                    }
                    ScheduleCompareTimers();
                }
                UpdateInterrupts();
            };

            if(prccu != null)
            {
                prccu.PeripheralClockChanged += UpdateFrequency;
            }
            if(apb2 != null && apbBit >= 0)
            {
                apb2.ClockGatingChanged += ckdis =>
                {
                    clockGated = (ckdis & (1u << apbBit)) != 0;
                    timer.Enabled = !clockGated && (cr1 & BitEN) != 0;
                    ScheduleCompareTimers();
                };
            }

            DefineRegisters();
            Reset();
        }

        public void OnGPIO(int number, bool value)
        {
            if(number < 0 || number >= 2)
            {
                return;
            }
            var prev = lastCaptureState[number];
            lastCaptureState[number] = value;
            if(value == prev || clockGated || (cr1 & BitEN) == 0)
            {
                return;
            }
            if(number == 0)
            {
                var risingEdge = (cr1 & BitIEDGA) != 0;
                if(value == risingEdge)
                {
                    icar = (ushort)timer.Value;
                    sr |= BitICFA;
                    if((cr1 & BitOPM) != 0 && !opmActive)
                    {
                        opmActive = true;
                        timer.Value = 0xFFFC;
                        if((cr1 & BitOCAE) != 0)
                        {
                            PwmA.Set((cr1 & BitOLVLB) != 0);
                        }
                        ScheduleCompareTimers();
                    }
                    UpdateInterrupts();
                }
            }
            else
            {
                var risingEdge = (cr1 & BitIEDGB) != 0;
                if(value == risingEdge)
                {
                    icbr = (ushort)timer.Value;
                    sr |= BitICFB;
                    UpdateInterrupts();
                }
            }
        }

        public override void Reset()
        {
            base.Reset();
            timer.Reset();
            compareTimerA.Reset();
            compareTimerB.Reset();
            if(prccu != null && prccu.CurrentApb2ClockHz > 0)
            {
                UpdateFrequency(prccu.CurrentApb2ClockHz);
            }
            timer.Value = 0xFFFC;
            timer.Divider = 1;
            compareTimerA.Divider = 1;
            compareTimerB.Divider = 1;
            clockGated = (apb2 != null && apbBit >= 0) && !apb2.IsPeripheralClockEnabled(apbBit);
            icar = 0;
            icbr = 0;
            ocar = 0x8000;
            ocbr = 0x8000;
            cr1 = 0;
            cr2 = 0;
            sr = 0;
            lastCaptureState[0] = false;
            lastCaptureState[1] = false;
            opmActive = false;
            PwmA.Unset();
            PwmB.Unset();
            UpdateInterrupts();
        }

        public GPIO IRQ { get; }
        public GPIO OverflowIRQ { get; }
        public GPIO OutputCompare1IRQ { get; }
        public GPIO OutputCompare2IRQ { get; }
        public GPIO PwmA { get; }
        public GPIO PwmB { get; }

        public long Size => 0x1000;

        private void UpdateFrequency(ulong newFrequency)
        {
            timer.Frequency = newFrequency;
            compareTimerA.Frequency = newFrequency;
            compareTimerB.Frequency = newFrequency;
        }

        private void OnLimitReached()
        {
            sr |= BitTOF;
            if((cr1 & BitPWM) != 0)
            {
                if((cr1 & BitOCAE) != 0)
                {
                    PwmA.Set((cr1 & BitOLVLA) == 0);
                }
                if((cr1 & BitOCBE) != 0)
                {
                    PwmB.Set((cr1 & BitOLVLB) == 0);
                }
            }
            ScheduleCompareTimers();
            UpdateInterrupts();
        }

        private void ScheduleCompareTimers()
        {
            var running = !clockGated && (cr1 & BitEN) != 0;
            var cur = (ushort)timer.Value;
            var divider = (ulong)((cr2 & 0xFF) + 1);

            compareTimerA.Enabled = false;
            if(running)
            {
                var deltaA = (uint)((ocar - cur) & 0xFFFF);
                if(deltaA == 0)
                {
                    deltaA = 0x10000u;
                }
                compareTimerA.Divider = divider;
                compareTimerA.Limit = deltaA;
                compareTimerA.Value = 0;
                compareTimerA.Enabled = true;
            }

            compareTimerB.Enabled = false;
            if(running)
            {
                var deltaB = (uint)((ocbr - cur) & 0xFFFF);
                if(deltaB == 0)
                {
                    deltaB = 0x10000u;
                }
                compareTimerB.Divider = divider;
                compareTimerB.Limit = deltaB;
                compareTimerB.Value = 0;
                compareTimerB.Enabled = true;
            }
        }

        private void UpdateInterrupts()
        {
            var tofPending = (sr & BitTOF) != 0 && (cr2 & BitTOIE) != 0;
            var oc1Pending = (sr & BitOCFA) != 0 && (cr2 & BitOC1IE) != 0;
            var oc2Pending = (sr & BitOCFB) != 0 && (cr2 & BitOC2IE) != 0;
            var ic1Pending = (sr & BitICFA) != 0 && (cr2 & BitIC1IE) != 0;
            var ic2Pending = (sr & BitICFB) != 0 && (cr2 & BitIC2IE) != 0;

            OverflowIRQ.Set(tofPending);
            OutputCompare1IRQ.Set(oc1Pending);
            OutputCompare2IRQ.Set(oc2Pending);
            IRQ.Set(tofPending || oc1Pending || oc2Pending || ic1Pending || ic2Pending);
        }

        private void DefineRegisters()
        {
            Registers.ICAR.Define(this)
                .WithValueField(0, 16, FieldMode.Read, valueProviderCallback: _ => icar, name: "ICAR")
                .WithReservedBits(16, 16);

            Registers.ICBR.Define(this)
                .WithValueField(0, 16, FieldMode.Read, valueProviderCallback: _ => icbr, name: "ICBR")
                .WithReservedBits(16, 16);

            Registers.OCAR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => ocar,
                    writeCallback: (_, val) =>
                    {
                        ocar = (ushort)val;
                        ScheduleCompareTimers();
                    }, name: "OCAR")
                .WithReservedBits(16, 16);

            Registers.OCBR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => ocbr,
                    writeCallback: (_, val) =>
                    {
                        ocbr = (ushort)val;
                        ScheduleCompareTimers();
                    }, name: "OCBR")
                .WithReservedBits(16, 16);

            Registers.CNTR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => (ushort)timer.Value,
                    writeCallback: (_, __) =>
                    {
                        timer.Value = 0xFFFC;
                        ScheduleCompareTimers();
                    }, name: "CNTR")
                .WithReservedBits(16, 16);

            Registers.CR1.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => cr1,
                    writeCallback: (_, val) =>
                    {
                        cr1 = (ushort)(val & 0xCFFF);
                        if((cr1 & BitEN) == 0 || (cr1 & BitOPM) == 0)
                        {
                            opmActive = false;
                        }
                        timer.Enabled = !clockGated && (cr1 & BitEN) != 0;
                        ScheduleCompareTimers();
                    }, name: "CR1")
                .WithReservedBits(16, 16);

            Registers.CR2.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => cr2,
                    writeCallback: (_, val) =>
                    {
                        cr2 = (ushort)(val & 0xF8FF);
                        timer.Divider = (ulong)((cr2 & 0xFF) + 1);
                        ScheduleCompareTimers();
                        UpdateInterrupts();
                    }, name: "CR2")
                .WithReservedBits(16, 16);

            Registers.SR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => sr,
                    writeCallback: (_, val) =>
                    {
                        sr &= (ushort)val; // rc_w0
                        UpdateInterrupts();
                    }, name: "SR")
                .WithReservedBits(16, 16);
        }

        private readonly STR71x_PRCCU prccu;
        private readonly bool hasDedicatedOutputs;
        private bool clockGated;
        private readonly LimitTimer timer;
        private readonly LimitTimer compareTimerA;
        private readonly LimitTimer compareTimerB;
        private ushort icar;
        private ushort icbr;
        private ushort ocar;
        private ushort ocbr;
        private ushort cr1;
        private ushort cr2;
        private ushort sr;
        private readonly STR71x_APBBridge apb2;
        private readonly int apbBit;
        private readonly bool[] lastCaptureState = new bool[2];
        private bool opmActive;

        private const ushort BitECKEN = 1 << 0;
        private const ushort BitEXEDG = 1 << 1;
        private const ushort BitIEDGA = 1 << 2;
        private const ushort BitIEDGB = 1 << 3;
        private const ushort BitPWM   = 1 << 4;
        private const ushort BitOPM   = 1 << 5;
        private const ushort BitOCAE  = 1 << 6;
        private const ushort BitOCBE  = 1 << 7;
        private const ushort BitOLVLA = 1 << 8;
        private const ushort BitOLVLB = 1 << 9;
        private const ushort BitFOLVA = 1 << 10;
        private const ushort BitFOLVB = 1 << 11;
        private const ushort BitPWMI  = 1 << 14;
        private const ushort BitEN    = 1 << 15;
        private const ushort BitOC2IE = 1 << 11;
        private const ushort BitIC2IE = 1 << 12;
        private const ushort BitTOIE  = 1 << 13;
        private const ushort BitOC1IE = 1 << 14;
        private const ushort BitIC1IE = 1 << 15;
        private const ushort BitOCFB  = 1 << 11;
        private const ushort BitICFB  = 1 << 12;
        private const ushort BitTOF   = 1 << 13;
        private const ushort BitOCFA  = 1 << 14;
        private const ushort BitICFA  = 1 << 15;

        private enum Registers : long
        {
            ICAR = 0x00,
            ICBR = 0x04,
            OCAR = 0x08,
            OCBR = 0x0C,
            CNTR = 0x10,
            CR1  = 0x14,
            CR2  = 0x18,
            SR   = 0x1C,
        }
    }
}
