using System;
using Antmicro.Renode.Core;

namespace Antmicro.Renode.Peripherals.CPU
{
    /// <summary>
    /// WDC W65C02S (8-bit CMOS) CPU model for Renode.
    /// Extends Mos6502 with all 65C02 instructions (BRA, PHX/PLX/PHY/PLY, STZ,
    /// INC/DEC A, TRB/TSB, BIT #imm/zp,X/abs,X, (zp), JMP (abs,X), RMB/SMB/BBR/BBS,
    /// WAI/STP), CMOS BCD flags &amp; extra cycle, fixed JMP (abs) page wrap,
    /// RMW dummy-read timing, and D-flag clearing on interrupts/RESET.
    /// </summary>
    public class W65c02s : Mos6502
    {
        public W65c02s(IMachine machine, uint id = 0, string cpuType = "w65c02s")
            : base(machine, id, cpuType, decimalModeEnabled: true, enableIllegalOpcodes: true)
        {
        }

        public override string Architecture => "65c02";

        protected override bool IsStopped => stopped;

        protected override bool IsWaitingForInterrupt => waiting;

        protected override void OnWakeWithoutInterrupt()
        {
            waiting = false;
        }

        protected override void OnInterruptServiced()
        {
            waiting = false;
            SetFlag(FlagD, false);
        }

        protected override void OnResetServiced()
        {
            waiting = false;
            stopped = false;
            SetFlag(FlagD, false);
        }

        private byte ModifyMemoryCmos(ushort address, Func<byte, byte> operation)
        {
            byte oldValue = ReadByte(address);
            _ = ReadByte(address);
            byte newValue = operation(oldValue);
            WriteByte(address, newValue);
            return newValue;
        }

        private ushort AddrZeroPageIndexedCmos(byte index) => AddrZeroPageIndexed(index);

        private ushort AddrIndirectX_Cmos() => AddrIndirectX();

        private ushort AddrAbsoluteIndexedCmos(byte index, bool alwaysReadProvisional)
        {
            ushort baseAddr = FetchWord();
            ushort effective = unchecked((ushort)(baseAddr + index));
            if(alwaysReadProvisional || (baseAddr & 0xFF00) != (effective & 0xFF00))
            {
                _ = ReadByte(unchecked((ushort)(pc - 1)));
            }
            return effective;
        }

        private ushort AddrIndirectY_Cmos(bool alwaysReadProvisional)
        {
            ushort baseAddr = FetchIndirectPointer();
            ushort effective = unchecked((ushort)(baseAddr + Y));
            if(alwaysReadProvisional || (baseAddr & 0xFF00) != (effective & 0xFF00))
            {
                _ = ReadByte(unchecked((ushort)(pc - 1)));
            }
            return effective;
        }

        private void OpAdcCmos(byte value, ushort lastReadAddr)
        {
            byte carry = GetFlag(FlagC) ? (byte)1 : (byte)0;
            if(GetFlag(FlagD))
            {
                _ = ReadByte(lastReadAddr);
                int lo = (A & 0x0F) + (value & 0x0F) + carry;
                if(lo > 9)
                {
                    lo += 6;
                }
                int hi = (A >> 4) + (value >> 4) + (lo > 0x0F ? 1 : 0);
                SetFlag(FlagV, (~(A ^ value) & (A ^ (hi << 4)) & 0x80) != 0);
                if(hi > 9)
                {
                    hi += 6;
                }
                SetFlag(FlagC, hi > 0x0F);
                A = SetNZ((byte)(((hi & 0x0F) << 4) | (lo & 0x0F)));
            }
            else
            {
                int sum = A + value + carry;
                SetFlag(FlagC, sum > 0xFF);
                SetFlag(FlagV, (~(A ^ value) & (A ^ sum) & 0x80) != 0);
                A = SetNZ((byte)(sum & 0xFF));
            }
        }

