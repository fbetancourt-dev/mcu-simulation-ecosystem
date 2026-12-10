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

namespace Antmicro.Renode.Peripherals.IRQControllers
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_XTI : BasicDoubleWordPeripheral, IGPIOReceiver, IKnownSize
    {
        public STR71x_XTI(IMachine machine, STR71x_APBBridge apb = null, int apbBit = -1) : base(machine)
        {
            this.apb = apb;
            this.apbBit = apbBit;
            IRQ = new GPIO();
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

        public void OnGPIO(int number, bool value)
        {
            if(number < 0 || number >= 16)
            {
                return;
            }

            var mask = (ushort)(1 << number);
            var prev = (lastPinState & mask) != 0;
            if(value)
            {
                lastPinState |= mask;
            }
            else
            {
                lastPinState &= unchecked((ushort)~mask);
            }
            if(value == prev)
            {
                return;
            }

            var rising = (tr & mask) != 0;
            if(value == rising)
            {
                pr |= mask;
                if(IsInStopMode && (mr & mask) != 0)
                {
                    IsInStopMode = false;
                    ctrl &= unchecked((byte)~0x04);
                }
                UpdateInterrupt();
            }
        }

        public override void Reset()
        {
            base.Reset();
            sr = 0;
            ctrl = 0;
            mr = 0;
            tr = 0;
            pr = 0;
            lastPinState = 0;
            stopSequenceState = StopSequenceState.Idle;
            IsInStopMode = false;
            IRQ.Unset();
        }

        public bool IsInStopMode { get; private set; }

        public GPIO IRQ { get; }

        public long Size => 0x1000;

        private void UpdateInterrupt()
        {
            var id1 = (ctrl & 0x02) != 0;
            var pending = ((pr & mr) != 0) || (sr != 0);
            IRQ.Set(id1 && pending);
        }

        private void DefineRegisters()
        {
            Registers.SR.Define(this)
                .WithValueField(0, 8,
                    valueProviderCallback: _ => (byte)(sr | (((pr & mr) != 0) ? 0x01 : 0x00)),
                    writeCallback: (_, val) =>
                    {
                        sr = (byte)val;
                        UpdateInterrupt();
                    },
                    name: "XTI_SR")
                .WithReservedBits(8, 24);

            Registers.CTRL.Define(this)
                .WithValueField(0, 8,
                    valueProviderCallback: _ => ctrl,
                    writeCallback: (_, val) =>
                    {
                        var stopBit = (val & 0x04) != 0;
                        switch(stopSequenceState)
                        {
                            case StopSequenceState.Idle:
                                stopSequenceState = stopBit ? StopSequenceState.GotFirstOne : StopSequenceState.Idle;
                                break;
                            case StopSequenceState.GotFirstOne:
                                stopSequenceState = stopBit ? StopSequenceState.GotFirstOne : StopSequenceState.GotZero;
                                break;
                            case StopSequenceState.GotZero:
                                if(stopBit)
                                {
                                    IsInStopMode = true;
                                }
                                stopSequenceState = StopSequenceState.Idle;
                                break;
                        }
                        ctrl = (byte)(((byte)val & 0x03) | (IsInStopMode ? 0x04 : 0x00));
                        UpdateInterrupt();
                    }, name: "XTI_CTRL")
                .WithReservedBits(8, 24);

            Registers.MRH.Define(this)
                .WithValueField(0, 8,
                    valueProviderCallback: _ => (byte)(mr >> 8),
                    writeCallback: (_, val) =>
                    {
                        mr = (ushort)((mr & 0x00FF) | (((byte)val) << 8));
                        UpdateInterrupt();
                    }, name: "XTI_MRH")
                .WithReservedBits(8, 24);

            Registers.MRL.Define(this)
                .WithValueField(0, 8,
                    valueProviderCallback: _ => (byte)(mr & 0xFF),
                    writeCallback: (_, val) =>
                    {
                        mr = (ushort)((mr & 0xFF00) | (byte)val);
                        UpdateInterrupt();
                    }, name: "XTI_MRL")
                .WithReservedBits(8, 24);

            Registers.TRH.Define(this)
                .WithValueField(0, 8,
                    valueProviderCallback: _ => (byte)(tr >> 8),
                    writeCallback: (_, val) => tr = (ushort)((tr & 0x00FF) | (((byte)val) << 8)),
                    name: "XTI_TRH")
                .WithReservedBits(8, 24);

            Registers.TRL.Define(this)
                .WithValueField(0, 8,
                    valueProviderCallback: _ => (byte)(tr & 0xFF),
                    writeCallback: (_, val) => tr = (ushort)((tr & 0xFF00) | (byte)val),
                    name: "XTI_TRL")
                .WithReservedBits(8, 24);

            Registers.PRH.Define(this)
                .WithValueField(0, 8,
                    valueProviderCallback: _ => (byte)(pr >> 8),
                    writeCallback: (_, val) =>
                    {
                        pr &= (ushort)((((byte)val) << 8) | 0x00FF);
                        UpdateInterrupt();
                    }, name: "XTI_PRH")
                .WithReservedBits(8, 24);

            Registers.PRL.Define(this)
                .WithValueField(0, 8,
                    valueProviderCallback: _ => (byte)(pr & 0xFF),
                    writeCallback: (_, val) =>
                    {
                        pr &= (ushort)((byte)val | 0xFF00);
                        UpdateInterrupt();
                    }, name: "XTI_PRL")
                .WithReservedBits(8, 24);
        }

        private byte sr;
        private byte ctrl;
        private ushort mr;
        private ushort tr;
        private ushort pr;
        private ushort lastPinState;
        private StopSequenceState stopSequenceState;

        private enum StopSequenceState
        {
            Idle,
            GotFirstOne,
            GotZero,
        }

        private enum Registers : long
        {
            SR   = 0x1C,
            CTRL = 0x24,
            MRH  = 0x28,
            MRL  = 0x2C,
            TRH  = 0x30,
            TRL  = 0x34,
            PRH  = 0x38,
            PRL  = 0x3C,
        }
    }
}
