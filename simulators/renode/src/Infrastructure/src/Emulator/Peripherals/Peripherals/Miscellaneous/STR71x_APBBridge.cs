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

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_APBBridge : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_APBBridge(IMachine machine, uint busBaseAddress = 0xC0000000) : base(machine)
        {
            this.busBaseAddress = busBaseAddress;
            DefineRegisters();
            Reset();
        }

        public override void Reset()
        {
            base.Reset();
            ckdis = 0;
            swres = 0;
        }

        public bool IsPeripheralClockEnabled(int bitIndex)
        {
            return (ckdis & (1u << bitIndex)) == 0;
        }

        public long Size => 0x1000;

        private void ApplySoftwareResets(uint newSwres)
        {
            var rising = newSwres & ~swres;
            if(rising == 0)
            {
                return;
            }
            var sysbus = machine.GetSystemBus(this);
            for(var bit = 1; bit < 16; bit++)
            {
                if((rising & (1u << bit)) == 0)
                {
                    continue;
                }
                var targetAddr = busBaseAddress + ((ulong)bit * 0x1000ul);
                var registered = sysbus.WhatIsAt(targetAddr);
                if(registered != null && registered.Peripheral != this)
                {
                    this.Log(LogLevel.Debug, "SWRES resetting peripheral at 0x{0:X}", targetAddr);
                    registered.Peripheral.Reset();
                }
            }
        }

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
                    writeCallback: (_, val) =>
                    {
                        var v = (uint)val;
                        ApplySoftwareResets(v);
                        swres = v;
                    }, name: "APB_SWRES");
        }

        private readonly uint busBaseAddress;
        private uint ckdis;
        private uint swres;

        private enum Registers : long
        {
            CKDIS = 0x10,
            SWRES = 0x14,
        }
    }
}
