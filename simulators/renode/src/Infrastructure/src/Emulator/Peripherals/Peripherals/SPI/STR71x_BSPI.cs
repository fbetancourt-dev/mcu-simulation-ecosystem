//
// Copyright (c) 2026 Antmicro / MCU Simulation Ecosystem
//
// This file is licensed under the MIT License.
// Full license text is available in 'licenses/MIT.txt'.
//
using System.Collections.Generic;

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.SPI
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_BSPI : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_BSPI(IMachine machine) : base(machine)
        {
            IRQ = new GPIO();
            DefineRegisters();
            Reset();
        }

        public override void Reset()
        {
            base.Reset();
            csr1 = 0;
            csr2 = 0;
            clk = 0;
            rxFifo.Clear();
            csr2Latched = false;
            UpdateInterrupt();
        }

        public GPIO IRQ { get; }

        public long Size => 0x1000;

        private void UpdateInterrupt()
        {
            var rfe = (csr1 & 0x000C) != 0; // RIE[3:2]
            var rxNotEmpty = (csr2 & 0x0010) != 0;
            IRQ.Set(rfe && rxNotEmpty);
        }

        private void DefineRegisters()
        {
            Registers.RXR.Define(this)
                .WithValueField(0, 16, FieldMode.Read,
                    valueProviderCallback: _ =>
                    {
                        if(rxFifo.Count > 0)
                        {
                            var val = rxFifo.Dequeue();
                            csr2 &= unchecked((ushort)~0x000C);
                            if(csr2Latched)
                            {
                                csr2 &= unchecked((ushort)~0x0020);
                                csr2Latched = false;
                            }
                            if(rxFifo.Count == 0)
                            {
                                csr2 &= unchecked((ushort)~0x0010);
                            }
                            UpdateInterrupt();
                            return val;
                        }
                        return 0;
                    }, name: "BSPI_RXR")
                .WithReservedBits(16, 16);

            Registers.TXR.Define(this)
                .WithValueField(0, 16, FieldMode.Write,
                    writeCallback: (_, val) =>
                    {
                        if((csr1 & 0x0001) != 0)
                        {
                            var v = (ushort)val;
                            if(v == 0x9F)
                            {
                                rxFifo.Clear();
                                rxFifo.Enqueue(0xEF);
                                rxFifo.Enqueue(0x40);
                                rxFifo.Enqueue(0x18);
                                csr2 |= 0x0010;
                            }
                            else if(rxFifo.Count < 10)
                            {
                                rxFifo.Enqueue(v);
                                csr2 |= 0x0010;
                                if(rxFifo.Count == 10)
                                {
                                    csr2 |= 0x000C; // RFF
                                }
                            }
                            else
                            {
                                csr2 |= 0x0020; // ROFL
                            }
                            UpdateInterrupt();
                        }
                    }, name: "BSPI_TXR")
                .WithReservedBits(16, 16);

            Registers.CSR1.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => csr1,
                    writeCallback: (_, val) =>
                    {
                        csr1 = (ushort)val;
                        if((csr1 & 0x0001) == 0)
                        {
                            rxFifo.Clear();
                            csr2 &= unchecked((ushort)~0x003C);
                        }
                        UpdateInterrupt();
                    }, name: "BSPI_CSR1")
                .WithReservedBits(16, 16);

            Registers.CSR2.Define(this)
                .WithValueField(0, 16, FieldMode.Read,
                    valueProviderCallback: _ =>
                    {
                        csr2Latched = true;
                        return csr2;
                    }, name: "BSPI_CSR2")
                .WithReservedBits(16, 16);

            Registers.CLK.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => clk,
                    writeCallback: (_, val) => clk = (ushort)val,
                    name: "BSPI_CLK")
                .WithReservedBits(16, 16);
        }

        private readonly Queue<ushort> rxFifo = new Queue<ushort>();
        private ushort csr1;
        private ushort csr2;
        private ushort clk;
        private bool csr2Latched;

        private enum Registers : long
        {
            RXR  = 0x00,
            TXR  = 0x04,
            CSR1 = 0x08,
            CSR2 = 0x0C,
            CLK  = 0x10,
        }
    }
}