        private void OpSbcCmos(byte value, ushort lastReadAddr)
        {
            byte borrow = GetFlag(FlagC) ? (byte)0 : (byte)1;
            if(GetFlag(FlagD))
            {
                _ = ReadByte(lastReadAddr);
                int binDiff = A - value - borrow;
                int lo = (A & 0x0F) - (value & 0x0F) - borrow;
                int res = binDiff;
                if(lo < 0)
                {
                    res -= 6;
                }
                if(binDiff < 0)
                {
                    res -= 0x60;
                }
                SetFlag(FlagV, ((A ^ value) & (A ^ binDiff) & 0x80) != 0);
                SetFlag(FlagC, binDiff >= 0);
                A = SetNZ(unchecked((byte)res));
            }
            else
            {
                OpAdcCmos((byte)~value, lastReadAddr);
            }
        }

        private void OpTsb(ushort addr)
        {
            byte val = ReadByte(addr);
            _ = ReadByte(addr);
            SetFlag(FlagZ, (A & val) == 0);
            WriteByte(addr, (byte)(val | A));
        }

        private void OpTrb(ushort addr)
        {
            byte val = ReadByte(addr);
            _ = ReadByte(addr);
            SetFlag(FlagZ, (A & val) == 0);
            WriteByte(addr, (byte)(val & ~A));
        }

        private void ModifyBit(int bit, bool set)
        {
            ushort address = AddrZeroPage();
            byte value = ReadByte(address);
            _ = ReadByte(address);
            int mask = 1 << bit;
            WriteByte(address, (byte)(set ? value | mask : value & ~mask));
        }

        private void BranchBit(int bit, bool branchIfSet)
        {
            byte zp = FetchByte();
            byte val = ReadByte(zp);
            _ = ReadByte(zp);
            PollInterrupts(GetFlag(FlagI));
            sbyte offset = (sbyte)FetchByte();
            bool isSet = (val & (1 << bit)) != 0;
            if(isSet == branchIfSet)
            {
                _ = ReadByte(pc);
                ushort target = unchecked((ushort)(pc + offset));
                if((pc & 0xFF00) != (target & 0xFF00))
                {
                    _ = ReadByte(pc);
                }
                pc = target;
            }
        }

        protected override void StepInstruction()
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
                case 0xB5: A = SetNZ(ReadByte(AddrZeroPageIndexedCmos(X))); break;
                case 0xAD: A = SetNZ(ReadByte(AddrAbsolute())); break;
                case 0xBD: A = SetNZ(ReadByte(AddrAbsoluteIndexedCmos(X, false))); break;
                case 0xB9: A = SetNZ(ReadByte(AddrAbsoluteIndexedCmos(Y, false))); break;
                case 0xA1: A = SetNZ(ReadByte(AddrIndirectX_Cmos())); break;
                case 0xB1: A = SetNZ(ReadByte(AddrIndirectY_Cmos(false))); break;
                case 0xB2: A = SetNZ(ReadByte(FetchIndirectPointer())); break;

                // LDX
                case 0xA2: X = SetNZ(FetchByte()); break;
                case 0xA6: X = SetNZ(ReadByte(AddrZeroPage())); break;
                case 0xB6: X = SetNZ(ReadByte(AddrZeroPageIndexedCmos(Y))); break;
                case 0xAE: X = SetNZ(ReadByte(AddrAbsolute())); break;
                case 0xBE: X = SetNZ(ReadByte(AddrAbsoluteIndexedCmos(Y, false))); break;

                // LDY
                case 0xA0: Y = SetNZ(FetchByte()); break;
                case 0xA4: Y = SetNZ(ReadByte(AddrZeroPage())); break;
                case 0xB4: Y = SetNZ(ReadByte(AddrZeroPageIndexedCmos(X))); break;
                case 0xAC: Y = SetNZ(ReadByte(AddrAbsolute())); break;
                case 0xBC: Y = SetNZ(ReadByte(AddrAbsoluteIndexedCmos(X, false))); break;

