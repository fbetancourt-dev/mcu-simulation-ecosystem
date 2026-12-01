//
// Copyright (c) 2026 Antmicro / MCU Simulation Ecosystem
//
// This file is licensed under the MIT License.
// Full license text is available in 'licenses/MIT.txt'.
//
using System;

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Miscellaneous;

namespace Antmicro.Renode.Peripherals.Analog
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_ADC : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_ADC(IMachine machine, STR71x_APBBridge apb = null, int apbBit = -1) : base(machine)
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

        public override void Reset()
        {
            base.Reset();
            csr = 0;
            cpr = 5;
            Array.Clear(data, 0, data.Length);
            IRQ.Unset();
        }

        public GPIO IRQ { get; }

        public long Size => 0x1000;

        private void UpdateInterrupt()
        {
            var eoc = (csr & 0x0040) != 0;
            var ie = (csr & 0x0080) != 0;
            IRQ.Set(eoc && ie);
        }

        private void DefineRegisters()
        {
            Registers.CSR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => csr,
                    writeCallback: (_, val) =>
                    {
                        var v = (ushort)val;
                        // EOC (0x0040) is rc_w0 (software writes 0 to clear)
                        var nextEoc = (ushort)(csr & v & 0x0040);
                        csr = (ushort)((v & ~0x0060) | nextEoc);
                        if((v & 0x0020) != 0) // STR (self-clearing on completion)
                        {
                            data[0] = 0x07F8;
                            data[1] = 0x0C00;
                            data[2] = 0x03FF;
                            data[3] = 0x0FFF;
                            csr |= 0x0040; // DA0/EOC
                        }
                        UpdateInterrupt();
                    }, name: "ADC_CSR")
                .WithReservedBits(16, 16);

            Registers.CPR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => cpr,
                    writeCallback: (_, val) => cpr = (ushort)(val & 0x0FFF),
                    name: "ADC_CPR")
                .WithReservedBits(16, 16);

            for(var i = 0; i < 4; i++)
            {
                var ch = i;
                RegistersCollection.DefineRegister(ch * 8)
                    .WithValueField(0, 16, FieldMode.Read,
                        valueProviderCallback: _ => data[ch],
                        name: $"ADC_DATA{ch}")
                    .WithReservedBits(16, 16);
            }
        }

        private readonly ushort[] data = new ushort[4];
        private ushort csr;
        private ushort cpr;

        private enum Registers : long
        {
            CSR = 0x20,
            CPR = 0x30,
        }
    }
}
