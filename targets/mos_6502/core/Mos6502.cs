using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Exceptions;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Utilities;
using ELFSharp.ELF;

namespace Antmicro.Renode.Peripherals.CPU
{
    /// <summary>
    /// MOS Technology 6502 (8-bit NMOS) CPU model for Renode.
    /// Implements all 256 opcodes (151 documented + 105 undocumented NMOS),
    /// cycle-accurate bus reads/writes (including RMW dummy writes and provisional
    /// page-cross reads), NMOS BCD decimal mode, hardware interrupt polling delay
    /// (CLI/SEI/PLP/RTI/branch), and warm/cold RESET sequences.
    /// </summary>
    public class Mos6502 : BaseCPU, IGPIOReceiver
    {
        public Mos6502(
            IMachine machine,
            uint id = 0,
            string cpuType = "mos6502",
            bool decimalModeEnabled = true,
            bool enableIllegalOpcodes = true)
            : base(id, cpuType, machine, Endianess.LittleEndian)
        {
            this.decimalModeEnabled = decimalModeEnabled;
            this.EnableIllegalOpcodes = enableIllegalOpcodes;
            PerformanceInMips = 1;
            ColdResetState();
        }

        public override string Architecture => "6502";

        public override ulong ExecutedInstructions => executedInstructions;

        public ulong CycleCount => cycleCount;

        public bool Jammed { get; private set; }

        public bool EnableIllegalOpcodes { get; set; }

        public override RegisterValue PC
        {
            get => pc;
            set
            {
                ulong address = value.RawValue;
                if(address > ushort.MaxValue)
                {
                    throw new RecoverableException($"MOS 6502 PC out of 16-bit range: 0x{address:X}");
                }
                pc = (ushort)address;
                pcInitialized = true;
            }
        }

        public byte A { get; set; }
        public byte X { get; set; }
        public byte Y { get; set; }
        public byte SP { get; set; }

        public byte P
        {
            get => (byte)(pFlags | FlagU);
            set => pFlags = (byte)(value & 0xCF);
        }

        public override void Reset()
        {
            base.Reset();
            ColdResetState();
            lock(gpioSync)
            {
                irqLine = false;
                nmiPending = false;
                nmiPrev = false;
                resetPrev = false;
                pendingReset = false;
                rdyStalled = false;
                soPending = false;
                soPrev = false;
                latchedIrq = false;
                latchedNmi = false;
            }
            executedInstructions = 0;
            cycleCount = 0;
        }

        public void OnGPIO(int number, bool value)
        {
            lock(gpioSync)
            {
                switch(number)
                {
                    case IrqPin:
                        irqLine = value;
                        break;
                    case NmiPin:
                        if(value && !nmiPrev)
                        {
                            nmiPending = true;
                        }
                        nmiPrev = value;
                        break;
                    case ResetPin:
                        if(value && !resetPrev)
                        {
                            pendingReset = true;
                        }
                        resetPrev = value;
                        break;
                    case RdyPin:
                        rdyStalled = value;
                        break;
                    case SoPin:
                        if(value && !soPrev)
                        {
                            soPending = true;
                        }
                        soPrev = value;
                        break;
                    default:
                        this.Log(LogLevel.Warning, "Mos6502: Unsupported GPIO pin {0}", number);
                        break;
                }
            }
        }

        public override ExecutionResult ExecuteInstructions(ulong numberOfInstructionsToExecute, out ulong numberOfExecutedInstructions)
        {
            ulong executed = Math.Min(cycleBudgetDebt, numberOfInstructionsToExecute);
            cycleBudgetDebt -= executed;
            try
            {
                while(executed < numberOfInstructionsToExecute && !isPausedRequested && !isAborted)
                {
                    ulong cycBefore = cycleCount;
                    bool doReset;
                    bool stalled;
                    bool applySo;
                    lock(gpioSync)
                    {
                        doReset = pendingReset;
                        pendingReset = false;
                        stalled = rdyStalled;
                        applySo = soPending;
                        soPending = false;
                    }

                    if(applySo && !IsStopped)
                    {
                        SetFlag(FlagV, true);
                    }

                    if(doReset)
                    {
                        HardwareResetSequence();
                        executed++;
                        continue;
                    }

                    if(stalled)
                    {
                        numberOfExecutedInstructions = executed > 0 ? executed : numberOfInstructionsToExecute;
                        return ExecutionResult.Ok;
                    }

                    if(!pcInitialized)
                    {
                        pc = ReadResetVectorOnly();
                        pcInitialized = true;
                        this.Log(LogLevel.Info, "Mos6502: Initialized PC from RESET vector ($FFFC) -> 0x{0:X4}", pc);
                    }

                    if(Jammed)
                    {
                        _ = ReadByte(0xFFFF);
                        executed++;
                        continue;
                    }

                    if(IsStopped)
                    {
                        numberOfExecutedInstructions = executed > 0 ? executed : numberOfInstructionsToExecute;
                        return ExecutionResult.Ok;
                    }

                    if(IsWaitingForInterrupt)
                    {
                        if(latchedNmi)
                        {
                            latchedNmi = false;
                            latchedIrq = false;
                            ServiceHardwareInterrupt(0xFFFA);
                        }
                        else if(latchedIrq)
                        {
                            latchedIrq = false;
                            ServiceHardwareInterrupt(0xFFFE);
                        }
                        else
                        {
                            PollInterrupts(GetFlag(FlagI));
                            if(latchedNmi)
                            {
                                latchedNmi = false;
                                latchedIrq = false;
                                ServiceHardwareInterrupt(0xFFFA);
                            }
                            else if(latchedIrq)
                            {
                                latchedIrq = false;
                                ServiceHardwareInterrupt(0xFFFE);
                            }
                            else if(IsIrqLineAsserted())
                            {
                                // W65C02S WAI with I=1 wakes on IRQ and continues at next instruction
                                OnWakeWithoutInterrupt();
                                StepInstruction();
                                executedInstructions++;
                            }
                            else
                            {
                                numberOfExecutedInstructions = executed > 0 ? executed : numberOfInstructionsToExecute;
                                return ExecutionResult.Ok;
                            }
                        }
                        executed += Math.Max(1UL, cycleCount - cycBefore);
                        continue;
                    }

                    if(latchedNmi)
                    {
                        latchedNmi = false;
                        latchedIrq = false;
                        ServiceHardwareInterrupt(0xFFFA);
                    }
                    else if(latchedIrq)
                    {
                        latchedIrq = false;
                        ServiceHardwareInterrupt(0xFFFE);
                    }
                    else
                    {
                        StepInstruction();
                        executedInstructions++;
                    }

                    executed += Math.Max(1UL, cycleCount - cycBefore);
                }
            }
            catch(Exception ex)
            {
                this.Log(LogLevel.Error, "Mos6502 execution error at PC=0x{0:X4}: {1}", pc, ex.Message);
                numberOfExecutedInstructions = Math.Min(executed, numberOfInstructionsToExecute);
                return ExecutionResult.Aborted;
            }

            if(executed > numberOfInstructionsToExecute)
            {
                cycleBudgetDebt += executed - numberOfInstructionsToExecute;
                numberOfExecutedInstructions = numberOfInstructionsToExecute;
            }
            else
            {
                numberOfExecutedInstructions = executed;
            }
            return isPausedRequested ? ExecutionResult.Interrupted : ExecutionResult.Ok;
        }