                // STA
                case 0x85: WriteByte(AddrZeroPage(), A); break;
                case 0x95: WriteByte(AddrZeroPageIndexedCmos(X), A); break;
                case 0x8D: WriteByte(AddrAbsolute(), A); break;
                case 0x9D: WriteByte(AddrAbsoluteIndexedCmos(X, true), A); break;
                case 0x99: WriteByte(AddrAbsoluteIndexedCmos(Y, true), A); break;
                case 0x81: WriteByte(AddrIndirectX_Cmos(), A); break;
                case 0x91: WriteByte(AddrIndirectY_Cmos(true), A); break;
                case 0x92: WriteByte(FetchIndirectPointer(), A); break;

                // STX / STY / STZ
                case 0x86: WriteByte(AddrZeroPage(), X); break;
                case 0x96: WriteByte(AddrZeroPageIndexedCmos(Y), X); break;
                case 0x8E: WriteByte(AddrAbsolute(), X); break;
                case 0x84: WriteByte(AddrZeroPage(), Y); break;
                case 0x94: WriteByte(AddrZeroPageIndexedCmos(X), Y); break;
                case 0x8C: WriteByte(AddrAbsolute(), Y); break;
                case 0x64: WriteByte(AddrZeroPage(), 0); break;
                case 0x74: WriteByte(AddrZeroPageIndexedCmos(X), 0); break;
                case 0x9C: WriteByte(AddrAbsolute(), 0); break;
                case 0x9E: WriteByte(AddrAbsoluteIndexedCmos(X, true), 0); break;

                // Transfers
                case 0xAA: _ = ReadByte(pc); X = SetNZ(A); break;
                case 0x8A: _ = ReadByte(pc); A = SetNZ(X); break;
                case 0xA8: _ = ReadByte(pc); Y = SetNZ(A); break;
                case 0x98: _ = ReadByte(pc); A = SetNZ(Y); break;
                case 0xBA: _ = ReadByte(pc); X = SetNZ(SP); break;
                case 0x9A: _ = ReadByte(pc); SP = X; break;

                // Stack
                case 0x48: _ = ReadByte(pc); PushByte(A); break;
                case 0x68: _ = ReadByte(pc); _ = ReadByte((ushort)(0x0100 | SP)); A = SetNZ(PopByte()); break;
                case 0xDA: _ = ReadByte(pc); PushByte(X); break;
                case 0xFA: _ = ReadByte(pc); _ = ReadByte((ushort)(0x0100 | SP)); X = SetNZ(PopByte()); break;
                case 0x5A: _ = ReadByte(pc); PushByte(Y); break;
                case 0x7A: _ = ReadByte(pc); _ = ReadByte((ushort)(0x0100 | SP)); Y = SetNZ(PopByte()); break;
                case 0x08: _ = ReadByte(pc); PushByte((byte)(pFlags | FlagB | FlagU)); break;
                case 0x28:
                    _ = ReadByte(pc);
                    _ = ReadByte((ushort)(0x0100 | SP));
                    PollInterrupts(oldI);
                    pFlags = (byte)(PopByte() & 0xCF);
                    pollAtEnd = false;
                    break;

                // AND
                case 0x29: A = SetNZ((byte)(A & FetchByte())); break;
                case 0x25: A = SetNZ((byte)(A & ReadByte(AddrZeroPage()))); break;
                case 0x35: A = SetNZ((byte)(A & ReadByte(AddrZeroPageIndexedCmos(X)))); break;
                case 0x2D: A = SetNZ((byte)(A & ReadByte(AddrAbsolute()))); break;
                case 0x3D: A = SetNZ((byte)(A & ReadByte(AddrAbsoluteIndexedCmos(X, false)))); break;
                case 0x39: A = SetNZ((byte)(A & ReadByte(AddrAbsoluteIndexedCmos(Y, false)))); break;
                case 0x21: A = SetNZ((byte)(A & ReadByte(AddrIndirectX_Cmos()))); break;
                case 0x31: A = SetNZ((byte)(A & ReadByte(AddrIndirectY_Cmos(false)))); break;
                case 0x32: A = SetNZ((byte)(A & ReadByte(FetchIndirectPointer()))); break;

