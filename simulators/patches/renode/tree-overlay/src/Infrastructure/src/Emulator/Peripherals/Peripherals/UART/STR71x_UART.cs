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
using Antmicro.Renode.Peripherals.Miscellaneous;

namespace Antmicro.Renode.Peripherals.UART
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_UART : UARTBase, IDoubleWordPeripheral, IKnownSize, IProvidesRegisterCollection<DoubleWordRegisterCollection>
    {
        public STR71x_UART(IMachine machine, STR71x_APBBridge apb = null, int apbBit = -1) : base(machine)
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
            base.Reset();
            RegistersCollection.Reset();
            br = 0x0024;
            cr = 0x0003;
            ier = 0x0000;
            sr = (ushort)(BitTxEmpty | BitTxHalfEmpty);
            gtr = 0x0000;
            tor = 0x0000;
            loopbackQueue.Clear();
            UpdateInterrupt();
        }

        public GPIO IRQ { get; }

        public DoubleWordRegisterCollection RegistersCollection { get; }

        public long Size => 0x1000;

        public override Bits StopBits => Bits.One;

        public override Parity ParityBit => Parity.None;

        public override uint BaudRate => br > 0 ? (uint)(32000000u / (16u * br)) : 115200u;

        protected override void CharWritten()
        {
            if((cr & BitRun) == 0 || (cr & BitRxEnable) == 0)
            {
                ClearBuffer();
                return;
            }
            var maxDepth = (cr & BitFifoEnable) != 0 ? 16 : 1;
            if(Count > maxDepth)
            {
                sr |= BitOverrun;
            }
            sr |= BitRxBufNotEmpty;
            UpdateInterrupt();
        }

        protected override void QueueEmptied()
        {
            if(loopbackQueue.Count == 0)
            {
                sr &= unchecked((ushort)~BitRxBufNotEmpty);
            }
            UpdateInterrupt();
        }

        private void UpdateInterrupt()
        {
            var hasRx = Count > 0 || loopbackQueue.Count > 0;
            var irqPending = false;
            if(hasRx && (ier & 0x0001) != 0) // RxBufNotEmpty (IER bit 0)
            {
                irqPending = true;
            }
            if((sr & BitTxEmpty) != 0 && (ier & 0x0002) != 0) // TxEmpty (IER bit 1)
            {
                irqPending = true;
            }
            if((sr & BitTxHalfEmpty) != 0 && (ier & 0x0004) != 0) // TxHalfEmpty (IER bit 2 -> SR bit 2)
            {
                irqPending = true;
            }
            if((sr & BitOverrun) != 0 && (ier & 0x0020) != 0) // Overrun (IER bit 5)
            {
                irqPending = true;
            }
            if((cr & BitFifoEnable) != 0 && (Count >= 9 || loopbackQueue.Count >= 9) && (ier & 0x0100) != 0) // RxHalfFull (IER bit 8)
            {
                irqPending = true;
            }
            IRQ.Set(irqPending);
        }

        private void DefineRegisters()
        {
            Registers.BR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => br,
                    writeCallback: (_, val) => br = (ushort)val,
                    name: "UART_BR")
                .WithReservedBits(16, 16);

            Registers.TxBUFR.Define(this)
                .WithValueField(0, 16, FieldMode.Write,
                    writeCallback: (_, val) =>
                    {
                        if((cr & BitRun) != 0)
                        {
                            var ch = (byte)(val & 0xFF);
                            if((cr & BitLoopBack) != 0)
                            {
                                if((cr & BitRxEnable) != 0)
                                {
                                    var maxDepth = (cr & BitFifoEnable) != 0 ? 16 : 1;
                                    if(loopbackQueue.Count < maxDepth)
                                    {
                                        loopbackQueue.Enqueue(ch);
                                        sr |= BitRxBufNotEmpty;
                                    }
                                    else
                                    {
                                        sr |= BitOverrun;
                                    }
                                }
                            }
                            else
                            {
                                TransmitCharacter(ch);
                            }
                            UpdateInterrupt();
                        }
                    }, name: "UART_TxBUFR")
                .WithReservedBits(16, 16);

            Registers.RxBUFR.Define(this)
                .WithValueField(0, 16, FieldMode.Read,
                    valueProviderCallback: _ =>
                    {
                        ushort val = 0;
                        if(loopbackQueue.Count > 0)
                        {
                            val = loopbackQueue.Dequeue();
                        }
                        else if(TryGetCharacter(out var b))
                        {
                            val = b;
                        }
                        sr &= unchecked((ushort)~BitOverrun);
                        if(loopbackQueue.Count == 0 && Count == 0)
                        {
                            sr &= unchecked((ushort)~BitRxBufNotEmpty);
                        }
                        UpdateInterrupt();
                        return val;
                    }, name: "UART_RxBUFR")
                .WithReservedBits(16, 16);

            Registers.CR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => cr,
                    writeCallback: (_, val) =>
                    {
                        cr = (ushort)(val & 0x07FF);
                        UpdateInterrupt();
                    },
                    name: "UART_CR")
                .WithReservedBits(16, 16);

            Registers.IER.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => ier,
                    writeCallback: (_, val) =>
                    {
                        ier = (ushort)(val & 0x01FF);
                        UpdateInterrupt();
                    }, name: "UART_IER")
                .WithReservedBits(16, 16);

            Registers.SR.Define(this)
                .WithValueField(0, 16, FieldMode.Read,
                    valueProviderCallback: _ =>
                    {
                        var effective = (ushort)(sr | BitTxEmpty | BitTxHalfEmpty);
                        if(Count > 0 || loopbackQueue.Count > 0)
                        {
                            effective |= BitRxBufNotEmpty;
                        }
                        if((cr & BitFifoEnable) != 0 && (Count >= 9 || loopbackQueue.Count >= 9))
                        {
                            effective |= BitRxHalfFull;
                        }
                        return effective;
                    }, name: "UART_SR")
                .WithReservedBits(16, 16);

            Registers.GTR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => gtr,
                    writeCallback: (_, val) => gtr = (ushort)(val & 0xFF),
                    name: "UART_GTR")
                .WithReservedBits(16, 16);

            Registers.TOR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => tor,
                    writeCallback: (_, val) => tor = (ushort)(val & 0xFF),
                    name: "UART_TOR")
                .WithReservedBits(16, 16);

            Registers.TxRSTR.Define(this)
                .WithValueField(0, 16, FieldMode.Write,
                    writeCallback: (_, __) =>
                    {
                        sr |= (ushort)(BitTxEmpty | BitTxHalfEmpty);
                        UpdateInterrupt();
                    }, name: "UART_TxRSTR")
                .WithReservedBits(16, 16);

            Registers.RxRSTR.Define(this)
                .WithValueField(0, 16, FieldMode.Write,
                    writeCallback: (_, __) =>
                    {
                        loopbackQueue.Clear();
                        ClearBuffer();
                        sr &= unchecked((ushort)~(BitOverrun | BitRxBufNotEmpty));
                        UpdateInterrupt();
                    }, name: "UART_RxRSTR")
                .WithReservedBits(16, 16);
        }

        private readonly Queue<byte> loopbackQueue = new Queue<byte>();
        private ushort br;
        private ushort cr;
        private ushort ier;
        private ushort sr;
        private ushort gtr;
        private ushort tor;

        private const ushort BitRxBufNotEmpty = 0x0001;
        private const ushort BitTxEmpty       = 0x0002;
        private const ushort BitTxHalfEmpty   = 0x0004;
        private const ushort BitOverrun       = 0x0020;
        private const ushort BitRxHalfFull    = 0x0100;
        private const ushort BitTxFull        = 0x0200;
        private const ushort BitRun           = 0x0080;
        private const ushort BitRxEnable      = 0x0100;
        private const ushort BitLoopBack      = 0x0040;
        private const ushort BitFifoEnable    = 0x0400;

        private enum Registers : long
        {
            BR     = 0x00,
            TxBUFR = 0x04,
            RxBUFR = 0x08,
            CR     = 0x0C,
            IER    = 0x10,
            SR     = 0x14,
            GTR    = 0x18,
            TOR    = 0x1C,
            TxRSTR = 0x20,
            RxRSTR = 0x24,
        }
    }
}