        private void ColdResetState()
        {
            A = 0;
            X = 0;
            Y = 0;
            SP = 0xFD;
            pFlags = FlagI;
            pc = 0x0000;
            pcInitialized = false;
            Jammed = false;
            pendingReset = false;
        }

        private ushort ReadResetVectorOnly()
        {
            byte lo = machine.SystemBus.ReadByte(0xFFFC, this);
            byte hi = machine.SystemBus.ReadByte(0xFFFD, this);
            return (ushort)(lo | (hi << 8));
        }

        protected virtual bool IsStopped => false;

        protected virtual bool IsWaitingForInterrupt => false;

        protected virtual void OnWakeWithoutInterrupt() { }

        protected virtual void OnInterruptServiced() { }

        protected virtual void OnResetServiced() { }

        protected void HardwareResetSequence()
        {
            // Hardware RESET: preserves A, X, Y, D (NMOS); 2 dummy PC reads + 3 stack reads + vector fetch
            Jammed = false;
            OnResetServiced();
            nmiPending = false;
            latchedNmi = false;
            latchedIrq = false;
            _ = ReadByte(pc);
            _ = ReadByte(pc);
            for(int i = 0; i < 3; i++)
            {
                _ = ReadByte((ushort)(0x0100 | SP));
                SP = unchecked((byte)(SP - 1));
            }
            SetFlag(FlagI, true);
            byte lo = ReadByte(0xFFFC);
            byte hi = ReadByte(0xFFFD);
            pc = (ushort)(lo | (hi << 8));
            pcInitialized = true;
        }

        protected void IncrementCycle() => cycleCount++;

        protected virtual byte ReadByte(ushort address)
        {
            cycleCount++;
            return machine.SystemBus.ReadByte(address, this);
        }

        protected virtual void WriteByte(ushort address, byte value)
        {
            cycleCount++;
            machine.SystemBus.WriteByte(address, value, this);
        }

        protected ushort ReadWord(ushort address)
        {
            byte lo = ReadByte(address);
            byte hi = ReadByte(unchecked((ushort)(address + 1)));
            return (ushort)(lo | (hi << 8));
        }

        protected byte FetchByte()
        {
            byte val = ReadByte(pc);
            pc = unchecked((ushort)(pc + 1));
            return val;
        }

        protected ushort FetchWord()
        {
            byte lo = FetchByte();
            byte hi = FetchByte();
            return (ushort)(lo | (hi << 8));
        }

        protected void PushByte(byte value)
        {
            WriteByte((ushort)(0x0100 | SP), value);
            SP = unchecked((byte)(SP - 1));
        }

        protected byte PopByte()
        {
            SP = unchecked((byte)(SP + 1));
            return ReadByte((ushort)(0x0100 | SP));
        }

        protected void PushWord(ushort value)
        {
            PushByte((byte)(value >> 8));
            PushByte((byte)(value & 0xFF));
        }

        protected ushort PopWord()
        {
            byte lo = PopByte();
            byte hi = PopByte();
            return (ushort)(lo | (hi << 8));
        }

        protected void SetFlag(byte flag, bool condition)
        {
            byte mask = (byte)(flag & 0xCF);
            if(condition)
            {
                pFlags |= mask;
            }
            else
            {
                pFlags &= (byte)~mask;
            }
        }

        protected bool GetFlag(byte flag) => (pFlags & flag) != 0;

        protected byte SetNZ(byte value)
        {
            SetFlag(FlagZ, value == 0);
            SetFlag(FlagN, (value & 0x80) != 0);
            return value;
        }

        protected bool IsIrqLineAsserted()
        {
            lock(gpioSync)
            {
                return irqLine;
            }
        }

        protected bool ConsumePendingNmi()
        {
            lock(gpioSync)
            {
                if(!nmiPending)
                {
                    return false;
                }
                nmiPending = false;
                return true;
            }
        }

        protected void PollInterrupts(bool irqDisableEffective)
        {
            bool nmi;
            bool irq;
            lock(gpioSync)
            {
                nmi = nmiPending;
                nmiPending = false;
                irq = irqLine;
            }
            if(nmi)
            {
                latchedNmi = true;
            }
            if(!irqDisableEffective && irq)
            {
                latchedIrq = true;
            }
            else if(irqDisableEffective)
            {
                latchedIrq = false;
            }
        }

        private void ServiceHardwareInterrupt(ushort vector)
        {
            // Hardware IRQ/NMI: 2 discarded reads at PC, 3 pushes (B=0), vector hijack sampled before vector fetch
            _ = ReadByte(pc);
            _ = ReadByte(pc);
            PushWord(pc);
            PushByte((byte)(pFlags | FlagU));
            SetFlag(FlagI, true);
            OnInterruptServiced();
            if(vector == 0xFFFE && ConsumePendingNmi())
            {
                vector = 0xFFFA;
            }
            pc = ReadWord(vector);
        }