                // ORA
                case 0x09: A = SetNZ((byte)(A | FetchByte())); break;
                case 0x05: A = SetNZ((byte)(A | ReadByte(AddrZeroPage()))); break;
                case 0x15: A = SetNZ((byte)(A | ReadByte(AddrZeroPageIndexedCmos(X)))); break;
                case 0x0D: A = SetNZ((byte)(A | ReadByte(AddrAbsolute()))); break;
                case 0x1D: A = SetNZ((byte)(A | ReadByte(AddrAbsoluteIndexedCmos(X, false)))); break;
                case 0x19: A = SetNZ((byte)(A | ReadByte(AddrAbsoluteIndexedCmos(Y, false)))); break;
                case 0x01: A = SetNZ((byte)(A | ReadByte(AddrIndirectX_Cmos()))); break;
                case 0x11: A = SetNZ((byte)(A | ReadByte(AddrIndirectY_Cmos(false)))); break;
                case 0x12: A = SetNZ((byte)(A | ReadByte(FetchIndirectPointer()))); break;

                // EOR
                case 0x49: A = SetNZ((byte)(A ^ FetchByte())); break;
                case 0x45: A = SetNZ((byte)(A ^ ReadByte(AddrZeroPage()))); break;
                case 0x55: A = SetNZ((byte)(A ^ ReadByte(AddrZeroPageIndexedCmos(X)))); break;
                case 0x4D: A = SetNZ((byte)(A ^ ReadByte(AddrAbsolute()))); break;
                case 0x5D: A = SetNZ((byte)(A ^ ReadByte(AddrAbsoluteIndexedCmos(X, false)))); break;
                case 0x59: A = SetNZ((byte)(A ^ ReadByte(AddrAbsoluteIndexedCmos(Y, false)))); break;
                case 0x41: A = SetNZ((byte)(A ^ ReadByte(AddrIndirectX_Cmos()))); break;
                case 0x51: A = SetNZ((byte)(A ^ ReadByte(AddrIndirectY_Cmos(false)))); break;
                case 0x52: A = SetNZ((byte)(A ^ ReadByte(FetchIndirectPointer()))); break;

                // BIT / TSB / TRB
                case 0x89: SetFlag(FlagZ, (A & FetchByte()) == 0); break; // BIT #imm leaves N/V unchanged
                case 0x24: OpBit(ReadByte(AddrZeroPage())); break;
                case 0x34: OpBit(ReadByte(AddrZeroPageIndexedCmos(X))); break;
                case 0x2C: OpBit(ReadByte(AddrAbsolute())); break;
                case 0x3C: OpBit(ReadByte(AddrAbsoluteIndexedCmos(X, false))); break;
                case 0x04: OpTsb(AddrZeroPage()); break;
                case 0x0C: OpTsb(AddrAbsolute()); break;
                case 0x14: OpTrb(AddrZeroPage()); break;
                case 0x1C: OpTrb(AddrAbsolute()); break;

                // ADC
                case 0x69: addr = pc; OpAdcCmos(FetchByte(), addr); break;
                case 0x65: addr = AddrZeroPage(); OpAdcCmos(ReadByte(addr), addr); break;
                case 0x75: addr = AddrZeroPageIndexedCmos(X); OpAdcCmos(ReadByte(addr), addr); break;
                case 0x6D: addr = AddrAbsolute(); OpAdcCmos(ReadByte(addr), addr); break;
                case 0x7D: addr = AddrAbsoluteIndexedCmos(X, false); OpAdcCmos(ReadByte(addr), addr); break;
                case 0x79: addr = AddrAbsoluteIndexedCmos(Y, false); OpAdcCmos(ReadByte(addr), addr); break;
                case 0x61: addr = AddrIndirectX_Cmos(); OpAdcCmos(ReadByte(addr), addr); break;
                case 0x71: addr = AddrIndirectY_Cmos(false); OpAdcCmos(ReadByte(addr), addr); break;
                case 0x72: addr = FetchIndirectPointer(); OpAdcCmos(ReadByte(addr), addr); break;

