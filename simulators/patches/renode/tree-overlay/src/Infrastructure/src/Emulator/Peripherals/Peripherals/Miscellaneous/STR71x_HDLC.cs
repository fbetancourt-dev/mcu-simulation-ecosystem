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
        public STR71x_HDLC(IMachine machine, STR71x_APBBridge apb = null, int apbBit = -1) : base(machine)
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
            Array.Clear(regs, 0, regs.Length);
            IRQ.Unset();
        }

        public GPIO IRQ { get; }

        public long Size => 0x800;

        private void UpdateInterrupt()
        {
            IRQ.Set((regs[19] & 0x0001) != 0 && (regs[20] & 0x0001) != 0); // ISR (0x4C) & IMR (0x50)
        }

        private void DefineRegisters()
        {
            // RM0002 Table 61: HDLC registers 0x00 (PARH) .. 0x50 (IMR)
            for(var i = 0; i < 21; i++)
            {
                var idx = i;
                RegistersCollection.DefineRegister(idx * 4)
                    .WithValueField(0, 16,
                        valueProviderCallback: _ => regs[idx],
                        writeCallback: (_, val) =>
                        {
                            if(idx == 15) // RX buffer (0x3C) is read-only
                            {
                                return;
                            }
                            var v = (ushort)val;
                            if(idx == 19) // HDLC_ISR (0x4C): rc_w0
                            {
                                regs[19] &= v;
                                UpdateInterrupt();
                                return;
                            }
                            regs[idx] = v;
                            if(idx == 20) // HDLC_IMR (0x50)
                            {
                                UpdateInterrupt();
                            }
                            else if(idx == 14 && (regs[18] & 0x0001) != 0) // TX (0x38) with PCR.0 (0x48) loopback
                            {
                                regs[15] = v; // RX (0x3C)
                                regs[19] |= 0x0001; // ISR (0x4C)
                                UpdateInterrupt();
                            }
                        },
                        name: $"HDLC_REG_{idx}")
                    .WithReservedBits(16, 16);
            }
        }

        private readonly ushort[] regs = new ushort[21];
    }
}
