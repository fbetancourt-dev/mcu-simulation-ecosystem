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
            csr2 = BitTfe; // TFE = 1, data FIFOs empty
            clk = 0x0006;
            rxFifo.Clear();
            txFifo.Clear();
            csr2Latched = false;
            UpdateInterrupt();
        }

        public GPIO IRQ { get; }

        public DoubleWordRegisterCollection RegistersCollection { get; }

        public long Size => 0x1000;

        private void UpdateInterrupt()
        {
            var rie = csr1 & 0x000C; // RIE[3:2]
            var irq = false;
            if(rie == 0x0004 && (csr2 & BitRfne) != 0)
            {
                irq = true; // 01: RX FIFO not empty
            }
            else if(rie == 0x000C && (csr2 & BitRff) != 0)
            {
                irq = true; // 11: RX FIFO full
            }
            if((csr1 & 0x0010) != 0 && (csr2 & BitRofl) != 0)
            {
                irq = true; // REIE: receive overflow
            }
            if((csr1 & 0x0080) != 0 && (csr2 & BitBerr) != 0)
            {
                irq = true; // BEIE: bus error
            }
            IRQ.Set(irq);
        }

        private int RxDepth
        {
            get
            {
                var rfe = (csr1 >> 12) & 0x0F;
                return rfe <= 9 ? rfe + 1 : 1;
            }
        }

        private int TxDepth
        {
            get
            {
                var tfe = (csr2 >> 10) & 0x0F;
                return tfe <= 9 ? tfe + 1 : 1;
            }
        }

        private void RefreshFlags()
        {
            csr2 = (ushort)(csr2 & ~(BitRfne | BitRff | BitTfe | BitTff | BitTfne));
            if(rxFifo.Count > 0)
            {
                csr2 |= BitRfne;
            }
            if(rxFifo.Count >= RxDepth)
            {
                csr2 |= BitRff;
            }
            if(txFifo.Count == 0)
            {
                csr2 |= BitTfe;
            }
            if(txFifo.Count > 0)
            {
                csr2 |= BitTfne;
            }
            if(txFifo.Count >= TxDepth)
            {
                csr2 |= BitTff;
            }
        }

        private void EnqueueRx(ushort word, bool bypassDepth = false)
        {
            var maxDepth = bypassDepth ? 10 : RxDepth;
            if(rxFifo.Count < maxDepth)
            {
                rxFifo.Enqueue(word);
            }
            else
            {
                csr2 |= BitRofl; // RM0002 §10.10.2: full FIFO, incoming word lost
            }
            RefreshFlags();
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
                            if(csr2Latched)
                            {
                                csr2 &= unchecked((ushort)~BitRofl);
                                csr2Latched = false;
                            }
                            RefreshFlags();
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
                            if(txFifo.Count >= TxDepth)
                            {
                                csr2 |= BitTff;
                                UpdateInterrupt();
                                return;
                            }
                            txFifo.Enqueue(v);
                            RefreshFlags();
                            if(TryGetByAddress(0, out var slave))
                            {
                                var rxByte = slave.Transmit((byte)(v & 0xFF));
                                EnqueueRx(rxByte);
                            }
                            else if(v == 0x9F)
                            {
                                // JEDEC ID shortcut: preload the three response bytes.
                                rxFifo.Clear();
                                csr2 &= unchecked((ushort)~(BitRfne | BitRff | BitRofl));
                                EnqueueRx(0xEF, bypassDepth: true);
                                EnqueueRx(0x40, bypassDepth: true);
                                EnqueueRx(0x18, bypassDepth: true);
                            }
                            else
                            {
                                EnqueueRx(v);
                            }
                            if(txFifo.Count > 0)
                            {
                                txFifo.Dequeue(); // instant shift-register model
                            }
                            RefreshFlags();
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
                            txFifo.Clear();
                            csr2Latched = false;
                            csr2 = (ushort)((csr2 & ~(BitRfne | BitRff | BitRofl | BitTfne | BitTff | BitTufl)) | BitTfe);
                        }
                        RefreshFlags();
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
                        // TIE[15:14] and TFE[13:10] are R/W; status bits are read-only.
                        csr2 = (ushort)((csr2 & ~0xFC01) | ((ushort)val & 0xFC01));
                        if((csr2 & 0x0001) != 0)
                        {
                            // DFIFO: reset FIFO pointers, force RFE=0, data lost, self-clears.
                            rxFifo.Clear();
                            txFifo.Clear();
                            csr1 &= 0x0FFF;
                            csr2 = (ushort)(csr2 & ~(BitRfne | BitRff | BitRofl | BitTfne | BitTff | BitTufl | 0x0001));
                            csr2 |= BitTfe;
                        }
                        RefreshFlags();
                        UpdateInterrupt();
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
        private readonly Queue<ushort> txFifo = new Queue<ushort>();
        private ushort csr1;
        private ushort csr2;
        private ushort clk;
        private bool csr2Latched;

        private const ushort BitBerr = 1 << 2;
        private const ushort BitRfne = 1 << 3;
        private const ushort BitRff  = 1 << 4;
        private const ushort BitRofl = 1 << 5;
        private const ushort BitTfe  = 1 << 6;
        private const ushort BitTufl = 1 << 7;
        private const ushort BitTff  = 1 << 8;
        private const ushort BitTfne = 1 << 9;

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