                // SBC
                case 0xE9: addr = pc; OpSbcCmos(FetchByte(), addr); break;
                case 0xE5: addr = AddrZeroPage(); OpSbcCmos(ReadByte(addr), addr); break;
                case 0xF5: addr = AddrZeroPageIndexedCmos(X); OpSbcCmos(ReadByte(addr), addr); break;
                case 0xED: addr = AddrAbsolute(); OpSbcCmos(ReadByte(addr), addr); break;
                case 0xFD: addr = AddrAbsoluteIndexedCmos(X, false); OpSbcCmos(ReadByte(addr), addr); break;
                case 0xF9: addr = AddrAbsoluteIndexedCmos(Y, false); OpSbcCmos(ReadByte(addr), addr); break;
                case 0xE1: addr = AddrIndirectX_Cmos(); OpSbcCmos(ReadByte(addr), addr); break;
                case 0xF1: addr = AddrIndirectY_Cmos(false); OpSbcCmos(ReadByte(addr), addr); break;
                case 0xF2: addr = FetchIndirectPointer(); OpSbcCmos(ReadByte(addr), addr); break;

                // CMP / CPX / CPY
                case 0xC9: OpCmp(A, FetchByte()); break;
                case 0xC5: OpCmp(A, ReadByte(AddrZeroPage())); break;
                case 0xD5: OpCmp(A, ReadByte(AddrZeroPageIndexedCmos(X))); break;
                case 0xCD: OpCmp(A, ReadByte(AddrAbsolute())); break;
                case 0xDD: OpCmp(A, ReadByte(AddrAbsoluteIndexedCmos(X, false))); break;
                case 0xD9: OpCmp(A, ReadByte(AddrAbsoluteIndexedCmos(Y, false))); break;
                case 0xC1: OpCmp(A, ReadByte(AddrIndirectX_Cmos())); break;
                case 0xD1: OpCmp(A, ReadByte(AddrIndirectY_Cmos(false))); break;
                case 0xD2: OpCmp(A, ReadByte(FetchIndirectPointer())); break;
                case 0xE0: OpCmp(X, FetchByte()); break;
                case 0xE4: OpCmp(X, ReadByte(AddrZeroPage())); break;
                case 0xEC: OpCmp(X, ReadByte(AddrAbsolute())); break;
                case 0xC0: OpCmp(Y, FetchByte()); break;
                case 0xC4: OpCmp(Y, ReadByte(AddrZeroPage())); break;
                case 0xCC: OpCmp(Y, ReadByte(AddrAbsolute())); break;

                // INC / DEC
                case 0x1A: _ = ReadByte(pc); A = OpInc(A); break;
                case 0xE6: ModifyMemoryCmos(AddrZeroPage(), OpInc); break;
                case 0xF6: ModifyMemoryCmos(AddrZeroPageIndexedCmos(X), OpInc); break;
                case 0xEE: ModifyMemoryCmos(AddrAbsolute(), OpInc); break;
                case 0xFE: ModifyMemoryCmos(AddrAbsoluteIndexedCmos(X, true), OpInc); break;
                case 0xE8: _ = ReadByte(pc); X = OpInc(X); break;
                case 0xC8: _ = ReadByte(pc); Y = OpInc(Y); break;
                case 0x3A: _ = ReadByte(pc); A = OpDec(A); break;
                case 0xC6: ModifyMemoryCmos(AddrZeroPage(), OpDec); break;
                case 0xD6: ModifyMemoryCmos(AddrZeroPageIndexedCmos(X), OpDec); break;
                case 0xCE: ModifyMemoryCmos(AddrAbsolute(), OpDec); break;
                case 0xDE: ModifyMemoryCmos(AddrAbsoluteIndexedCmos(X, true), OpDec); break;
                case 0xCA: _ = ReadByte(pc); X = OpDec(X); break;
                case 0x88: _ = ReadByte(pc); Y = OpDec(Y); break;