        // Cycle-accurate addressing mode helpers
        protected ushort AddrZeroPage() => FetchByte();

        protected ushort AddrZeroPageIndexed(byte index)
        {
            byte zp = FetchByte();
            _ = ReadByte(zp);
            return unchecked((byte)(zp + index));
        }

        protected ushort AddrAbsolute() => FetchWord();

        protected ushort AddrAbsoluteIndexed(byte index, bool alwaysReadProvisional)
        {
            ushort baseAddr = FetchWord();
            return IndexedAddress(baseAddr, index, alwaysReadProvisional);
        }

        protected ushort IndexedAddress(ushort baseAddr, byte index, bool alwaysReadProvisional)
        {
            ushort effective = unchecked((ushort)(baseAddr + index));
            ushort provisional = (ushort)((baseAddr & 0xFF00) | (effective & 0xFF));
            if(alwaysReadProvisional || provisional != effective)
            {
                _ = ReadByte(provisional);
            }
            return effective;
        }

        protected ushort AddrIndirectX()
        {
            byte zp = FetchByte();
            _ = ReadByte(zp);
            byte ptr = unchecked((byte)(zp + X));
            byte lo = ReadByte(ptr);
            byte hi = ReadByte(unchecked((byte)(ptr + 1)));
            return (ushort)(lo | (hi << 8));
        }

        protected ushort FetchIndirectPointer()
        {
            byte zp = FetchByte();
            byte lo = ReadByte(zp);
            byte hi = ReadByte(unchecked((byte)(zp + 1)));
            return (ushort)(lo | (hi << 8));
        }

        protected ushort AddrIndirectY(bool alwaysReadProvisional)
        {
            return IndexedAddress(FetchIndirectPointer(), Y, alwaysReadProvisional);
        }

        protected ushort AddrIndirectYWithBase(out ushort baseAddr)
        {
            baseAddr = FetchIndirectPointer();
            return IndexedAddress(baseAddr, Y, alwaysReadProvisional: true);
        }

        private byte ModifyMemory(ushort address, Func<byte, byte> operation)
        {
            byte oldValue = ReadByte(address);
            WriteByte(address, oldValue);
            byte newValue = operation(oldValue);
            WriteByte(address, newValue);
            return newValue;
        }

        protected void Branch(bool condition)
        {
            PollInterrupts(GetFlag(FlagI));
            sbyte offset = (sbyte)FetchByte();
            if(!condition)
            {
                return;
            }

            _ = ReadByte(pc);
            ushort target = unchecked((ushort)(pc + offset));
            if((pc & 0xFF00) != (target & 0xFF00))
            {
                PollInterrupts(GetFlag(FlagI));
                _ = ReadByte((ushort)((pc & 0xFF00) | (target & 0xFF)));
            }
            pc = target;
        }

        private void OpAdc(byte value)
        {
            byte carry = GetFlag(FlagC) ? (byte)1 : (byte)0;
            if(decimalModeEnabled && GetFlag(FlagD))
            {
                int lo = (A & 0x0F) + (value & 0x0F) + carry;
                if(lo > 9)
                {
                    lo += 6;
                }
                int hi = (A >> 4) + (value >> 4) + (lo > 0x0F ? 1 : 0);
                int binSum = A + value + carry;
                SetFlag(FlagZ, (binSum & 0xFF) == 0);
                SetFlag(FlagN, (hi & 0x08) != 0);
                SetFlag(FlagV, (~(A ^ value) & (A ^ (hi << 4)) & 0x80) != 0);
                if(hi > 9)
                {
                    hi += 6;
                }
                SetFlag(FlagC, hi > 0x0F);
                A = (byte)(((hi & 0x0F) << 4) | (lo & 0x0F));
            }
            else
            {
                int sum = A + value + carry;
                SetFlag(FlagC, sum > 0xFF);
                SetFlag(FlagV, (~(A ^ value) & (A ^ sum) & 0x80) != 0);
                A = SetNZ((byte)(sum & 0xFF));
            }
        }

        private void OpSbc(byte value)
        {
            if(decimalModeEnabled && GetFlag(FlagD))
            {
                byte borrow = GetFlag(FlagC) ? (byte)0 : (byte)1;
                int lo = (A & 0x0F) - (value & 0x0F) - borrow;
                if(lo < 0)
                {
                    lo = ((lo - 6) & 0x0F) - 0x10;
                }
                int hi = (A >> 4) - (value >> 4) - (lo < 0 ? 1 : 0);
                int binDiff = A - value - borrow;
                SetFlag(FlagZ, (binDiff & 0xFF) == 0);
                SetFlag(FlagN, (binDiff & 0x80) != 0);
                SetFlag(FlagV, ((A ^ value) & (A ^ binDiff) & 0x80) != 0);
                if(hi < 0)
                {
                    hi -= 6;
                }
                SetFlag(FlagC, binDiff >= 0);
                A = (byte)(((hi & 0x0F) << 4) | (lo & 0x0F));
            }
            else
            {
                OpAdc((byte)~value);
            }
        }

        protected void OpCmp(byte reg, byte value)
        {
            int diff = reg - value;
            SetFlag(FlagC, reg >= value);
            SetNZ((byte)(diff & 0xFF));
        }

        protected void OpBit(byte value)
        {
            SetFlag(FlagZ, (A & value) == 0);
            SetFlag(FlagV, (value & 0x40) != 0);
            SetFlag(FlagN, (value & 0x80) != 0);
        }

        protected byte OpInc(byte value) => SetNZ(unchecked((byte)(value + 1)));

        protected byte OpDec(byte value) => SetNZ(unchecked((byte)(value - 1)));

        protected byte OpAsl(byte value)
        {
            SetFlag(FlagC, (value & 0x80) != 0);
            return SetNZ((byte)(value << 1));
        }

