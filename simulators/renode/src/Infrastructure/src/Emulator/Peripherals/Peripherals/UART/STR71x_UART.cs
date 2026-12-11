//
// Copyright (c) 2026 Antmicro / MCU Simulation Ecosystem
//
// This file is licensed under the MIT License.
// Full license text is available in 'licenses/MIT.txt'.
//
using System;
using System.Collections.Generic;

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Miscellaneous;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.UART
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_UART : UARTBase, IDoubleWordPeripheral, IKnownSize, IProvidesRegisterCollection<DoubleWordRegisterCollection>
    {
        public STR71x_UART(IMachine machine, STR71x_APBBridge apb = null, int apbBit = -1, ulong frequency = 32000000, STR71x_PRCCU prccu = null) : base(machine)
        {
            this.apb = apb;
            this.apbBit = apbBit;
            this.prccu = prccu;
            this.defaultFrequency = frequency > 0 ? frequency : 32000000ul;
            this.pclk1Frequency = this.defaultFrequency;

            IRQ = new GPIO();
            RegistersCollection = new DoubleWordRegisterCollection(this);

            txTimer = new LimitTimer(
                machine.ClockSource,
                115200,
                this,
                "STR71x_UART_TX",
                limit: 10,
                direction: Direction.Ascending,
                workMode: WorkMode.Periodic,
                enabled: false,
                eventEnabled: true,
                autoUpdate: true);
            txTimer.LimitReached += OnTxTimerLimitReached;

            rxTimeoutTimer = new LimitTimer(
                machine.ClockSource,
                115200,
                this,
                "STR71x_UART_RXTO",
                limit: 1,
                direction: Direction.Ascending,
                workMode: WorkMode.OneShot,
                enabled: false,
                eventEnabled: true,
                autoUpdate: false);
            rxTimeoutTimer.LimitReached += OnRxTimeoutLimitReached;

            if(prccu != null)
            {
                prccu.PeripheralClockChanged += UpdateFrequency;
            }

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
        private readonly STR71x_PRCCU prccu;
        private readonly ulong defaultFrequency;
        private ulong pclk1Frequency;

        public override void Reset()
        {
            base.Reset();
            RegistersCollection.Reset();
            if(prccu != null && prccu.CurrentApb2ClockHz > 0)
            {
                pclk1Frequency = prccu.CurrentApb2ClockHz;
            }
            else
            {
                pclk1Frequency = defaultFrequency;
            }
            br = 0x0024;
            cr = 0x0000; // RM0002 §11.4.4 reset value
            ier = 0x0000;
            sr = 0x0000;
            gtr = 0x0000;
            tor = 0x0000;
            timeoutExpired = false;
            rxFifo.Clear();
            txFifo.Clear();
            txTimer.Reset();
            rxTimeoutTimer.Reset();
            UpdateTimerRates();
            UpdateInterrupt();
        }

        public GPIO IRQ { get; }

        public DoubleWordRegisterCollection RegistersCollection { get; }

        public long Size => 0x1000;

        public override Bits StopBits => Bits.One;

        public override Parity ParityBit => Parity.None;

        public override uint BaudRate => br > 0 ? (uint)Math.Max(1ul, pclk1Frequency / (16ul * br)) : 115200u;

        private bool IsFifoEnabled => (cr & BitFifoEnable) != 0;

        private int MaxFifoDepth => IsFifoEnabled ? 16 : 1;

        protected override void CharWritten()
        {
            if((cr & BitRun) == 0 || (cr & BitRxEnable) == 0)
            {
                ClearBuffer();
                return;
            }
            while(TryGetCharacter(out var ch))
            {
                EnqueueRx(ch);
            }
            UpdateInterrupt();
        }

        protected override void QueueEmptied()
        {
            UpdateInterrupt();
        }

        private void UpdateFrequency(ulong newFrequency)
        {
            if(newFrequency > 0)
            {
                pclk1Frequency = newFrequency;
                UpdateTimerRates();
            }
        }

        private void UpdateTimerRates()
        {
            var baud = Math.Max(1u, BaudRate);
            txTimer.Frequency = baud;
            rxTimeoutTimer.Frequency = baud;
        }

        private void EnqueueRx(byte ch)
        {
            if(rxFifo.Count < MaxFifoDepth)
            {
                rxFifo.Enqueue(ch);
            }
            else
            {
                sr |= BitOverrun;
            }
            RestartRxTimeoutTimer();
        }

        private void RestartRxTimeoutTimer()
        {
            rxTimeoutTimer.Enabled = false;
            rxTimeoutTimer.Value = 0;
            timeoutExpired = false;
            // RM0002 §11.3.3: the counter also runs with an empty RX FIFO; reaching
            // zero then raises TimeoutIdle instead of TimeoutNotEmpty.
            if((cr & BitRun) != 0 && (cr & BitRxEnable) != 0 && tor > 0)
            {
                rxTimeoutTimer.Limit = tor;
                rxTimeoutTimer.Enabled = true;
            }
        }

        private void OnTxTimerLimitReached()
        {
            if((cr & BitRun) == 0 || txFifo.Count == 0)
            {
                txTimer.Enabled = false;
                return;
            }
            var ch = txFifo.Dequeue();
            if((cr & BitLoopBack) != 0)
            {
                if((cr & BitRxEnable) != 0)
                {
                    EnqueueRx(ch);
                }
            }
            else
            {
                TransmitCharacter(ch);
            }
            if(txFifo.Count == 0)
            {
                txTimer.Enabled = false;
            }
            UpdateInterrupt();
        }

        private void OnRxTimeoutLimitReached()
        {
            if((cr & BitRun) != 0 && (cr & BitRxEnable) != 0 && tor > 0)
            {
                timeoutExpired = true;
                UpdateInterrupt();
            }
        }

        private ushort ComputeEffectiveSr()
        {
            var effective = (ushort)(sr & (BitParityError | BitFrameError | BitOverrun));
            if(rxFifo.Count > 0)
            {
                effective |= BitRxBufNotEmpty;
            }
            if(txFifo.Count == 0)
            {
                effective |= BitTxEmpty;
            }
            if(txFifo.Count <= 8)
            {
                effective |= BitTxHalfEmpty;
            }
            if(IsFifoEnabled && rxFifo.Count >= 9)
            {
                effective |= BitRxHalfFull;
            }
            if(txFifo.Count >= MaxFifoDepth)
            {
                effective |= BitTxFull;
            }
            if(timeoutExpired)
            {
                effective |= rxFifo.Count > 0 ? BitTimeOutNotEmpty : BitTimeOutIdle;
            }
            return effective;
        }

        private void UpdateInterrupt()
        {
            var effective = ComputeEffectiveSr();
            IRQ.Set((effective & ier & 0x03FF) != 0);
        }

        private void DefineRegisters()
        {
            Registers.BR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => br,
                    writeCallback: (_, val) =>
                    {
                        br = (ushort)val;
                        UpdateTimerRates();
                    },
                    name: "UART_BR")
                .WithReservedBits(16, 16);

            Registers.TxBUFR.Define(this)
                .WithValueField(0, 16, FieldMode.Write,
                    writeCallback: (_, val) =>
                    {
                        if((cr & BitRun) != 0 && txFifo.Count < MaxFifoDepth)
                        {
                            txFifo.Enqueue((byte)(val & 0xFF));
                            if(!txTimer.Enabled)
                            {
                                txTimer.Value = 0;
                                txTimer.Enabled = true;
                            }
                            UpdateInterrupt();
                        }
                    }, name: "UART_TxBUFR")
                .WithReservedBits(16, 16);

            Registers.RxBUFR.Define(this)
                .WithValueField(0, 16, FieldMode.Read,
                    valueProviderCallback: _ =>
                    {
                        ushort val = rxFifo.Count > 0 ? rxFifo.Dequeue() : (ushort)0;
                        sr &= unchecked((ushort)~(BitParityError | BitFrameError | BitOverrun));
                        RestartRxTimeoutTimer();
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
                        if((cr & BitRun) == 0)
                        {
                            txTimer.Enabled = false;
                            rxTimeoutTimer.Enabled = false;
                        }
                        else
                        {
                            if(txFifo.Count > 0 && !txTimer.Enabled)
                            {
                                txTimer.Value = 0;
                                txTimer.Enabled = true;
                            }
                            RestartRxTimeoutTimer();
                        }
                        UpdateInterrupt();
                    },
                    name: "UART_CR")
                .WithReservedBits(16, 16);

            Registers.IER.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => ier,
                    writeCallback: (_, val) =>
                    {
                        ier = (ushort)(val & 0x03FF);
                        UpdateInterrupt();
                    }, name: "UART_IER")
                .WithReservedBits(16, 16);

            Registers.SR.Define(this)
                .WithValueField(0, 16, FieldMode.Read,
                    valueProviderCallback: _ => ComputeEffectiveSr(),
                    name: "UART_SR")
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
                    writeCallback: (_, val) =>
                    {
                        tor = (ushort)(val & 0xFF);
                        RestartRxTimeoutTimer();
                    },
                    name: "UART_TOR")
                .WithReservedBits(16, 16);

            Registers.TxRSTR.Define(this)
                .WithValueField(0, 16, FieldMode.Write,
                    writeCallback: (_, __) =>
                    {
                        txFifo.Clear();
                        txTimer.Enabled = false;
                        txTimer.Value = 0;
                        UpdateInterrupt();
                    }, name: "UART_TxRSTR")
                .WithReservedBits(16, 16);

            Registers.RxRSTR.Define(this)
                .WithValueField(0, 16, FieldMode.Write,
                    writeCallback: (_, __) =>
                    {
                        rxFifo.Clear();
                        ClearBuffer();
                        sr &= unchecked((ushort)~(BitParityError | BitFrameError | BitOverrun));
                        timeoutExpired = false;
                        rxTimeoutTimer.Enabled = false;
                        rxTimeoutTimer.Value = 0;
                        UpdateInterrupt();
                    }, name: "UART_RxRSTR")
                .WithReservedBits(16, 16);
        }

        private readonly Queue<byte> rxFifo = new Queue<byte>();
        private readonly Queue<byte> txFifo = new Queue<byte>();
        private readonly LimitTimer txTimer;
        private readonly LimitTimer rxTimeoutTimer;
        private ushort br;
        private ushort cr;
        private ushort ier;
        private ushort sr;
        private ushort gtr;
        private ushort tor;
        private bool timeoutExpired;

        private const ushort BitRxBufNotEmpty   = 1 << 0;
        private const ushort BitTxEmpty         = 1 << 1;
        private const ushort BitTxHalfEmpty     = 1 << 2;
        private const ushort BitParityError     = 1 << 3;
        private const ushort BitFrameError      = 1 << 4;
        private const ushort BitOverrun         = 1 << 5;
        private const ushort BitTimeOutNotEmpty = 1 << 6;
        private const ushort BitTimeOutIdle     = 1 << 7;
        private const ushort BitRxHalfFull      = 1 << 8;
        private const ushort BitTxFull          = 1 << 9;
        private const ushort BitLoopBack        = 1 << 6;
        private const ushort BitRun             = 1 << 7;
        private const ushort BitRxEnable        = 1 << 8;
        private const ushort BitFifoEnable      = 1 << 10;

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
