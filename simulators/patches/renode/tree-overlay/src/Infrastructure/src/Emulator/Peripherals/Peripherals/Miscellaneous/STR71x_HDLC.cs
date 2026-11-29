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

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_HDLC : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_HDLC(IMachine machine) : base(machine)
        {
            IRQ = new GPIO();
            DefineRegisters();
            Reset();
        }

        public override void Reset()
        {
            base.Reset();
            Array.Clear(regs, 0, regs.Length);
            IRQ.Unset();
        }

        public GPIO IRQ { get; }

        public long Size => 0x800;

        private void UpdateInterrupt()
        {
            IRQ.Set((regs[3] & 0x0001) != 0 && (regs[2] & 0x0001) != 0); // ISR & IER
        }

        private void DefineRegisters()
        {
            for(var i = 0; i < 16; i++)
            {
                var idx = i;
                RegistersCollection.DefineRegister(idx * 4)
                    .WithValueField(0, 16,
                        valueProviderCallback: _ => regs[idx],
                        writeCallback: (_, val) =>
                        {
                            if(idx == 6) // RXR (0x18) is read-only
                            {
                                return;
                            }
                            var v = (ushort)val;
                            if(idx == 3) // ISR (0x0C): rc_w0
                            {
                                regs[3] &= v;
                                UpdateInterrupt();
                                return;
                            }
                            regs[idx] = v;
                            if(idx == 2) // IER (0x08)
                            {
                                UpdateInterrupt();
                            }
                            else if(idx == 5 && (regs[0] & 0x0001) != 0) // TXR (0x14) with CCR.0 loopback
                            {
                                regs[6] = v; // RXR (0x18)
                                regs[3] |= 0x0001; // ISR
                                UpdateInterrupt();
                            }
                        },
                        name: $"HDLC_REG_{idx}")
                    .WithReservedBits(16, 16);
            }
        }

        private readonly ushort[] regs = new ushort[16];
    }
}