                // Shifts & Rotates (abs,X is 6 cycles without page cross, 7 with page cross)
                case 0x0A: _ = ReadByte(pc); A = OpAsl(A); break;
                case 0x06: ModifyMemoryCmos(AddrZeroPage(), OpAsl); break;
                case 0x16: ModifyMemoryCmos(AddrZeroPageIndexedCmos(X), OpAsl); break;
                case 0x0E: ModifyMemoryCmos(AddrAbsolute(), OpAsl); break;
                case 0x1E: ModifyMemoryCmos(AddrAbsoluteIndexedCmos(X, false), OpAsl); break;
                case 0x4A: _ = ReadByte(pc); A = OpLsr(A); break;
                case 0x46: ModifyMemoryCmos(AddrZeroPage(), OpLsr); break;
                case 0x56: ModifyMemoryCmos(AddrZeroPageIndexedCmos(X), OpLsr); break;
                case 0x4E: ModifyMemoryCmos(AddrAbsolute(), OpLsr); break;
                case 0x5E: ModifyMemoryCmos(AddrAbsoluteIndexedCmos(X, false), OpLsr); break;
                case 0x2A: _ = ReadByte(pc); A = OpRol(A); break;
                case 0x26: ModifyMemoryCmos(AddrZeroPage(), OpRol); break;
                case 0x36: ModifyMemoryCmos(AddrZeroPageIndexedCmos(X), OpRol); break;
                case 0x2E: ModifyMemoryCmos(AddrAbsolute(), OpRol); break;
                case 0x3E: ModifyMemoryCmos(AddrAbsoluteIndexedCmos(X, false), OpRol); break;
                case 0x6A: _ = ReadByte(pc); A = OpRor(A); break;
                case 0x66: ModifyMemoryCmos(AddrZeroPage(), OpRor); break;
                case 0x76: ModifyMemoryCmos(AddrZeroPageIndexedCmos(X), OpRor); break;
                case 0x6E: ModifyMemoryCmos(AddrAbsolute(), OpRor); break;
                case 0x7E: ModifyMemoryCmos(AddrAbsoluteIndexedCmos(X, false), OpRor); break;

                // Jumps & Calls
                case 0x4C: pc = FetchWord(); break;
                case 0x6C: // JMP (abs) fixed on 65C02 (6 cycles; page-cross reads wrap addr before high byte)
                {
                    addr = FetchWord();
                    byte lo = ReadByte(addr);
                    if((addr & 0xFF) == 0xFF)
                    {
                        _ = ReadByte((ushort)(addr & 0xFF00));
                    }
                    else
                    {
                        _ = ReadByte(unchecked((ushort)(addr + 1)));
                    }
                    byte hi = ReadByte(unchecked((ushort)(addr + 1)));
                    pc = (ushort)(lo | (hi << 8));
                    break;
                }
                case 0x7C: // JMP (abs,X)
                {
                    ushort baseAddr = FetchWord();
                    _ = ReadByte(unchecked((ushort)(pc - 2)));
                    addr = unchecked((ushort)(baseAddr + X));
                    pc = ReadWord(addr);
                    break;
                }
                case 0x20:
                {
                    byte low = FetchByte();
                    _ = ReadByte((ushort)(0x0100 | SP));
                    PushWord(pc);
                    byte high = FetchByte();
                    pc = (ushort)(low | (high << 8));
                    break;
                }
                case 0x60:
                {
                    _ = ReadByte(pc);
                    _ = ReadByte((ushort)(0x0100 | SP));
                    ushort ret = PopWord();
                    _ = ReadByte(ret);
                    pc = unchecked((ushort)(ret + 1));
                    break;
                }
                case 0x40:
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
                case 0x00:
                {
                    _ = FetchByte();
                    PushWord(pc);
                    PushByte((byte)(pFlags | FlagU | FlagB));
                    SetFlag(FlagI, true);
                    SetFlag(FlagD, false);
                    // CMOS 65C02: BRK always vectors through $FFFE; pending NMI runs after entry
                    pc = ReadWord(0xFFFE);
                    pollAtEnd = false;
                    break;
                }