        protected byte OpLsr(byte value)
        {
            SetFlag(FlagC, (value & 0x01) != 0);
            return SetNZ((byte)(value >> 1));
        }

        protected byte OpRol(byte value)
        {
            byte c = GetFlag(FlagC) ? (byte)1 : (byte)0;
            SetFlag(FlagC, (value & 0x80) != 0);
            return SetNZ((byte)((value << 1) | c));
        }

        protected byte OpRor(byte value)
        {
            byte c = GetFlag(FlagC) ? (byte)0x80 : (byte)0;
            SetFlag(FlagC, (value & 0x01) != 0);
            return SetNZ((byte)((value >> 1) | c));
        }

        private void OpArr(byte operand)
        {
            int anded = A & operand;
            int rotated = (anded >> 1) | (GetFlag(FlagC) ? 0x80 : 0);
            A = SetNZ((byte)rotated);
            SetFlag(FlagV, ((anded ^ rotated) & 0x40) != 0);

            if(!decimalModeEnabled || !GetFlag(FlagD))
            {
                SetFlag(FlagC, (rotated & 0x40) != 0);
                return;
            }

            if((anded & 0x0F) + (anded & 1) > 5)
            {
                rotated = (rotated & 0xF0) | ((rotated + 6) & 0x0F);
            }

            bool carry = (anded & 0xF0) + (anded & 0x10) > 0x50;
            SetFlag(FlagC, carry);
            A = unchecked((byte)(rotated + (carry ? 0x60 : 0)));
        }

        private void OpSha(ushort baseAddr, ushort effective, byte source)
        {
            byte stored = (byte)(source & (((baseAddr >> 8) + 1) & 0xFF));
            ushort target = (baseAddr & 0xFF00) != (effective & 0xFF00)
                ? (ushort)((stored << 8) | (effective & 0xFF))
                : effective;
            WriteByte(target, stored);
        }

        private void ExecuteIndexedSha(byte index, byte source)
        {
            ushort baseAddr = FetchWord();
            ushort effective = IndexedAddress(baseAddr, index, true);
            OpSha(baseAddr, effective, source);
        }

