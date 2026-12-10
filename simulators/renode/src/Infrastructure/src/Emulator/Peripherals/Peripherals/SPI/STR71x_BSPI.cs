//
// Copyright (c) 2026 Antmicro / MCU Simulation Ecosystem
//
// This file is licensed under the MIT License.
// Full license text is available in 'licenses/MIT.txt'.
//
using System.Collections.Generic;

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Miscellaneous;

namespace Antmicro.Renode.Peripherals.SPI
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_BSPI : SimpleContainer<ISPIPeripheral>, IDoubleWordPeripheral, IKnownSize, IProvidesRegisterCollection<DoubleWordRegisterCollection>
    {
        public STR71x_BSPI(IMachine machine, STR71x_APBBridge apb = null, int apbBit = -1) : base(machine)
        {
            this.apb = apb;
            this.apbBit = apbBit;
            IRQ = new GPIO();
            RegistersCollection = new DoubleWordRegisterCollection(this);
            DefineRegisters();
            Reset();
        }

        public uint ReadDoubleWord(long offset)
        {
            return RegistersCollection.Read(offset);
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if(apb != null && apbBit >= 0 && !apb.IsPeripheralClockEnabled(apbBit))
            {
                return;
            }
            RegistersCollection.Write(offset, value);
        }

        private readonly STR71x_APBBridge apb;
        private readonly int apbBit;

        public override void Reset()
        {
            if(TryGetByAddress(0, out var slave))
            {
                slave.FinishTransmission();
            }
            RegistersCollection.Reset();
            csr1 = 0;
            csr2 = 0x0040; // TFE = 1
            clk = 0x0006;
            rxFifo.Clear();
            csr2Latched = false;
            UpdateInterrupt();
        }

        public GPIO IRQ { get; }

        public DoubleWordRegisterCollection RegistersCollection { get; }

        public long Size => 0x1000;

        private void UpdateInterrupt()
        {
            var rfe = (csr1 & 0x000C) != 0; // RIE[3:2]
            var rxNotEmpty = (csr2 & 0x0010) != 0;
            IRQ.Set(rfe && rxNotEmpty);
        }

        private void EnqueueRx(ushort word)
        {
            var maxDepth = (csr2 & 0x0001) != 0 ? 1 : 10; // DFIFO (bit 0) = 1 -> 1-word depth
            if(rxFifo.Count < maxDepth)
            {
                rxFifo.Enqueue(word);
                csr2 |= 0x0010;
                if(rxFifo.Count == maxDepth)
                {
                    csr2 |= 0x000C; // RFF
                }
            }
            else
            {
                csr2 |= 0x0020; // ROFL
            }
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
                        // Require both BSPE (bit 0) and MSTR (bit 1) to initiate master transfers
                        if((csr1 & 0x0003) == 0x0003)
                        {
                            var v = (ushort)val;
                            if(TryGetByAddress(0, out var slave))
                            {
                                var rxByte = slave.Transmit((byte)(v & 0xFF));
                                EnqueueRx(rxByte);
                            }
                            else if(v == 0x9F)
                            {
                                rxFifo.Clear();
                                csr2 &= unchecked((ushort)~0x002C);
                                EnqueueRx(0xEF);
                                if((csr2 & 0x0001) == 0)
                                {
                                    EnqueueRx(0x40);
                                    EnqueueRx(0x18);
                                }
                            }
                            else
                            {
                                EnqueueRx(v);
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
                        if((csr1 & 0x0001) == 0 || (csr1 & 0x0002) == 0)
                        {
                            if(TryGetByAddress(0, out var slave))
                            {
                                slave.FinishTransmission();
                            }
                        }
                        if((csr1 & 0x0001) == 0)
                        {
                            rxFifo.Clear();
                            csr2Latched = false;
                            csr2 = (ushort)((csr2 & ~0x003C) | 0x0040);
                        }
                        UpdateInterrupt();
                    }, name: "BSPI_CSR1")
                .WithReservedBits(16, 16);

            Registers.CSR2.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ =>
                    {
                        if((csr2 & 0x0020) != 0)
                        {
                            csr2Latched = true;
                        }
                        return csr2;
                    },
                    writeCallback: (_, val) =>
                    {
                        // DFIFO (bit 0) is writable to configure 1-word (1) vs 10-word (0) RX FIFO depth
                        csr2 = (ushort)((csr2 & ~0x0001) | ((ushort)val & 0x0001));
                    }, name: "BSPI_CSR2")
                .WithReservedBits(16, 16);

            Registers.CLK.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => clk,
                    writeCallback: (_, val) => clk = (ushort)(val & 0x00FF),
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