                // Branches
                case 0x80: Branch(true); pollAtEnd = false; break; // BRA
                case 0x90: Branch(!GetFlag(FlagC)); pollAtEnd = false; break;
                case 0xB0: Branch(GetFlag(FlagC)); pollAtEnd = false; break;
                case 0xF0: Branch(GetFlag(FlagZ)); pollAtEnd = false; break;
                case 0xD0: Branch(!GetFlag(FlagZ)); pollAtEnd = false; break;
                case 0x30: Branch(GetFlag(FlagN)); pollAtEnd = false; break;
                case 0x10: Branch(!GetFlag(FlagN)); pollAtEnd = false; break;
                case 0x50: Branch(!GetFlag(FlagV)); pollAtEnd = false; break;
                case 0x70: Branch(GetFlag(FlagV)); pollAtEnd = false; break;

                // Flags
                case 0x18: _ = ReadByte(pc); SetFlag(FlagC, false); break;
                case 0x38: _ = ReadByte(pc); SetFlag(FlagC, true); break;
                case 0x58: PollInterrupts(oldI); _ = ReadByte(pc); SetFlag(FlagI, false); pollAtEnd = false; break;
                case 0x78: PollInterrupts(oldI); _ = ReadByte(pc); SetFlag(FlagI, true); pollAtEnd = false; break;
                case 0xB8: _ = ReadByte(pc); SetFlag(FlagV, false); break;
                case 0xD8: _ = ReadByte(pc); SetFlag(FlagD, false); break;
                case 0xF8: _ = ReadByte(pc); SetFlag(FlagD, true); break;

                // RMB0..7 & SMB0..7
                case 0x07: case 0x17: case 0x27: case 0x37: case 0x47: case 0x57: case 0x67: case 0x77:
                    ModifyBit(opcode >> 4, false);
                    break;
                case 0x87: case 0x97: case 0xA7: case 0xB7: case 0xC7: case 0xD7: case 0xE7: case 0xF7:
                    ModifyBit((opcode - 0x80) >> 4, true);
                    break;

                // BBR0..7 & BBS0..7
                case 0x0F: case 0x1F: case 0x2F: case 0x3F: case 0x4F: case 0x5F: case 0x6F: case 0x7F:
                    BranchBit(opcode >> 4, false);
                    pollAtEnd = false;
                    break;
                case 0x8F: case 0x9F: case 0xAF: case 0xBF: case 0xCF: case 0xDF: case 0xEF: case 0xFF:
                    BranchBit((opcode - 0x80) >> 4, true);
                    pollAtEnd = false;
                    break;

                // WAI / STP
                case 0xCB:
                    _ = ReadByte(pc);
                    _ = ReadByte(pc);
                    waiting = true;
                    pollAtEnd = false;
                    break;
                case 0xDB:
                    _ = ReadByte(pc);
                    _ = ReadByte(pc);
                    stopped = true;
                    pollAtEnd = false;
                    break;

                // NOP (1-byte, 2-byte, 3-byte CMOS NOP encodings)
                case 0xEA: _ = ReadByte(pc); break;
                case 0x02: case 0x22: case 0x42: case 0x62: case 0x82: case 0xC2: case 0xE2:
                    _ = FetchByte();
                    break;
                case 0x44:
                    _ = ReadByte(AddrZeroPage());
                    break;
                case 0x54: case 0xD4: case 0xF4:
                    _ = ReadByte(AddrZeroPageIndexedCmos(X));
                    break;
                case 0x5C: case 0xDC: case 0xFC:
                    addr = FetchWord();
                    _ = ReadByte(unchecked((ushort)(pc - 1)));
                    break;
                default:
                    // Remaining 1-byte CMOS NOPs (x3, xB) execute in 1 cycle
                    break;
            }

            if(pollAtEnd)
            {
                PollInterrupts(GetFlag(FlagI));
            }
        }

        private bool waiting;
        private bool stopped;
    }
}
