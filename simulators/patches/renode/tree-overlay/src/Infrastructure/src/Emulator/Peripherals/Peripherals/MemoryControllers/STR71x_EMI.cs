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

namespace Antmicro.Renode.Peripherals.MemoryControllers
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_EMI : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_EMI(IMachine machine) : base(machine)
        {
            DefineRegisters();
            Reset();
        }

        public override void Reset()
        {
            base.Reset();
            bcon[0] = 0x803D;
            bcon[1] = 0x003D;
            bcon[2] = 0x003E;
            bcon[3] = 0x003C;
        }

        public long Size => 0x1000;

        public bool IsBankEnabled(int bank) => bank >= 0 && bank < 4 && (bcon[bank] & 0x8000) != 0;

        public int GetWaitStates(int bank) => (bank >= 0 && bank < 4) ? ((bcon[bank] >> 2) & 0x0F) : 0;

        public int GetBusWidthBits(int bank) => (bank >= 0 && bank < 4) ? ((bcon[bank] & 0x03) == 1 ? 16 : 8) : 16;

        private void DefineRegisters()
        {
            for(var i = 0; i < 4; i++)
            {
                var idx = i;
                RegistersCollection.DefineRegister(idx * 4)
                    .WithValueField(0, 16,
                        valueProviderCallback: _ => bcon[idx],
                        writeCallback: (_, val) => bcon[idx] = (ushort)(val & 0x803F),
                        name: $"EMI_BCON{idx}")
                    .WithReservedBits(16, 16);
            }
        }

        private readonly ushort[] bcon = new ushort[4];
    }
}