        protected virtual void StepInstruction()
        {
            byte opcode = FetchByte();
            ushort addr;
            bool pollAtEnd = true;
            bool oldI = GetFlag(FlagI);

            switch(opcode)
            {
                // LDA
                case 0xA9: A = SetNZ(FetchByte()); break;
                case 0xA5: A = SetNZ(ReadByte(AddrZeroPage())); break;
                case 0xB5: A = SetNZ(ReadByte(AddrZeroPageIndexed(X))); break;
                case 0xAD: A = SetNZ(ReadByte(AddrAbsolute())); break;
                case 0xBD: A = SetNZ(ReadByte(AddrAbsoluteIndexed(X, false))); break;
                case 0xB9: A = SetNZ(ReadByte(AddrAbsoluteIndexed(Y, false))); break;
                case 0xA1: A = SetNZ(ReadByte(AddrIndirectX())); break;
                case 0xB1: A = SetNZ(ReadByte(AddrIndirectY(false))); break;

                // LDX
                case 0xA2: X = SetNZ(FetchByte()); break;
                case 0xA6: X = SetNZ(ReadByte(AddrZeroPage())); break;
                case 0xB6: X = SetNZ(ReadByte(AddrZeroPageIndexed(Y))); break;
                case 0xAE: X = SetNZ(ReadByte(AddrAbsolute())); break;
                case 0xBE: X = SetNZ(ReadByte(AddrAbsoluteIndexed(Y, false))); break;

                // LDY
                case 0xA0: Y = SetNZ(FetchByte()); break;
                case 0xA4: Y = SetNZ(ReadByte(AddrZeroPage())); break;
                case 0xB4: Y = SetNZ(ReadByte(AddrZeroPageIndexed(X))); break;
                case 0xAC: Y = SetNZ(ReadByte(AddrAbsolute())); break;
                case 0xBC: Y = SetNZ(ReadByte(AddrAbsoluteIndexed(X, false))); break;

                // STA
                case 0x85: WriteByte(AddrZeroPage(), A); break;
                case 0x95: WriteByte(AddrZeroPageIndexed(X), A); break;
                case 0x8D: WriteByte(AddrAbsolute(), A); break;
                case 0x9D: WriteByte(AddrAbsoluteIndexed(X, true), A); break;
                case 0x99: WriteByte(AddrAbsoluteIndexed(Y, true), A); break;
                case 0x81: WriteByte(AddrIndirectX(), A); break;
                case 0x91: WriteByte(AddrIndirectY(true), A); break;

                // STX
                case 0x86: WriteByte(AddrZeroPage(), X); break;
                case 0x96: WriteByte(AddrZeroPageIndexed(Y), X); break;
                case 0x8E: WriteByte(AddrAbsolute(), X); break;

                // STY
                case 0x84: WriteByte(AddrZeroPage(), Y); break;
                case 0x94: WriteByte(AddrZeroPageIndexed(X), Y); break;
                case 0x8C: WriteByte(AddrAbsolute(), Y); break;

                // Transfers (2 cycles: dummy read at PC)
                case 0xAA: _ = ReadByte(pc); X = SetNZ(A); break; // TAX
                case 0x8A: _ = ReadByte(pc); A = SetNZ(X); break; // TXA
                case 0xA8: _ = ReadByte(pc); Y = SetNZ(A); break; // TAY
                case 0x98: _ = ReadByte(pc); A = SetNZ(Y); break; // TYA
                case 0xBA: _ = ReadByte(pc); X = SetNZ(SP); break; // TSX
                case 0x9A: _ = ReadByte(pc); SP = X; break; // TXS

                // Stack
                case 0x48: _ = ReadByte(pc); PushByte(A); break; // PHA
                case 0x68: _ = ReadByte(pc); _ = ReadByte((ushort)(0x0100 | SP)); A = SetNZ(PopByte()); break; // PLA
                case 0x08: _ = ReadByte(pc); PushByte((byte)(pFlags | FlagB | FlagU)); break; // PHP
                case 0x28: // PLP (polls at penultimate cycle 3 with old I)
                    _ = ReadByte(pc);
                    _ = ReadByte((ushort)(0x0100 | SP));
                    PollInterrupts(oldI);
                    pFlags = (byte)(PopByte() & 0xCF);
                    pollAtEnd = false;
                    break;

                // Logical AND
                case 0x29: A = SetNZ((byte)(A & FetchByte())); break;
                case 0x25: A = SetNZ((byte)(A & ReadByte(AddrZeroPage()))); break;
                case 0x35: A = SetNZ((byte)(A & ReadByte(AddrZeroPageIndexed(X)))); break;
                case 0x2D: A = SetNZ((byte)(A & ReadByte(AddrAbsolute()))); break;
                case 0x3D: A = SetNZ((byte)(A & ReadByte(AddrAbsoluteIndexed(X, false)))); break;
                case 0x39: A = SetNZ((byte)(A & ReadByte(AddrAbsoluteIndexed(Y, false)))); break;
                case 0x21: A = SetNZ((byte)(A & ReadByte(AddrIndirectX()))); break;
                case 0x31: A = SetNZ((byte)(A & ReadByte(AddrIndirectY(false)))); break;

                // Logical ORA
                case 0x09: A = SetNZ((byte)(A | FetchByte())); break;
                case 0x05: A = SetNZ((byte)(A | ReadByte(AddrZeroPage()))); break;
                case 0x15: A = SetNZ((byte)(A | ReadByte(AddrZeroPageIndexed(X)))); break;
                case 0x0D: A = SetNZ((byte)(A | ReadByte(AddrAbsolute()))); break;
                case 0x1D: A = SetNZ((byte)(A | ReadByte(AddrAbsoluteIndexed(X, false)))); break;
                case 0x19: A = SetNZ((byte)(A | ReadByte(AddrAbsoluteIndexed(Y, false)))); break;
                case 0x01: A = SetNZ((byte)(A | ReadByte(AddrIndirectX()))); break;
                case 0x11: A = SetNZ((byte)(A | ReadByte(AddrIndirectY(false)))); break;

                // Logical EOR
                case 0x49: A = SetNZ((byte)(A ^ FetchByte())); break;
                case 0x45: A = SetNZ((byte)(A ^ ReadByte(AddrZeroPage()))); break;
                case 0x55: A = SetNZ((byte)(A ^ ReadByte(AddrZeroPageIndexed(X)))); break;
                case 0x4D: A = SetNZ((byte)(A ^ ReadByte(AddrAbsolute()))); break;
                case 0x5D: A = SetNZ((byte)(A ^ ReadByte(AddrAbsoluteIndexed(X, false)))); break;
                case 0x59: A = SetNZ((byte)(A ^ ReadByte(AddrAbsoluteIndexed(Y, false)))); break;
                case 0x41: A = SetNZ((byte)(A ^ ReadByte(AddrIndirectX()))); break;
                case 0x51: A = SetNZ((byte)(A ^ ReadByte(AddrIndirectY(false)))); break;

                // BIT
                case 0x24: OpBit(ReadByte(AddrZeroPage())); break;
                case 0x2C: OpBit(ReadByte(AddrAbsolute())); break;

                // ADC
                case 0x69: OpAdc(FetchByte()); break;
                case 0x65: OpAdc(ReadByte(AddrZeroPage())); break;
                case 0x75: OpAdc(ReadByte(AddrZeroPageIndexed(X))); break;
                case 0x6D: OpAdc(ReadByte(AddrAbsolute())); break;
                case 0x7D: OpAdc(ReadByte(AddrAbsoluteIndexed(X, false))); break;
                case 0x79: OpAdc(ReadByte(AddrAbsoluteIndexed(Y, false))); break;
                case 0x61: OpAdc(ReadByte(AddrIndirectX())); break;
                case 0x71: OpAdc(ReadByte(AddrIndirectY(false))); break;

                // SBC
                case 0xE9: OpSbc(FetchByte()); break;
                case 0xE5: OpSbc(ReadByte(AddrZeroPage())); break;
                case 0xF5: OpSbc(ReadByte(AddrZeroPageIndexed(X))); break;
                case 0xED: OpSbc(ReadByte(AddrAbsolute())); break;
                case 0xFD: OpSbc(ReadByte(AddrAbsoluteIndexed(X, false))); break;
                case 0xF9: OpSbc(ReadByte(AddrAbsoluteIndexed(Y, false))); break;
                case 0xE1: OpSbc(ReadByte(AddrIndirectX())); break;
                case 0xF1: OpSbc(ReadByte(AddrIndirectY(false))); break;

                // CMP
                case 0xC9: OpCmp(A, FetchByte()); break;
                case 0xC5: OpCmp(A, ReadByte(AddrZeroPage())); break;
                case 0xD5: OpCmp(A, ReadByte(AddrZeroPageIndexed(X))); break;
                case 0xCD: OpCmp(A, ReadByte(AddrAbsolute())); break;
                case 0xDD: OpCmp(A, ReadByte(AddrAbsoluteIndexed(X, false))); break;
                case 0xD9: OpCmp(A, ReadByte(AddrAbsoluteIndexed(Y, false))); break;
                case 0xC1: OpCmp(A, ReadByte(AddrIndirectX())); break;
                case 0xD1: OpCmp(A, ReadByte(AddrIndirectY(false))); break;

                // CPX
                case 0xE0: OpCmp(X, FetchByte()); break;
                case 0xE4: OpCmp(X, ReadByte(AddrZeroPage())); break;
                case 0xEC: OpCmp(X, ReadByte(AddrAbsolute())); break;

                // CPY
                case 0xC0: OpCmp(Y, FetchByte()); break;
                case 0xC4: OpCmp(Y, ReadByte(AddrZeroPage())); break;
                case 0xCC: OpCmp(Y, ReadByte(AddrAbsolute())); break;

                // INC / INX / INY
                case 0xE6: ModifyMemory(AddrZeroPage(), OpInc); break;
                case 0xF6: ModifyMemory(AddrZeroPageIndexed(X), OpInc); break;
                case 0xEE: ModifyMemory(AddrAbsolute(), OpInc); break;
                case 0xFE: ModifyMemory(AddrAbsoluteIndexed(X, true), OpInc); break;
                case 0xE8: _ = ReadByte(pc); X = OpInc(X); break; // INX
                case 0xC8: _ = ReadByte(pc); Y = OpInc(Y); break; // INY

                // DEC / DEX / DEY
                case 0xC6: ModifyMemory(AddrZeroPage(), OpDec); break;
                case 0xD6: ModifyMemory(AddrZeroPageIndexed(X), OpDec); break;
                case 0xCE: ModifyMemory(AddrAbsolute(), OpDec); break;
                case 0xDE: ModifyMemory(AddrAbsoluteIndexed(X, true), OpDec); break;
                case 0xCA: _ = ReadByte(pc); X = OpDec(X); break; // DEX
                case 0x88: _ = ReadByte(pc); Y = OpDec(Y); break; // DEY

                // ASL
                case 0x0A: _ = ReadByte(pc); A = OpAsl(A); break;
                case 0x06: ModifyMemory(AddrZeroPage(), OpAsl); break;
                case 0x16: ModifyMemory(AddrZeroPageIndexed(X), OpAsl); break;
                case 0x0E: ModifyMemory(AddrAbsolute(), OpAsl); break;
                case 0x1E: ModifyMemory(AddrAbsoluteIndexed(X, true), OpAsl); break;

                // LSR
                case 0x4A: _ = ReadByte(pc); A = OpLsr(A); break;
                case 0x46: ModifyMemory(AddrZeroPage(), OpLsr); break;
                case 0x56: ModifyMemory(AddrZeroPageIndexed(X), OpLsr); break;
                case 0x4E: ModifyMemory(AddrAbsolute(), OpLsr); break;
                case 0x5E: ModifyMemory(AddrAbsoluteIndexed(X, true), OpLsr); break;

                // ROL
                case 0x2A: _ = ReadByte(pc); A = OpRol(A); break;
                case 0x26: ModifyMemory(AddrZeroPage(), OpRol); break;
                case 0x36: ModifyMemory(AddrZeroPageIndexed(X), OpRol); break;
                case 0x2E: ModifyMemory(AddrAbsolute(), OpRol); break;
                case 0x3E: ModifyMemory(AddrAbsoluteIndexed(X, true), OpRol); break;

                // ROR
                case 0x6A: _ = ReadByte(pc); A = OpRor(A); break;
                case 0x66: ModifyMemory(AddrZeroPage(), OpRor); break;
                case 0x76: ModifyMemory(AddrZeroPageIndexed(X), OpRor); break;
                case 0x6E: ModifyMemory(AddrAbsolute(), OpRor); break;
                case 0x7E: ModifyMemory(AddrAbsoluteIndexed(X, true), OpRor); break;

                // Jumps & Calls
                case 0x4C: pc = FetchWord(); break; // JMP abs
                case 0x6C: // JMP (ind) with NMOS 6502 page-boundary wrap bug
                    addr = FetchWord();
                    byte lo = ReadByte(addr);
                    ushort hiAddr = (ushort)((addr & 0xFF00) | ((addr + 1) & 0x00FF));
                    byte hi = ReadByte(hiAddr);
                    pc = (ushort)(lo | (hi << 8));
                    break;
                case 0x20: // JSR abs (reads high byte AFTER stack pushes)
                {
                    byte low = FetchByte();
                    _ = ReadByte((ushort)(0x0100 | SP));
                    PushWord(pc);
                    byte high = FetchByte();
                    pc = (ushort)(low | (high << 8));
                    break;
                }
                case 0x60: // RTS
                {
                    _ = ReadByte(pc);
                    _ = ReadByte((ushort)(0x0100 | SP));
                    ushort ret = PopWord();
                    _ = ReadByte(ret);
                    pc = unchecked((ushort)(ret + 1));
                    break;
                }
                case 0x40: // RTI (polls at penultimate cycle 5 with restored I)
                {
                    _ = ReadByte(pc);
                    _ = ReadByte((ushort)(0x0100 | SP));
                    pFlags = (byte)(PopByte() & 0xCF);
                    byte pcl = PopByte();
                    PollInterrupts(GetFlag(FlagI));
                    byte pch = PopByte();
                    pc = (ushort)(pcl | (pch << 8));
                    pollAtEnd = false;
                    break;
                }
                case 0x00: // BRK
                {
                    _ = FetchByte();
                    PushWord(pc);
                    PushByte((byte)(pFlags | FlagU | FlagB));
                    SetFlag(FlagI, true);
                    ushort vector = ConsumePendingNmi() ? (ushort)0xFFFA : (ushort)0xFFFE;
                    pc = ReadWord(vector);
                    pollAtEnd = false;
                    break;
                }

                // Branches
                case 0x90: Branch(!GetFlag(FlagC)); pollAtEnd = false; break; // BCC
                case 0xB0: Branch(GetFlag(FlagC)); pollAtEnd = false; break;  // BCS
                case 0xF0: Branch(GetFlag(FlagZ)); pollAtEnd = false; break;  // BEQ
                case 0xD0: Branch(!GetFlag(FlagZ)); pollAtEnd = false; break; // BNE
                case 0x30: Branch(GetFlag(FlagN)); pollAtEnd = false; break;  // BMI
                case 0x10: Branch(!GetFlag(FlagN)); pollAtEnd = false; break; // BPL
                case 0x50: Branch(!GetFlag(FlagV)); pollAtEnd = false; break; // BVC
                case 0x70: Branch(GetFlag(FlagV)); pollAtEnd = false; break;  // BVS

                // Flag control (CLI/SEI poll with old I)
                case 0x18: _ = ReadByte(pc); SetFlag(FlagC, false); break; // CLC
                case 0x38: _ = ReadByte(pc); SetFlag(FlagC, true); break;  // SEC
                case 0x58: // CLI (polls at penultimate cycle 1 with old I)
                    PollInterrupts(oldI);
                    _ = ReadByte(pc);
                    SetFlag(FlagI, false);
                    pollAtEnd = false;
                    break;
                case 0x78: // SEI (polls at penultimate cycle 1 with old I)
                    PollInterrupts(oldI);
                    _ = ReadByte(pc);
                    SetFlag(FlagI, true);
                    pollAtEnd = false;
                    break;
                case 0xB8: _ = ReadByte(pc); SetFlag(FlagV, false); break; // CLV
                case 0xD8: _ = ReadByte(pc); SetFlag(FlagD, false); break; // CLD
                case 0xF8: _ = ReadByte(pc); SetFlag(FlagD, true); break;  // SED

                // NOP
                case 0xEA: _ = ReadByte(pc); break;

                default:
                    if(!EnableIllegalOpcodes)
                    {
                        throw new InvalidOperationException($"Illegal MOS 6502 opcode 0x{opcode:X2} at PC=0x{(ushort)(pc - 1):X4}");
                    }
                    ExecuteUndocumentedOpcode(opcode, ref pollAtEnd);
                    break;
            }

            if(pollAtEnd)
            {
                PollInterrupts(GetFlag(FlagI));
            }
        }

