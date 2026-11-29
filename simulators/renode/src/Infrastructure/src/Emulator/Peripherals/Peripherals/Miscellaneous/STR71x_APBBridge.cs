//
// Copyright (c) 2026 Antmicro / MCU Simulation Ecosystem
//
// This file is licensed under the MIT License.
// Full license text is available in 'licenses/MIT.txt'.
//
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_APBBridge : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_APBBridge(IMachine machine) : base(machine)
        {
            DefineRegisters();
            Reset();
        }

        public override void Reset()
        {
            base.Reset();
            ckdis = 0;
            swres = 0;
        }

        public long Size => 0x1000;

        private void DefineRegisters()
        {
            Registers.CKDIS.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => ckdis,
                    writeCallback: (_, val) => ckdis = (uint)val,
                    name: "APB_CKDIS");

            Registers.SWRES.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => swres,
                    writeCallback: (_, val) => swres = (uint)val,
                    name: "APB_SWRES");
        }

        private uint ckdis;
        private uint swres;

        private enum Registers : long
        {
            CKDIS = 0x10,
            SWRES = 0x14,
        }
    }
}
