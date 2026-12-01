//
// Copyright (c) 2010-2026 Antmicro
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
    public class STR71x_CKOUT : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_CKOUT(IMachine machine) : base(machine)
        {
            DefineRegisters();
        }

        public override void Reset()
        {
            base.Reset();
            ckoutCtrl = 0x00000000;
        }

        public long Size => 0x1000;

        private void DefineRegisters()
        {
            Registers.CKOUT_CTRL.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => ckoutCtrl,
                    writeCallback: (_, val) => ckoutCtrl = (uint)val,
                    name: "CKOUT_CTRL");
        }

        private uint ckoutCtrl;

        private enum Registers : long
        {
            CKOUT_CTRL = 0x00,
        }
    }
}