        private void ExecuteUndocumentedOpcode(byte opcode, ref bool pollAtEnd)
        {
            ushort addr;
            ushort baseAddr;

            switch(opcode)
            {
                // SLO (ASL + ORA)
                case 0x03: A = SetNZ((byte)(A | ModifyMemory(AddrIndirectX(), OpAsl))); break;
                case 0x07: A = SetNZ((byte)(A | ModifyMemory(AddrZeroPage(), OpAsl))); break;
                case 0x0F: A = SetNZ((byte)(A | ModifyMemory(AddrAbsolute(), OpAsl))); break;
                case 0x13: A = SetNZ((byte)(A | ModifyMemory(AddrIndirectY(true), OpAsl))); break;
                case 0x17: A = SetNZ((byte)(A | ModifyMemory(AddrZeroPageIndexed(X), OpAsl))); break;
                case 0x1B: A = SetNZ((byte)(A | ModifyMemory(AddrAbsoluteIndexed(Y, true), OpAsl))); break;
                case 0x1F: A = SetNZ((byte)(A | ModifyMemory(AddrAbsoluteIndexed(X, true), OpAsl))); break;

                // RLA (ROL + AND)
                case 0x23: A = SetNZ((byte)(A & ModifyMemory(AddrIndirectX(), OpRol))); break;
                case 0x27: A = SetNZ((byte)(A & ModifyMemory(AddrZeroPage(), OpRol))); break;
                case 0x2F: A = SetNZ((byte)(A & ModifyMemory(AddrAbsolute(), OpRol))); break;
                case 0x33: A = SetNZ((byte)(A & ModifyMemory(AddrIndirectY(true), OpRol))); break;
                case 0x37: A = SetNZ((byte)(A & ModifyMemory(AddrZeroPageIndexed(X), OpRol))); break;
                case 0x3B: A = SetNZ((byte)(A & ModifyMemory(AddrAbsoluteIndexed(Y, true), OpRol))); break;
                case 0x3F: A = SetNZ((byte)(A & ModifyMemory(AddrAbsoluteIndexed(X, true), OpRol))); break;

                // SRE (LSR + EOR)
                case 0x43: A = SetNZ((byte)(A ^ ModifyMemory(AddrIndirectX(), OpLsr))); break;
                case 0x47: A = SetNZ((byte)(A ^ ModifyMemory(AddrZeroPage(), OpLsr))); break;
                case 0x4F: A = SetNZ((byte)(A ^ ModifyMemory(AddrAbsolute(), OpLsr))); break;
                case 0x53: A = SetNZ((byte)(A ^ ModifyMemory(AddrIndirectY(true), OpLsr))); break;
                case 0x57: A = SetNZ((byte)(A ^ ModifyMemory(AddrZeroPageIndexed(X), OpLsr))); break;
                case 0x5B: A = SetNZ((byte)(A ^ ModifyMemory(AddrAbsoluteIndexed(Y, true), OpLsr))); break;
                case 0x5F: A = SetNZ((byte)(A ^ ModifyMemory(AddrAbsoluteIndexed(X, true), OpLsr))); break;

                // RRA (ROR + ADC)
                case 0x63: OpAdc(ModifyMemory(AddrIndirectX(), OpRor)); break;
                case 0x67: OpAdc(ModifyMemory(AddrZeroPage(), OpRor)); break;
                case 0x6F: OpAdc(ModifyMemory(AddrAbsolute(), OpRor)); break;
                case 0x73: OpAdc(ModifyMemory(AddrIndirectY(true), OpRor)); break;
                case 0x77: OpAdc(ModifyMemory(AddrZeroPageIndexed(X), OpRor)); break;
                case 0x7B: OpAdc(ModifyMemory(AddrAbsoluteIndexed(Y, true), OpRor)); break;
                case 0x7F: OpAdc(ModifyMemory(AddrAbsoluteIndexed(X, true), OpRor)); break;

                // DCP (DEC + CMP)
                case 0xC3: OpCmp(A, ModifyMemory(AddrIndirectX(), OpDec)); break;
                case 0xC7: OpCmp(A, ModifyMemory(AddrZeroPage(), OpDec)); break;
                case 0xCF: OpCmp(A, ModifyMemory(AddrAbsolute(), OpDec)); break;
                case 0xD3: OpCmp(A, ModifyMemory(AddrIndirectY(true), OpDec)); break;
                case 0xD7: OpCmp(A, ModifyMemory(AddrZeroPageIndexed(X), OpDec)); break;
                case 0xDB: OpCmp(A, ModifyMemory(AddrAbsoluteIndexed(Y, true), OpDec)); break;
                case 0xDF: OpCmp(A, ModifyMemory(AddrAbsoluteIndexed(X, true), OpDec)); break;

                // ISC/ISB (INC + SBC)
                case 0xE3: OpSbc(ModifyMemory(AddrIndirectX(), OpInc)); break;
                case 0xE7: OpSbc(ModifyMemory(AddrZeroPage(), OpInc)); break;
                case 0xEF: OpSbc(ModifyMemory(AddrAbsolute(), OpInc)); break;
                case 0xF3: OpSbc(ModifyMemory(AddrIndirectY(true), OpInc)); break;
                case 0xF7: OpSbc(ModifyMemory(AddrZeroPageIndexed(X), OpInc)); break;
                case 0xFB: OpSbc(ModifyMemory(AddrAbsoluteIndexed(Y, true), OpInc)); break;
                case 0xFF: OpSbc(ModifyMemory(AddrAbsoluteIndexed(X, true), OpInc)); break;

                // SAX
                case 0x83: WriteByte(AddrIndirectX(), (byte)(A & X)); break;
                case 0x87: WriteByte(AddrZeroPage(), (byte)(A & X)); break;
                case 0x8F: WriteByte(AddrAbsolute(), (byte)(A & X)); break;
                case 0x97: WriteByte(AddrZeroPageIndexed(Y), (byte)(A & X)); break;

                // LAX
                case 0xA3: A = X = SetNZ(ReadByte(AddrIndirectX())); break;
                case 0xA7: A = X = SetNZ(ReadByte(AddrZeroPage())); break;
                case 0xAF: A = X = SetNZ(ReadByte(AddrAbsolute())); break;
                case 0xB3: A = X = SetNZ(ReadByte(AddrIndirectY(false))); break;
                case 0xB7: A = X = SetNZ(ReadByte(AddrZeroPageIndexed(Y))); break;
                case 0xBF: A = X = SetNZ(ReadByte(AddrAbsoluteIndexed(Y, false))); break;

                // LAS
                case 0xBB: A = X = SP = SetNZ((byte)(ReadByte(AddrAbsoluteIndexed(Y, false)) & SP)); break;

                // Immediate ALU undocumented
                case 0x0B:
                case 0x2B:
                    A = SetNZ((byte)(A & FetchByte()));
                    SetFlag(FlagC, GetFlag(FlagN));
                    break;
                case 0x4B: A = OpLsr((byte)(A & FetchByte())); break; // ALR
                case 0x6B: OpArr(FetchByte()); break; // ARR
                case 0xCB: // AXS/SBX
                {
                    int diff = (A & X) - FetchByte();
                    X = SetNZ(unchecked((byte)diff));
                    SetFlag(FlagC, diff >= 0);
                    break;
                }
                case 0xEB: OpSbc(FetchByte()); break; // SBC alias

                // ANE / LXA (deterministic reference magic 0xEE)
                case 0x8B: A = SetNZ((byte)((A | AneMagic) & X & FetchByte())); break;
                case 0xAB: A = X = SetNZ((byte)((A | AneMagic) & FetchByte())); break;

                // SHA / TAS / SHY / SHX
                case 0x93:
                    addr = AddrIndirectYWithBase(out baseAddr);
                    OpSha(baseAddr, addr, (byte)(A & X));
                    break;
                case 0x9F: ExecuteIndexedSha(Y, (byte)(A & X)); break;
                case 0x9B: // TAS
                    SP = (byte)(A & X);
                    ExecuteIndexedSha(Y, SP);
                    break;
                case 0x9C: ExecuteIndexedSha(X, Y); break; // SHY
                case 0x9E: ExecuteIndexedSha(Y, X); break; // SHX

                // Undocumented NOPs
                case 0x1A: case 0x3A: case 0x5A: case 0x7A: case 0xDA: case 0xFA:
                    _ = ReadByte(pc);
                    break;
                case 0x80: case 0x82: case 0x89: case 0xC2: case 0xE2:
                    _ = FetchByte();
                    break;
                case 0x04: case 0x44: case 0x64:
                    _ = ReadByte(AddrZeroPage());
                    break;
                case 0x14: case 0x34: case 0x54: case 0x74: case 0xD4: case 0xF4:
                    _ = ReadByte(AddrZeroPageIndexed(X));
                    break;
                case 0x0C:
                    _ = ReadByte(AddrAbsolute());
                    break;
                case 0x1C: case 0x3C: case 0x5C: case 0x7C: case 0xDC: case 0xFC:
                    _ = ReadByte(AddrAbsoluteIndexed(X, false));
                    break;

                // JAM / KIL
                case 0x02: case 0x12: case 0x22: case 0x32: case 0x42: case 0x52:
                case 0x62: case 0x72: case 0x92: case 0xB2: case 0xD2: case 0xF2:
                    _ = ReadByte(pc);
                    _ = ReadByte(0xFFFF);
                    _ = ReadByte(0xFFFE);
                    _ = ReadByte(0xFFFE);
                    Jammed = true;
                    pollAtEnd = false;
                    this.Log(LogLevel.Warning, "Mos6502: CPU jammed by opcode 0x{0:X2} at PC=0x{1:X4}", opcode, (ushort)(pc - 1));
                    break;
            }
        }

        private const int IrqPin = 0;
        private const int NmiPin = 1;
        private const int ResetPin = 2;
        private const int RdyPin = 3;
        private const int SoPin = 4;

        private const byte AneMagic = 0xEE;
        protected const byte FlagC = 0x01;
        protected const byte FlagZ = 0x02;
        protected const byte FlagI = 0x04;
        protected const byte FlagD = 0x08;
        protected const byte FlagB = 0x10;
        protected const byte FlagU = 0x20;
        protected const byte FlagV = 0x40;
        protected const byte FlagN = 0x80;

        private readonly object gpioSync = new object();
        protected readonly bool decimalModeEnabled;
        protected ushort pc;
        private bool pcInitialized;
        protected byte pFlags;
        private ulong executedInstructions;
        protected ulong cycleCount;
        private ulong cycleBudgetDebt;
        private bool irqLine;
        private bool nmiPending;
        private bool nmiPrev;
        private bool resetPrev;
        private bool pendingReset;
        private bool rdyStalled;
        private bool soPending;
        private bool soPrev;
        private bool latchedIrq;
        private bool latchedNmi;
    }
}
