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
using System;

namespace Antmicro.Renode.Peripherals.Timers
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_RTC : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_RTC(IMachine machine, ulong frequency = 32768, STR71x_APBBridge apb = null, int apbBit = -1, STR71x_PRCCU prccu = null) : base(machine)
        {
            this.apb = apb;
            this.apbBit = apbBit;
            prccu?.AttachRtc(this);
            IRQ = new GPIO();
            timer = new LimitTimer(
                machine.ClockSource,
                frequency,
                this,
                "STR71x_RTC",
                limit: 0x8000,
                direction: Direction.Ascending,
                workMode: WorkMode.Periodic,
                enabled: true,
                eventEnabled: true,
                autoUpdate: true,
                divider: 1);
            timer.LimitReached += OnSecondTick;

            DefineRegisters();
            Reset();
        }

        public override void WriteDoubleWord(long offset, uint value)
        {
            if(apb != null && apbBit >= 0 && !apb.IsPeripheralClockEnabled(apbBit))
            {
                return;
            }
            base.WriteDoubleWord(offset, value);
        }

        private readonly STR71x_APBBridge apb;
        private readonly int apbBit;

        public override void Reset()
        {
            base.Reset();
            if(standbyWakePreserve)
            {
                // RM0002 §2.5.5: the backup domain keeps the RTC counter, prescaler,
                // alarm and flags across STANDBY; only the V18 domain is reset.
                standbyWakePreserve = false;
                timer.Limit = prl + 1;
                timer.Enabled = prl != 0;
                crl = (ushort)(0x0028 | (crl & 0x0007)); // RTOFF | RSF + SECF/ALRF/OWF
                pendingCounter = counter;
                pendingPrl = prl;
                pendingAlr = alr;
                counterDirty = false;
                prlDirty = false;
                alrDirty = false;
                UpdateInterrupt();
                return;
            }
            timer.Reset();
            timer.Limit = 0x8000;
            timer.Divider = 1;
            timer.Enabled = true;
            counter = 0;
            pendingCounter = 0;
            crh = 0x0000;
            crl = 0x0028; // RTOFF = 1 | RSF = 1 (synchronized)
            prl = 0x00007FFF;
            pendingPrl = 0x00007FFF;
            alr = 0xFFFFFFFF;
            pendingAlr = 0xFFFFFFFF;
            prlDirty = false;
            counterDirty = false;
            alrDirty = false;
            IRQ.Unset();
        }

        public GPIO IRQ { get; }

        public event Action Alarm;

        public bool IsAlarmArmed => alr != 0xFFFFFFFF;

        public uint Counter => counter;

        public uint AlarmValue => alr;

        public void PrepareStandbyWake()
        {
            standbyWakePreserve = true;
            crl |= 0x0002; // ALRF: the alarm caused the STANDBY wake
            UpdateInterrupt();
        }

        public long Size => 0x1000;

        private void OnSecondTick()
        {
            if(prl == 0)
            {
                return;
            }
            counter++;
            crl |= 0x0001; // SECF
            var alarmMatch = counter == alr;
            if(alarmMatch)
            {
                crl |= 0x0002; // ALRF
            }
            if(counter == 0)
            {
                crl |= 0x0004; // OWF
            }
            UpdateInterrupt();
            if(alarmMatch)
            {
                Alarm?.Invoke();
            }
        }

        private void UpdateInterrupt()
        {
            var active = ((crl & 0x0007) & (crh & 0x0007)) != 0;
            IRQ.Set(active);
        }

        private void DefineRegisters()
        {
            Registers.CRH.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => crh,
                    writeCallback: (_, val) =>
                    {
                        crh = (ushort)(val & 0x000F);
                        UpdateInterrupt();
                    }, name: "RTC_CRH")
                .WithReservedBits(16, 16);

            Registers.CRL.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => crl,
                    writeCallback: (_, val) =>
                    {
                        var v = (ushort)val;
                        var wasCnf = (crl & 0x0010) != 0;
                        var nowCnf = (v & 0x0010) != 0;

                        if(!wasCnf && nowCnf)
                        {
                            pendingPrl = prl;
                            pendingCounter = counter;
                            pendingAlr = alr;
                            prlDirty = false;
                            counterDirty = false;
                            alrDirty = false;
                        }
                        else if(wasCnf && !nowCnf)
                        {
                            CommitPendingConfiguration();
                        }

                        // SECF/ALRF/OWF (bits 2:0) are rc_w0 (write 0 clears, write 1 has no effect);
                        // RSF (bit 3) is set by hardware when CNF clears or stays synchronized
                        var rsf = !nowCnf ? (ushort)0x0008 : (ushort)(crl & v & 0x0008);
                        crl = (ushort)(0x0020 | (crl & (v & 0x0007)) | rsf | (v & 0x0010));
                        UpdateInterrupt();
                    }, name: "RTC_CRL")
                .WithReservedBits(16, 16);

            Registers.PRLH.Define(this)
                .WithValueField(0, 16, FieldMode.Write,
                    writeCallback: (_, val) =>
                    {
                        if((crl & 0x0010) == 0) // Requires CNF == 1
                        {
                            return;
                        }
                        pendingPrl = (pendingPrl & 0x0000FFFFu) | (((uint)val & 0xFu) << 16);
                        prlDirty = true;
                    }, name: "RTC_PRLH")
                .WithReservedBits(16, 16);

            Registers.PRLL.Define(this)
                .WithValueField(0, 16, FieldMode.Write,
                    writeCallback: (_, val) =>
                    {
                        if((crl & 0x0010) == 0) // Requires CNF == 1
                        {
                            return;
                        }
                        pendingPrl = (pendingPrl & 0xFFFF0000u) | ((uint)val & 0xFFFFu);
                        prlDirty = true;
                    }, name: "RTC_PRLL")
                .WithReservedBits(16, 16);

            Registers.DIVH.Define(this)
                .WithValueField(0, 16, FieldMode.Read,
                    valueProviderCallback: _ =>
                    {
                        var div = prl >= (uint)timer.Value ? prl - (uint)timer.Value : 0u;
                        return (ushort)((div >> 16) & 0xF);
                    },
                    name: "RTC_DIVH")
                .WithReservedBits(16, 16);

            Registers.DIVL.Define(this)
                .WithValueField(0, 16, FieldMode.Read,
                    valueProviderCallback: _ =>
                    {
                        var div = prl >= (uint)timer.Value ? prl - (uint)timer.Value : 0u;
                        return (ushort)(div & 0xFFFF);
                    },
                    name: "RTC_DIVL")
                .WithReservedBits(16, 16);

            Registers.CNTH.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => (ushort)((counter >> 16) & 0xFFFF),
                    writeCallback: (_, val) =>
                    {
                        if((crl & 0x0010) == 0) // Requires CNF == 1
                        {
                            return;
                        }
                        pendingCounter = (pendingCounter & 0x0000FFFFu) | (((uint)val & 0xFFFFu) << 16);
                        counterDirty = true;
                    }, name: "RTC_CNTH")
                .WithReservedBits(16, 16);

            Registers.CNTL.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => (ushort)(counter & 0xFFFF),
                    writeCallback: (_, val) =>
                    {
                        if((crl & 0x0010) == 0) // Requires CNF == 1
                        {
                            return;
                        }
                        pendingCounter = (pendingCounter & 0xFFFF0000u) | ((uint)val & 0xFFFFu);
                        counterDirty = true;
                    }, name: "RTC_CNTL")
                .WithReservedBits(16, 16);

            Registers.ALRH.Define(this)
                .WithValueField(0, 16, FieldMode.Write,
                    writeCallback: (_, val) =>
                    {
                        if((crl & 0x0010) == 0) // Requires CNF == 1
                        {
                            return;
                        }
                        pendingAlr = (pendingAlr & 0x0000FFFFu) | (((uint)val & 0xFFFFu) << 16);
                        alrDirty = true;
                    },
                    name: "RTC_ALRH")
                .WithReservedBits(16, 16);

            Registers.ALRL.Define(this)
                .WithValueField(0, 16, FieldMode.Write,
                    writeCallback: (_, val) =>
                    {
                        if((crl & 0x0010) == 0) // Requires CNF == 1
                        {
                            return;
                        }
                        pendingAlr = (pendingAlr & 0xFFFF0000u) | ((uint)val & 0xFFFFu);
                        alrDirty = true;
                    },
                    name: "RTC_ALRL")
                .WithReservedBits(16, 16);
        }

        private void CommitPendingConfiguration()
        {
            if(prlDirty)
            {
                prl = pendingPrl;
                timer.Enabled = false;
                if(prl == 0)
                {
                    timer.Value = 0;
                }
                else
                {
                    timer.Limit = prl + 1;
                    timer.Value = 0;
                    timer.Enabled = true;
                }
                prlDirty = false;
            }
            if(counterDirty)
            {
                counter = pendingCounter;
                counterDirty = false;
            }
            if(alrDirty)
            {
                alr = pendingAlr;
                alrDirty = false;
            }
        }

        private readonly LimitTimer timer;
        private uint counter;
        private uint pendingCounter;
        private ushort crh;
        private ushort crl;
        private uint prl;
        private uint pendingPrl;
        private uint alr;
        private uint pendingAlr;
        private bool prlDirty;
        private bool counterDirty;
        private bool alrDirty;
        private bool standbyWakePreserve;

        private enum Registers : long
        {
            CRH  = 0x00,
            CRL  = 0x04,
            PRLH = 0x08,
            PRLL = 0x0C,
            DIVH = 0x10,
            DIVL = 0x14,
            CNTH = 0x18,
            CNTL = 0x1C,
            ALRH = 0x20,
            ALRL = 0x24,
        }
    }
}
