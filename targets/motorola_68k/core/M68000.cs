using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Utilities;
using ELFSharp.ELF;

namespace Antmicro.Renode.Peripherals.CPU
{
    /// <summary>
    /// Direct fast-path 24-bit big-endian bus interface for MC68000 systems (e.g. Sega Mega Drive).
    /// </summary>
    public interface IM68kBus
    {
        byte Read8(uint addr);
        ushort Read16(uint addr);
        uint Read32(uint addr);
        void Write8(uint addr, byte value);
        void Write16(uint addr, ushort value);
        void Write32(uint addr, uint value);
        void TickCycles(int cycles);
    }

    /// <summary>
    /// Motorola MC68000 (16/32-bit CISC) CPU model for Renode.
    /// Implements big-endian 24-bit addressing, D0-D7 / A0-A7 (USP/SSP) register file,
    /// full MC68000 ISA (groups 0x0-0xE), all 12 addressing modes, cycle accounting,
    /// and 7-level autovectored interrupts + hardware exceptions.
    /// </summary>
    public class M68000 : BaseCPU, IGPIOReceiver
    {
        public M68000(IMachine machine, uint id = 0, string cpuType = "m68000")
            : base(id, cpuType, machine, Endianess.BigEndian)
        {
            PerformanceInMips = 8; // 7.67 MHz NTSC nominal
            ResetRegisters();
        }

        public override string Architecture => "m68k";
        public override ulong ExecutedInstructions => executedInstructions;
        public ulong CycleCount => cycleCount;
        public IM68kBus DirectBus { get; set; }
        public bool DisableTasMemoryWrite { get; set; } = false;
        private ushort lastIr;

        private sealed class AddressErrorException : Exception
        {
            public readonly uint FaultAddr;
            public readonly bool IsRead;
            public AddressErrorException(uint addr, bool isRead) { FaultAddr = addr; IsRead = isRead; }
        }

        public override RegisterValue PC
        {
            get => pc;
            set => pc = (uint)value & 0x00FFFFFFu;
        }

        public uint[] D => d;
        public uint[] A => a;
        public uint USP { get => usp; set => usp = value; }
        public uint SSP { get => ssp; set => ssp = value; }
        public ushort SR { get => sr; set => SetSR(value); }

        public uint SP
        {
            get => ((sr & 0x2000) != 0) ? ssp : usp;
            set
            {
                if((sr & 0x2000) != 0) ssp = value;
                else usp = value;
                a[7] = value;
            }
        }

        private void ResetRegisters()
        {
            Array.Clear(d, 0, 8);
            Array.Clear(a, 0, 8);
            usp = 0;
            ssp = 0;
            sr = 0x2700; // Supervisor mode, IPL=7
            pc = 0;
            pendingIrqMask = 0;
            stopped = false;
            halted = false;
            resetLoaded = false;
            cycleBudgetDebt = 0;
        }

        public override void Reset()
        {
            base.Reset();
            ResetRegisters();
        }

        public void SoftReset()
        {
            ResetRegisters();
        }

        public void RaiseInterrupt(int level)
        {
            if(level >= 1 && level <= 7) pendingIrqMask |= (1 << level);
        }

        public void OnGPIO(int number, bool value)
        {
            if(number >= 1 && number <= 7)
            {
                if(value) pendingIrqMask |= (1 << number);
                else pendingIrqMask &= ~(1 << number);
            }
        }

        private int HighestPendingIrq()
        {
            for(int l = 7; l >= 1; l--)
                if((pendingIrqMask & (1 << l)) != 0) return l;
            return 0;
        }

        public override ExecutionResult ExecuteInstructions(ulong numberOfInstructionsToExecute, out ulong numberOfExecutedInstructions)
        {
            ulong targetCycles = numberOfInstructionsToExecute;
            ulong executed = 0;
            if(cycleBudgetDebt > 0)
            {
                if(cycleBudgetDebt >= targetCycles)
                {
                    cycleBudgetDebt -= targetCycles;
                    DirectBus?.TickCycles((int)targetCycles);
                    numberOfExecutedInstructions = targetCycles;
                    return ExecutionResult.Ok;
                }
                DirectBus?.TickCycles((int)cycleBudgetDebt);
                executed = cycleBudgetDebt;
                cycleBudgetDebt = 0;
            }

            while(executed < targetCycles && !halted)
            {
                DirectBus?.TickCycles(0); // Apply any pending ROM load / Reset before fetching next instruction
                if(!resetLoaded)
                {
                    resetLoaded = true;
                    ssp = Read32(0x000000);
                    pc = Read32(0x000004) & 0x00FFFFFFu;
                    a[7] = ssp;
                    sr = 0x2700;
                }
                ulong before = cycleCount;
                StepInstruction();
                int delta = (int)(cycleCount - before);
                if(delta <= 0) delta = 4;
                DirectBus?.TickCycles(delta);
                executed += (ulong)delta;
            }

            if(executed > targetCycles)
            {
                cycleBudgetDebt = executed - targetCycles;
                numberOfExecutedInstructions = targetCycles;
            }
            else
            {
                numberOfExecutedInstructions = executed;
            }
            return halted ? ExecutionResult.Aborted : ExecutionResult.Ok;
        }

        // --- Bus Access Helpers (Big-Endian, 24-bit masked) ---
        private byte Read8(uint addr)
        {
            addr &= 0x00FFFFFFu;
            if(DirectBus != null) return DirectBus.Read8(addr);
            return Bus.ReadByte(addr);
        }

        private ushort Read16(uint addr)
        {
            addr &= 0x00FFFFFFu;
            if((addr & 1u) != 0) throw new AddressErrorException(addr, true);
            if(DirectBus != null) return DirectBus.Read16(addr);
            return (ushort)((Bus.ReadByte(addr) << 8) | Bus.ReadByte((addr + 1) & 0x00FFFFFFu));
        }

        private uint Read32(uint addr)
        {
            addr &= 0x00FFFFFFu;
            if((addr & 1u) != 0) throw new AddressErrorException(addr, true);
            if(DirectBus != null) return DirectBus.Read32(addr);
            return ((uint)Read16(addr) << 16) | Read16(addr + 2);
        }

        private void Write8(uint addr, byte val)
        {
            addr &= 0x00FFFFFFu;
            if(DirectBus != null) { DirectBus.Write8(addr, val); return; }
            Bus.WriteByte(addr, val);
        }

        private void Write16(uint addr, ushort val)
        {
            addr &= 0x00FFFFFFu;
            if((addr & 1u) != 0) throw new AddressErrorException(addr, false);
            if(DirectBus != null) { DirectBus.Write16(addr, val); return; }
            Bus.WriteByte(addr, (byte)(val >> 8));
            Bus.WriteByte((addr + 1) & 0x00FFFFFFu, (byte)val);
        }

        private void Write32(uint addr, uint val)
        {
            addr &= 0x00FFFFFFu;
            if((addr & 1u) != 0) throw new AddressErrorException(addr, false);
            if(DirectBus != null) { DirectBus.Write32(addr, val); return; }
            Write16(addr, (ushort)(val >> 16));
            Write16(addr + 2, (ushort)val);
        }

        private uint ReadSized(uint addr, int size) =>
            size == 1 ? Read8(addr) : (size == 2 ? Read16(addr) : Read32(addr));

        private void WriteSized(uint addr, int size, uint val)
        {
            if(size == 1) Write8(addr, (byte)val);
            else if(size == 2) Write16(addr, (ushort)val);
            else Write32(addr, val);
        }

        private ushort Fetch16()
        {
            ushort v = Read16(pc);
            pc = (pc + 2) & 0x00FFFFFFu;
            return v;
        }

        private uint Fetch32()
        {
            uint hi = Fetch16();
            uint lo = Fetch16();
            return (hi << 16) | lo;
        }

        // --- Status Register & Flags ---
        private bool FlagC { get => (sr & 0x0001) != 0; set { if(value) sr |= 0x0001; else sr &= 0xFFFE; } }
        private bool FlagV { get => (sr & 0x0002) != 0; set { if(value) sr |= 0x0002; else sr &= 0xFFFD; } }
        private bool FlagZ { get => (sr & 0x0004) != 0; set { if(value) sr |= 0x0004; else sr &= 0xFFFB; } }
        private bool FlagN { get => (sr & 0x0008) != 0; set { if(value) sr |= 0x0008; else sr &= 0xFFF7; } }
        private bool FlagX { get => (sr & 0x0010) != 0; set { if(value) sr |= 0x0010; else sr &= 0xFFEF; } }
        private bool FlagS => (sr & 0x2000) != 0;
        private int IplMask => (sr >> 8) & 7;

        private void SetSR(ushort newSr)
        {
            bool oldS = FlagS;
            bool newS = (newSr & 0x2000) != 0;
            if(oldS != newS)
            {
                if(oldS) ssp = a[7];
                else usp = a[7];
                a[7] = newS ? ssp : usp;
            }
            sr = (ushort)(newSr & 0xA71Fu);
        }

        private void SetFlagsNZ(uint val, int size)
        {
            uint mask = SizeMask(size);
            uint msb = SizeMsb(size);
            val &= mask;
            FlagZ = (val == 0);
            FlagN = (val & msb) != 0;
        }

        private static uint SizeMask(int size) => size == 1 ? 0xFFu : (size == 2 ? 0xFFFFu : 0xFFFFFFFFu);
        private static uint SizeMsb(int size) => size == 1 ? 0x80u : (size == 2 ? 0x8000u : 0x80000000u);
        private static int SignExtend(uint val, int size) =>
            size == 1 ? (sbyte)(byte)val : (size == 2 ? (short)(ushort)val : (int)val);

        private void Push16(ushort v) { uint sp = SP - 2; SP = sp; Write16(sp, v); }
        private void Push32(uint v) { uint sp = SP - 4; SP = sp; Write32(sp, v); }
        private ushort Pop16() { uint sp = SP; ushort v = Read16(sp); SP = sp + 2; return v; }
        private uint Pop32() { uint sp = SP; uint v = Read32(sp); SP = sp + 4; return v; }

        private void TakeException(int vector, int newIpl = -1)
        {
            ushort oldSr = sr;
            SetSR((ushort)((sr | 0x2000) & 0x7FFF));
            if(newIpl >= 0) sr = (ushort)((sr & 0xF8FF) | ((newIpl & 7) << 8));
            Push32(pc);
            Push16(oldSr);
            pc = Read32((uint)(vector * 4)) & 0x00FFFFFFu;
            stopped = false;
            cycleCount += 44;
        }

        private void TakeAddressError(uint faultAddr, bool isRead, ushort ir)
        {
            ushort oldSr = sr;
            SetSR((ushort)((sr | 0x2000) & 0x7FFF));
            if((SP & 1u) != 0)
            {
                halted = true;
                return;
            }
            ushort ssw = (ushort)((isRead ? 0x10 : 0x00) | ((oldSr & 0x2000) != 0 ? 0x05 : 0x01));
            Push32(pc);
            Push16(oldSr);
            Push16(ir);
            Push32(faultAddr);
            Push16(ssw);
            pc = Read32(12) & 0x00FFFFFFu;
            stopped = false;
            cycleCount += 50;
        }

        // --- Effective Address (EA) Decoding ---
        private struct EaLoc
        {
            public bool IsReg;
            public bool IsAddrReg;
            public int Reg;
            public bool IsImm;
            public uint ImmVal;
            public uint Addr;
        }

        private EaLoc ResolveEA(int mode, int reg, int size, out int extraCycles)
        {
            extraCycles = 0;
            var loc = new EaLoc { Reg = reg };
            switch(mode)
            {
                case 0: // Dn
                    loc.IsReg = true;
                    return loc;
                case 1: // An
                    loc.IsReg = true;
                    loc.IsAddrReg = true;
                    return loc;
                case 2: // (An)
                    loc.Addr = (reg == 7 ? SP : a[reg]);
                    extraCycles = (size == 4) ? 8 : 4;
                    return loc;
                case 3: // (An)+
                {
                    uint cur = (reg == 7 ? SP : a[reg]);
                    loc.Addr = cur;
                    uint step = (reg == 7 && size == 1) ? 2u : (uint)size;
                    if(reg == 7) SP = cur + step; else a[reg] = cur + step;
                    extraCycles = (size == 4) ? 8 : 4;
                    return loc;
                }
                case 4: // -(An)
                {
                    uint cur = (reg == 7 ? SP : a[reg]);
                    uint step = (reg == 7 && size == 1) ? 2u : (uint)size;
                    cur -= step;
                    if(reg == 7) SP = cur; else a[reg] = cur;
                    loc.Addr = cur;
                    extraCycles = (size == 4) ? 10 : 6;
                    return loc;
                }
                case 5: // (d16, An)
                {
                    short disp = (short)Fetch16();
                    uint baseA = (reg == 7 ? SP : a[reg]);
                    loc.Addr = (uint)(baseA + disp);
                    extraCycles = (size == 4) ? 12 : 8;
                    return loc;
                }
                case 6: // (d8, An, Xn)
                {
                    ushort ext = Fetch16();
                    uint baseA = (reg == 7 ? SP : a[reg]);
                    loc.Addr = CalcIndexedAddr(baseA, ext);
                    extraCycles = (size == 4) ? 14 : 10;
                    return loc;
                }
                case 7:
                    switch(reg)
                    {
                        case 0: // (xxx).W
                            loc.Addr = (uint)(int)(short)Fetch16();
                            extraCycles = (size == 4) ? 12 : 8;
                            return loc;
                        case 1: // (xxx).L
                            loc.Addr = Fetch32();
                            extraCycles = (size == 4) ? 16 : 12;
                            return loc;
                        case 2: // (d16, PC)
                        {
                            uint basePc = pc;
                            short disp = (short)Fetch16();
                            loc.Addr = (uint)(basePc + disp);
                            extraCycles = (size == 4) ? 12 : 8;
                            return loc;
                        }
                        case 3: // (d8, PC, Xn)
                        {
                            uint basePc = pc;
                            ushort ext = Fetch16();
                            loc.Addr = CalcIndexedAddr(basePc, ext);
                            extraCycles = (size == 4) ? 14 : 10;
                            return loc;
                        }
                        case 4: // #imm
                            loc.IsImm = true;
                            loc.ImmVal = (size == 4) ? Fetch32() : (size == 2 ? Fetch16() : (uint)(Fetch16() & 0xFF));
                            extraCycles = (size == 4) ? 8 : 4;
                            return loc;
                    }
                    break;
            }
            return loc;
        }

        private uint CalcIndexedAddr(uint baseAddr, ushort ext)
        {
            sbyte disp = (sbyte)(ext & 0xFF);
            bool isAddr = (ext & 0x8000) != 0;
            int xreg = (ext >> 12) & 7;
            bool isLong = (ext & 0x0800) != 0;
            uint raw = isAddr ? (xreg == 7 ? SP : a[xreg]) : d[xreg];
            int idx = isLong ? (int)raw : (short)(ushort)raw;
            return (uint)(baseAddr + disp + idx);
        }

        private uint ReadEA(in EaLoc loc, int size)
        {
            if(loc.IsImm) return loc.ImmVal & SizeMask(size);
            if(loc.IsReg)
            {
                uint v = loc.IsAddrReg ? (loc.Reg == 7 ? SP : a[loc.Reg]) : d[loc.Reg];
                return v & SizeMask(size);
            }
            return ReadSized(loc.Addr, size);
        }

        private void WriteEA(in EaLoc loc, int size, uint val)
        {
            uint mask = SizeMask(size);
            val &= mask;
            if(loc.IsReg)
            {
                if(loc.IsAddrReg)
                {
                    uint full = (size == 2) ? (uint)(int)(short)(ushort)val : val;
                    if(loc.Reg == 7) SP = full; else a[loc.Reg] = full;
                }
                else
                {
                    d[loc.Reg] = (d[loc.Reg] & ~mask) | val;
                }
                return;
            }
            WriteSized(loc.Addr, size, val);
        }

        private bool EvalCond(int cc)
        {
            switch(cc & 0xF)
            {
                case 0x0: return true;   // T
                case 0x1: return false;  // F
                case 0x2: return !FlagC && !FlagZ; // HI
                case 0x3: return FlagC || FlagZ;   // LS
                case 0x4: return !FlagC;           // CC / HS
                case 0x5: return FlagC;            // CS / LO
                case 0x6: return !FlagZ;           // NE
                case 0x7: return FlagZ;            // EQ
                case 0x8: return !FlagV;           // VC
                case 0x9: return FlagV;            // VS
                case 0xA: return !FlagN;           // PL
                case 0xB: return FlagN;            // MI
                case 0xC: return FlagN == FlagV;   // GE
                case 0xD: return FlagN != FlagV;   // LT
                case 0xE: return !FlagZ && (FlagN == FlagV); // GT
                case 0xF: return FlagZ || (FlagN != FlagV);  // LE
                default: return false;
            }
        }

        // --- ALU Helpers ---
        private uint DoAdd(uint dst, uint src, int size, bool extend = false)
        {
            uint mask = SizeMask(size);
            uint msb = SizeMsb(size);
            dst &= mask; src &= mask;
            ulong x = (extend && FlagX) ? 1UL : 0UL;
            ulong sum = (ulong)dst + (ulong)src + x;
            uint res = (uint)sum & mask;
            bool carry = (sum > mask);
            bool overflow = (((dst ^ res) & (src ^ res) & msb) != 0);
            FlagC = carry;
            FlagX = carry;
            FlagV = overflow;
            if(extend) { if(res != 0) FlagZ = false; } else FlagZ = (res == 0);
            FlagN = (res & msb) != 0;
            return res;
        }

        private uint DoSub(uint dst, uint src, int size, bool extend = false, bool setX = true)
        {
            uint mask = SizeMask(size);
            uint msb = SizeMsb(size);
            dst &= mask; src &= mask;
            ulong x = (extend && FlagX) ? 1UL : 0UL;
            ulong diff = (ulong)dst - (ulong)src - x;
            uint res = (uint)diff & mask;
            bool borrow = ((ulong)dst < (ulong)src + x);
            bool overflow = (((dst ^ src) & (dst ^ res) & msb) != 0);
            FlagC = borrow;
            if(setX) FlagX = borrow;
            FlagV = overflow;
            if(extend) { if(res != 0) FlagZ = false; } else FlagZ = (res == 0);
            FlagN = (res & msb) != 0;
            return res;
        }

        private uint DoLogic(uint res, int size)
        {
            uint mask = SizeMask(size);
            res &= mask;
            FlagV = false; FlagC = false;
            SetFlagsNZ(res, size);
            return res;
        }

        private byte DoAbcd(byte dst, byte src)
        {
            int x = FlagX ? 1 : 0;
            int lo = (dst & 0x0F) + (src & 0x0F) + x;
            int hi = (dst & 0xF0) + (src & 0xF0);
            if(lo > 9) { lo -= 10; hi += 0x10; }
            int res = hi + lo;
            byte rawRes = (byte)res;
            bool cy = false;
            if((res & 0x1F0) > 0x90) { res += 0x60; cy = true; }
            byte bRes = (byte)res;
            FlagC = cy;
            FlagX = cy;
            if(bRes != 0) FlagZ = false;
            FlagN = (bRes & 0x80) != 0;
            FlagV = ((~rawRes & bRes) & 0x80) != 0;
            return bRes;
        }

        private byte DoSbcd(byte dst, byte src)
        {
            int x = FlagX ? 1 : 0;
            int lo = (dst & 0x0F) - (src & 0x0F) - x;
            int hi = (dst & 0xF0) - (src & 0xF0);
            int res = hi + lo;
            if(lo < 0) res -= 6;
            byte rawRes = (byte)res;
            bool cy = res < 0;
            if(cy) res -= 0x60;
            byte bRes = (byte)res;
            FlagC = cy;
            FlagX = cy;
            if(bRes != 0) FlagZ = false;
            FlagN = (bRes & 0x80) != 0;
            FlagV = ((rawRes & ~bRes) & 0x80) != 0;
            return bRes;
        }

        // --- Instruction Execution ---
        private void StepInstruction()
        {
            int pendingLvl = HighestPendingIrq();
            if(pendingLvl > 0 && (pendingLvl == 7 || pendingLvl > IplMask))
            {
                pendingIrqMask &= ~(1 << pendingLvl);
                TakeException(24 + pendingLvl, pendingLvl);
                return;
            }
            if(stopped)
            {
                cycleCount += 4;
                return;
            }

            bool traceOn = (sr & 0x8000) != 0;
            ushort op;
            try
            {
                op = Fetch16();
                lastIr = op;
                executedInstructions++;
                int grp = (op >> 12) & 0xF;
                switch(grp)
                {
                case 0x0: ExecGroup0(op); break;
                case 0x1: ExecMove(op, 1); break;
                case 0x2: ExecMove(op, 4); break;
                case 0x3: ExecMove(op, 2); break;
                case 0x4: ExecGroup4(op); break;
                case 0x5: ExecGroup5(op); break;
                case 0x6: ExecGroup6(op); break;
                case 0x7: // MOVEQ
                {
                    int rx = (op >> 9) & 7;
                    uint val = (uint)(int)(sbyte)(op & 0xFF);
                    d[rx] = val;
                    DoLogic(val, 4);
                    cycleCount += 4;
                    break;
                }
                case 0x8: ExecGroup8(op); break;
                case 0x9: ExecGroup9(op); break;
                case 0xB: ExecGroupB(op); break;
                case 0xC: ExecGroupC(op); break;
                case 0xD: ExecGroupD(op); break;
                case 0xE: ExecGroupE(op); break;
                case 0xA: TakeException(10); break; // Line-A
                case 0xF: TakeException(11); break; // Line-F
                }
                if(traceOn && grp != 0xA && grp != 0xF) TakeException(9);
            }
            catch(AddressErrorException aex)
            {
                TakeAddressError(aex.FaultAddr, aex.IsRead, lastIr);
            }
        }

        private static int DecodeSize2(int bits) => bits == 0 ? 1 : (bits == 1 ? 2 : 4);

        private void ExecMove(ushort op, int size)
        {
            int srcMode = (op >> 3) & 7;
            int srcReg = op & 7;
            int dstReg = (op >> 9) & 7;
            int dstMode = (op >> 6) & 7;

            var srcLoc = ResolveEA(srcMode, srcReg, size, out int c1);
            uint val = ReadEA(srcLoc, size);
            var dstLoc = ResolveEA(dstMode, dstReg, size, out int c2);

            if(dstMode == 1) // MOVEA
            {
                uint full = (size == 2) ? (uint)(int)(short)(ushort)val : val;
                if(dstReg == 7) SP = full; else a[dstReg] = full;
            }
            else
            {
                WriteEA(dstLoc, size, val);
                DoLogic(val, size);
            }
            cycleCount += (ulong)(4 + c1 + c2);
        }

        private void ExecGroup0(ushort op)
        {
            int mode = (op >> 3) & 7;
            int reg = op & 7;
            // Dynamic bit op (Dn, <ea>) or MOVEP
            if((op & 0x0100) != 0)
            {
                if(mode == 1) // MOVEP
                {
                    int dx = (op >> 9) & 7;
                    short disp = (short)Fetch16();
                    uint addr = (uint)((reg == 7 ? SP : a[reg]) + disp);
                    bool toMem = (op & 0x0080) != 0;
                    bool isLong = (op & 0x0040) != 0;
                    if(toMem)
                    {
                        uint v = d[dx];
                        if(isLong) { Write8(addr, (byte)(v >> 24)); Write8(addr + 2, (byte)(v >> 16)); Write8(addr + 4, (byte)(v >> 8)); Write8(addr + 6, (byte)v); }
                        else { Write8(addr, (byte)(v >> 8)); Write8(addr + 2, (byte)v); }
                    }
                    else
                    {
                        if(isLong) d[dx] = ((uint)Read8(addr) << 24) | ((uint)Read8(addr + 2) << 16) | ((uint)Read8(addr + 4) << 8) | Read8(addr + 6);
                        else d[dx] = (d[dx] & 0xFFFF0000u) | ((uint)Read8(addr) << 8) | Read8(addr + 2);
                    }
                    cycleCount += (ulong)(isLong ? 24 : 16);
                    return;
                }
                int bit = (int)(d[(op >> 9) & 7]);
                ExecBitOp(op, bit);
                return;
            }
            int kind = (op >> 9) & 7;
            if(kind == 4) // Static bit op #imm, <ea>
            {
                int bit = Fetch16() & 0xFF;
                ExecBitOp(op, bit);
                return;
            }

            int szBits = (op >> 6) & 3;
            int size = DecodeSize2(szBits);
            uint imm = (size == 4) ? Fetch32() : (size == 2 ? Fetch16() : (uint)(Fetch16() & 0xFF));

            if(mode == 7 && reg == 4) // CCR / SR immediate ops
            {
                if(size == 1)
                {
                    byte ccr = (byte)(sr & 0x1F);
                    if(kind == 0) ccr |= (byte)imm;
                    else if(kind == 1) ccr &= (byte)imm;
                    else if(kind == 5) ccr ^= (byte)imm;
                    sr = (ushort)((sr & 0xFFE0) | (ccr & 0x1F));
                }
                else
                {
                    if(!FlagS) { TakeException(8); return; }
                    if(kind == 0) SetSR((ushort)(sr | imm));
                    else if(kind == 1) SetSR((ushort)(sr & imm));
                    else if(kind == 5) SetSR((ushort)(sr ^ imm));
                }
                cycleCount += 16;
                return;
            }

            var loc = ResolveEA(mode, reg, size, out int c);
            uint dst = ReadEA(loc, size);
            switch(kind)
            {
                case 0: WriteEA(loc, size, DoLogic(dst | imm, size)); break; // ORI
                case 1: WriteEA(loc, size, DoLogic(dst & imm, size)); break; // ANDI
                case 2: WriteEA(loc, size, DoSub(dst, imm, size)); break;    // SUBI
                case 3: WriteEA(loc, size, DoAdd(dst, imm, size)); break;    // ADDI
                case 5: WriteEA(loc, size, DoLogic(dst ^ imm, size)); break; // EORI
                case 6: DoSub(dst, imm, size, false, false); break;          // CMPI
            }
            cycleCount += (ulong)(8 + c);
        }

        private void ExecBitOp(ushort op, int bit)
        {
            int mode = (op >> 3) & 7;
            int reg = op & 7;
            int size = (mode == 0) ? 4 : 1;
            int b = bit & (mode == 0 ? 31 : 7);
            var loc = ResolveEA(mode, reg, size, out int c);
            uint v = ReadEA(loc, size);
            uint mask = 1u << b;
            FlagZ = (v & mask) == 0;
            int sub = (op >> 6) & 3;
            if(sub == 1) WriteEA(loc, size, v ^ mask);      // BCHG
            else if(sub == 2) WriteEA(loc, size, v & ~mask); // BCLR
            else if(sub == 3) WriteEA(loc, size, v | mask);  // BSET
            cycleCount += (ulong)(6 + c);
        }

        private void ExecGroup4(ushort op)
        {
            // Special fixed encodings
            if(op == 0x4AFC) { TakeException(4); return; } // ILLEGAL
            if(op == 0x4E70) { if(!FlagS) { TakeException(8); return; } cycleCount += 132; return; } // RESET
            if(op == 0x4E71) { cycleCount += 4; return; }   // NOP
            if(op == 0x4E72) { ushort imm = Fetch16(); if(!FlagS) { TakeException(8); return; } SetSR(imm); stopped = true; cycleCount += 4; return; } // STOP
            if(op == 0x4E73) { if(!FlagS) { TakeException(8); return; } ushort nsr = Pop16(); pc = Pop32() & 0x00FFFFFFu; SetSR(nsr); cycleCount += 20; return; } // RTE
            if(op == 0x4E75) { pc = Pop32() & 0x00FFFFFFu; cycleCount += 16; return; } // RTS
            if(op == 0x4E76) { if(FlagV) TakeException(7); cycleCount += 4; return; }  // TRAPV
            if(op == 0x4E77) { ushort nsr = Pop16(); pc = Pop32() & 0x00FFFFFFu; sr = (ushort)((sr & 0xFFE0) | (nsr & 0x1F)); cycleCount += 20; return; } // RTR

            if((op & 0xFFF0) == 0x4E40) { TakeException(32 + (op & 0xF)); return; } // TRAP #n
            if((op & 0xFFF8) == 0x4E50) // LINK
            {
                int r = op & 7;
                short disp = (short)Fetch16();
                uint curA = (r == 7 ? SP : a[r]);
                Push32(curA);
                if(r == 7) SP = SP; else a[r] = SP;
                SP = (uint)(SP + disp);
                cycleCount += 16;
                return;
            }
            if((op & 0xFFF8) == 0x4E58) // UNLK
            {
                int r = op & 7;
                SP = (r == 7 ? SP : a[r]);
                uint val = Pop32();
                if(r == 7) SP = val; else a[r] = val;
                cycleCount += 12;
                return;
            }
            if((op & 0xFFF0) == 0x4E60) // MOVE USP
            {
                if(!FlagS) { TakeException(8); return; }
                int r = op & 7;
                if((op & 0x0008) != 0) a[r] = usp; else usp = a[r];
                cycleCount += 4;
                return;
            }

            int mode = (op >> 3) & 7;
            int reg = op & 7;
            if((op & 0xFFC0) == 0x4E80) // JSR
            {
                var loc = ResolveEA(mode, reg, 4, out int c);
                Push32(pc);
                pc = loc.Addr & 0x00FFFFFFu;
                cycleCount += (ulong)(12 + c);
                return;
            }
            if((op & 0xFFC0) == 0x4EC0) // JMP
            {
                var loc = ResolveEA(mode, reg, 4, out int c);
                pc = loc.Addr & 0x00FFFFFFu;
                cycleCount += (ulong)(8 + c);
                return;
            }
            if((op & 0xF1C0) == 0x4180) // CHK.W
            {
                int dst = (op >> 9) & 7;
                var loc = ResolveEA(mode, reg, 2, out int c);
                short bound = (short)(ushort)ReadEA(loc, 2);
                short val = (short)(ushort)d[dst];
                FlagZ = (val == 0);
                FlagV = false;
                FlagC = false;
                cycleCount += (ulong)(10 + c);
                if(val < 0) { FlagN = true; cycleCount += 30; TakeException(6); }
                else if(val > bound) { FlagN = false; cycleCount += 30; TakeException(6); }
                return;
            }
            if((op & 0xFFC0) == 0x4800) // NBCD
            {
                var loc = ResolveEA(mode, reg, 1, out int c);
                byte res = DoSbcd(0, (byte)ReadEA(loc, 1));
                WriteEA(loc, 1, res);
                cycleCount += (ulong)(6 + c);
                return;
            }
            if((op & 0xF1C0) == 0x41C0) // LEA
            {
                int dst = (op >> 9) & 7;
                var loc = ResolveEA(mode, reg, 4, out int c);
                if(dst == 7) SP = loc.Addr; else a[dst] = loc.Addr;
                cycleCount += (ulong)(4 + c);
                return;
            }
            if((op & 0xFFF8) == 0x4840) // SWAP
            {
                uint v = d[reg];
                uint res = (v >> 16) | (v << 16);
                d[reg] = res;
                DoLogic(res, 4);
                cycleCount += 4;
                return;
            }
            if((op & 0xFFB8) == 0x4880 && mode == 0) // EXT.W / EXT.L
            {
                if((op & 0x0040) != 0) { d[reg] = (uint)(int)(short)(ushort)d[reg]; DoLogic(d[reg], 4); }
                else { ushort w = (ushort)(short)(sbyte)(byte)d[reg]; d[reg] = (d[reg] & 0xFFFF0000u) | w; DoLogic(w, 2); }
                cycleCount += 4;
                return;
            }
            if((op & 0xFFC0) == 0x4840) // PEA
            {
                var loc = ResolveEA(mode, reg, 4, out int c);
                Push32(loc.Addr);
                cycleCount += (ulong)(10 + c);
                return;
            }
            if((op & 0xFB80) == 0x4880) // MOVEM
            {
                ExecMovem(op);
                return;
            }
            if((op & 0xFFC0) == 0x46C0) // MOVE to SR
            {
                if(!FlagS) { TakeException(8); return; }
                var loc = ResolveEA(mode, reg, 2, out int c);
                SetSR((ushort)ReadEA(loc, 2));
                cycleCount += (ulong)(12 + c);
                return;
            }
            if((op & 0xFFC0) == 0x40C0) // MOVE from SR
            {
                var loc = ResolveEA(mode, reg, 2, out int c);
                WriteEA(loc, 2, sr);
                cycleCount += (ulong)(6 + c);
                return;
            }
            if((op & 0xFFC0) == 0x44C0) // MOVE to CCR
            {
                var loc = ResolveEA(mode, reg, 2, out int c);
                ushort v = (ushort)ReadEA(loc, 2);
                sr = (ushort)((sr & 0xFFE0) | (v & 0x1F));
                cycleCount += (ulong)(12 + c);
                return;
            }

            int szBits = (op >> 6) & 3;
            int size = DecodeSize2(szBits);
            int sub = (op >> 8) & 0xF;
            if(sub == 0x2) // CLR
            {
                var loc = ResolveEA(mode, reg, size, out int c);
                WriteEA(loc, size, 0);
                FlagN = false; FlagV = false; FlagC = false; FlagZ = true;
                cycleCount += (ulong)(4 + c);
            }
            else if(sub == 0x4) // NEG
            {
                var loc = ResolveEA(mode, reg, size, out int c);
                uint v = ReadEA(loc, size);
                WriteEA(loc, size, DoSub(0, v, size));
                cycleCount += (ulong)(4 + c);
            }
            else if(sub == 0x0) // NEGX
            {
                var loc = ResolveEA(mode, reg, size, out int c);
                uint v = ReadEA(loc, size);
                WriteEA(loc, size, DoSub(0, v, size, extend: true));
                cycleCount += (ulong)(4 + c);
            }
            else if(sub == 0x6) // NOT
            {
                var loc = ResolveEA(mode, reg, size, out int c);
                uint v = ReadEA(loc, size);
                WriteEA(loc, size, DoLogic(~v, size));
                cycleCount += (ulong)(4 + c);
            }
            else if(sub == 0xA) // TST
            {
                if(szBits == 3) // TAS
                {
                    var loc = ResolveEA(mode, reg, 1, out int c);
                    byte v = (byte)ReadEA(loc, 1);
                    DoLogic(v, 1);
                    if(!DisableTasMemoryWrite || loc.IsReg) WriteEA(loc, 1, (uint)(v | 0x80));
                    cycleCount += (ulong)(10 + c);
                }
                else
                {
                    var loc = ResolveEA(mode, reg, size, out int c);
                    DoLogic(ReadEA(loc, size), size);
                    cycleCount += (ulong)(4 + c);
                }
            }
            else
            {
                cycleCount += 4;
            }
        }

        private void ExecMovem(ushort op)
        {
            bool memToReg = (op & 0x0400) != 0;
            int size = (op & 0x0040) != 0 ? 4 : 2;
            int mode = (op >> 3) & 7;
            int reg = op & 7;
            ushort mask = Fetch16();
            int count = 0;

            if(!memToReg && mode == 4) // -(An)
            {
                uint cur = (reg == 7 ? SP : a[reg]);
                for(int i = 0; i < 16; i++)
                {
                    if((mask & (1 << i)) == 0) continue;
                    int r = 15 - i;
                    cur -= (uint)size;
                    uint val = (r >= 8) ? (r == 15 ? SP : a[r - 8]) : d[r];
                    WriteSized(cur, size, val);
                    count++;
                }
                if(reg == 7) SP = cur; else a[reg] = cur;
            }
            else if(memToReg && mode == 3) // (An)+
            {
                uint cur = (reg == 7 ? SP : a[reg]);
                for(int i = 0; i < 16; i++)
                {
                    if((mask & (1 << i)) == 0) continue;
                    uint val = (size == 2) ? (uint)(int)(short)(ushort)Read16(cur) : Read32(cur);
                    cur += (uint)size;
                    if(i < 8) d[i] = val;
                    else if(i == 15) SP = val;
                    else a[i - 8] = val;
                    count++;
                }
                if(reg == 7) SP = cur; else a[reg] = cur;
            }
            else
            {
                var loc = ResolveEA(mode, reg, size, out _);
                uint addr = loc.Addr;
                for(int i = 0; i < 16; i++)
                {
                    if((mask & (1 << i)) == 0) continue;
                    if(memToReg)
                    {
                        uint val = (size == 2) ? (uint)(int)(short)(ushort)Read16(addr) : Read32(addr);
                        if(i < 8) d[i] = val;
                        else if(i == 15) SP = val;
                        else a[i - 8] = val;
                    }
                    else
                    {
                        uint val = (i >= 8) ? (i == 15 ? SP : a[i - 8]) : d[i];
                        WriteSized(addr, size, val);
                    }
                    addr += (uint)size;
                    count++;
                }
            }
            cycleCount += (ulong)(8 + count * (size == 4 ? 8 : 4));
        }

        private void ExecGroup5(ushort op)
        {
            int mode = (op >> 3) & 7;
            int reg = op & 7;
            if((op & 0x00C0) == 0x00C0)
            {
                int cc = (op >> 8) & 0xF;
                if(mode == 1) // DBcc
                {
                    uint basePc = pc;
                    short disp = (short)Fetch16();
                    if(!EvalCond(cc))
                    {
                        short cnt = (short)((ushort)d[reg] - 1);
                        d[reg] = (d[reg] & 0xFFFF0000u) | (ushort)cnt;
                        if(cnt != -1) { pc = (uint)(basePc + disp) & 0x00FFFFFFu; cycleCount += 10; return; }
                        cycleCount += 14; return;
                    }
                    cycleCount += 12;
                    return;
                }
                // Scc
                var loc = ResolveEA(mode, reg, 1, out int c);
                WriteEA(loc, 1, EvalCond(cc) ? 0xFFu : 0x00u);
                cycleCount += (ulong)(4 + c);
                return;
            }
            // ADDQ / SUBQ
            int size = DecodeSize2((op >> 6) & 3);
            uint q = (uint)((op >> 9) & 7);
            if(q == 0) q = 8;
            bool isSub = (op & 0x0100) != 0;
            var ea = ResolveEA(mode, reg, size, out int c2);
            if(mode == 1) // An (no flags)
            {
                uint cur = (reg == 7 ? SP : a[reg]);
                uint nv = isSub ? (cur - q) : (cur + q);
                if(reg == 7) SP = nv; else a[reg] = nv;
            }
            else
            {
                uint dst = ReadEA(ea, size);
                WriteEA(ea, size, isSub ? DoSub(dst, q, size) : DoAdd(dst, q, size));
            }
            cycleCount += (ulong)(4 + c2);
        }

        private void ExecGroup6(ushort op)
        {
            int cc = (op >> 8) & 0xF;
            uint basePc = pc;
            sbyte disp8 = (sbyte)(op & 0xFF);
            int disp = (disp8 == 0) ? (short)Fetch16() : disp8;
            if(cc == 0x1) // BSR
            {
                Push32(pc);
                pc = (uint)(basePc + disp) & 0x00FFFFFFu;
                cycleCount += 18;
                return;
            }
            if(cc == 0x0 || EvalCond(cc))
            {
                pc = (uint)(basePc + disp) & 0x00FFFFFFu;
                cycleCount += 10;
            }
            else
            {
                cycleCount += (disp8 == 0 ? 12UL : 8UL);
            }
        }

        private void ExecGroup8(ushort op)
        {
            int rx = (op >> 9) & 7;
            int opmode = (op >> 6) & 7;
            int mode = (op >> 3) & 7;
            int reg = op & 7;

            if(opmode == 3) // DIVU
            {
                var loc = ResolveEA(mode, reg, 2, out int c);
                ushort div = (ushort)ReadEA(loc, 2);
                if(div == 0) { TakeException(5); return; }
                uint q = d[rx] / div;
                uint r = d[rx] % div;
                FlagC = false;
                if(q > 0xFFFF) { FlagV = true; }
                else { FlagV = false; d[rx] = (r << 16) | (q & 0xFFFF); SetFlagsNZ(q, 2); }
                cycleCount += (ulong)(120 + c);
                return;
            }
            if(opmode == 7) // DIVS
            {
                var loc = ResolveEA(mode, reg, 2, out int c);
                short div = (short)(ushort)ReadEA(loc, 2);
                if(div == 0) { TakeException(5); return; }
                long num = (int)d[rx];
                long q = num / div;
                long r = num % div;
                FlagC = false;
                if(q < -32768 || q > 32767) { FlagV = true; }
                else { FlagV = false; d[rx] = (((uint)(ushort)r) << 16) | (ushort)q; SetFlagsNZ((uint)q, 2); }
                cycleCount += (ulong)(140 + c);
                return;
            }
            if((op & 0x01F0) == 0x0100) // SBCD
            {
                if((op & 0x0008) == 0)
                {
                    byte res = DoSbcd((byte)d[rx], (byte)d[reg]);
                    d[rx] = (d[rx] & 0xFFFFFF00u) | res;
                    cycleCount += 6;
                }
                else
                {
                    uint bcdSrcStep = (reg == 7) ? 2u : 1u;
                    uint bcdDstStep = (rx == 7) ? 2u : 1u;
                    uint sA = (reg == 7 ? SP : a[reg]) - bcdSrcStep; if(reg == 7) SP = sA; else a[reg] = sA;
                    uint dA = (rx == 7 ? SP : a[rx]) - bcdDstStep; if(rx == 7) SP = dA; else a[rx] = dA;
                    Write8(dA, DoSbcd(Read8(dA), Read8(sA)));
                    cycleCount += 18;
                }
                return;
            }
            int size = DecodeSize2(opmode & 3);
            var ea = ResolveEA(mode, reg, size, out int c2);
            if(opmode < 3)
            {
                uint res = DoLogic(d[rx] | ReadEA(ea, size), size);
                d[rx] = (d[rx] & ~SizeMask(size)) | res;
            }
            else
            {
                WriteEA(ea, size, DoLogic(ReadEA(ea, size) | d[rx], size));
            }
            cycleCount += (ulong)(4 + c2);
        }

        private void ExecGroup9(ushort op) // SUB / SUBA / SUBX
        {
            int rx = (op >> 9) & 7;
            int opmode = (op >> 6) & 7;
            int mode = (op >> 3) & 7;
            int reg = op & 7;
            if(opmode == 3 || opmode == 7) // SUBA
            {
                int size = (opmode == 3) ? 2 : 4;
                var ea = ResolveEA(mode, reg, size, out int c);
                int src = SignExtend(ReadEA(ea, size), size);
                uint nv = (uint)((rx == 7 ? SP : a[rx]) - src);
                if(rx == 7) SP = nv; else a[rx] = nv;
                cycleCount += (ulong)(6 + c);
                return;
            }
            if((op & 0x0130) == 0x0100 && mode <= 1) // SUBX
            {
                int size = DecodeSize2((op >> 6) & 3);
                if(mode == 0)
                {
                    uint res = DoSub(d[rx], d[reg], size, extend: true);
                    d[rx] = (d[rx] & ~SizeMask(size)) | res;
                }
                else
                {
                    uint step = (rx == 7 && size == 1) ? 2u : (uint)size;
                    uint sStep = (reg == 7 && size == 1) ? 2u : (uint)size;
                    uint srcA = (reg == 7 ? SP : a[reg]) - sStep;
                    if(reg == 7) SP = srcA; else a[reg] = srcA;
                    uint dstA = (rx == 7 ? SP : a[rx]) - step;
                    if(rx == 7) SP = dstA; else a[rx] = dstA;
                    WriteSized(dstA, size, DoSub(ReadSized(dstA, size), ReadSized(srcA, size), size, extend: true));
                }
                cycleCount += (ulong)(mode == 1 ? 18 : 4);
                return;
            }
            if(opmode >= 4 && opmode <= 6 && mode == 1) // CMPM (Ay)+, (Ax)+
            {
                if((op & 0x01F0) == 0x0100) // SBCD
            {
                if((op & 0x0008) == 0)
                {
                    byte res = DoSbcd((byte)d[rx], (byte)d[reg]);
                    d[rx] = (d[rx] & 0xFFFFFF00u) | res;
                    cycleCount += 6;
                }
                else
                {
                    uint bcdSrcStep = (reg == 7) ? 2u : 1u;
                    uint bcdDstStep = (rx == 7) ? 2u : 1u;
                    uint sA = (reg == 7 ? SP : a[reg]) - bcdSrcStep; if(reg == 7) SP = sA; else a[reg] = sA;
                    uint dA = (rx == 7 ? SP : a[rx]) - bcdDstStep; if(rx == 7) SP = dA; else a[rx] = dA;
                    Write8(dA, DoSbcd(Read8(dA), Read8(sA)));
                    cycleCount += 18;
                }
                return;
            }
            int size = DecodeSize2(opmode & 3);
                uint sStep = (reg == 7 && size == 1) ? 2u : (uint)size;
                uint dStep = (rx == 7 && size == 1) ? 2u : (uint)size;
                uint srcA = (reg == 7 ? SP : a[reg]);
                uint dstA = (rx == 7 ? SP : a[rx]);
                if(reg == 7) SP = srcA + sStep; else a[reg] = srcA + sStep;
                if(rx == 7) SP = dstA + dStep; else a[rx] = dstA + dStep;
                DoSub(ReadSized(dstA, size), ReadSized(srcA, size), size, false, false);
                cycleCount += (ulong)(size == 4 ? 20 : 12);
                return;
            }
            int sz = DecodeSize2(opmode & 3);
            var loc = ResolveEA(mode, reg, sz, out int c2);
            if(opmode < 3)
            {
                uint res = DoSub(d[rx], ReadEA(loc, sz), sz);
                d[rx] = (d[rx] & ~SizeMask(sz)) | res;
            }
            else
            {
                WriteEA(loc, sz, DoSub(ReadEA(loc, sz), d[rx], sz));
            }
            cycleCount += (ulong)(4 + c2);
        }

        private void ExecGroupB(ushort op) // CMP / CMPA / EOR
        {
            int rx = (op >> 9) & 7;
            int opmode = (op >> 6) & 7;
            int mode = (op >> 3) & 7;
            int reg = op & 7;
            if(opmode == 3 || opmode == 7) // CMPA
            {
                int size = (opmode == 3) ? 2 : 4;
                var ea = ResolveEA(mode, reg, size, out int c);
                uint src = (uint)SignExtend(ReadEA(ea, size), size);
                DoSub(rx == 7 ? SP : a[rx], src, 4, false, false);
                cycleCount += (ulong)(6 + c);
                return;
            }
            if(opmode >= 4 && opmode <= 6 && mode == 1) // CMPM (Ay)+, (Ax)+
            {
                if((op & 0x01F0) == 0x0100) // SBCD
            {
                if((op & 0x0008) == 0)
                {
                    byte res = DoSbcd((byte)d[rx], (byte)d[reg]);
                    d[rx] = (d[rx] & 0xFFFFFF00u) | res;
                    cycleCount += 6;
                }
                else
                {
                    uint bcdSrcStep = (reg == 7) ? 2u : 1u;
                    uint bcdDstStep = (rx == 7) ? 2u : 1u;
                    uint sA = (reg == 7 ? SP : a[reg]) - bcdSrcStep; if(reg == 7) SP = sA; else a[reg] = sA;
                    uint dA = (rx == 7 ? SP : a[rx]) - bcdDstStep; if(rx == 7) SP = dA; else a[rx] = dA;
                    Write8(dA, DoSbcd(Read8(dA), Read8(sA)));
                    cycleCount += 18;
                }
                return;
            }
            int size = DecodeSize2(opmode & 3);
                uint sStep = (reg == 7 && size == 1) ? 2u : (uint)size;
                uint dStep = (rx == 7 && size == 1) ? 2u : (uint)size;
                uint srcA = (reg == 7 ? SP : a[reg]);
                uint dstA = (rx == 7 ? SP : a[rx]);
                if(reg == 7) SP = srcA + sStep; else a[reg] = srcA + sStep;
                if(rx == 7) SP = dstA + dStep; else a[rx] = dstA + dStep;
                DoSub(ReadSized(dstA, size), ReadSized(srcA, size), size, false, false);
                cycleCount += (ulong)(size == 4 ? 20 : 12);
                return;
            }
            int sz = DecodeSize2(opmode & 3);
            var loc = ResolveEA(mode, reg, sz, out int c2);
            if(opmode < 3) // CMP
            {
                DoSub(d[rx], ReadEA(loc, sz), sz, false, false);
            }
            else // EOR
            {
                WriteEA(loc, sz, DoLogic(ReadEA(loc, sz) ^ d[rx], sz));
            }
            cycleCount += (ulong)(4 + c2);
        }

        private void ExecGroupC(ushort op) // AND / MULU / MULS / EXG
        {
            int rx = (op >> 9) & 7;
            int opmode = (op >> 6) & 7;
            int mode = (op >> 3) & 7;
            int reg = op & 7;
            if(opmode == 3) // MULU
            {
                var ea = ResolveEA(mode, reg, 2, out int c);
                uint res = (uint)((ushort)d[rx]) * (uint)((ushort)ReadEA(ea, 2));
                d[rx] = res;
                DoLogic(res, 4);
                cycleCount += (ulong)(70 + c);
                return;
            }
            if(opmode == 7) // MULS
            {
                var ea = ResolveEA(mode, reg, 2, out int c);
                uint res = (uint)((short)(ushort)d[rx] * (short)(ushort)ReadEA(ea, 2));
                d[rx] = res;
                DoLogic(res, 4);
                cycleCount += (ulong)(70 + c);
                return;
            }
            if((op & 0x01F0) == 0x0100) // ABCD
            {
                if((op & 0x0008) == 0)
                {
                    byte res = DoAbcd((byte)d[rx], (byte)d[reg]);
                    d[rx] = (d[rx] & 0xFFFFFF00u) | res;
                    cycleCount += 6;
                }
                else
                {
                    uint bcdSrcStep = (reg == 7) ? 2u : 1u;
                    uint bcdDstStep = (rx == 7) ? 2u : 1u;
                    uint sA = (reg == 7 ? SP : a[reg]) - bcdSrcStep; if(reg == 7) SP = sA; else a[reg] = sA;
                    byte sVal = Read8(sA);
                    uint dA = (rx == 7 ? SP : a[rx]) - bcdDstStep; if(rx == 7) SP = dA; else a[rx] = dA;
                    byte dVal = Read8(dA);
                    Write8(dA, DoAbcd(dVal, sVal));
                    cycleCount += 18;
                }
                return;
            }
            if((op & 0x01F8) == 0x0140) { (d[rx], d[reg]) = (d[reg], d[rx]); cycleCount += 6; return; }
            if((op & 0x01F8) == 0x0148) { uint t = (rx == 7 ? SP : a[rx]); uint u = (reg == 7 ? SP : a[reg]); if(rx == 7) SP = u; else a[rx] = u; if(reg == 7) SP = t; else a[reg] = t; cycleCount += 6; return; }
            if((op & 0x01F8) == 0x0188) { uint t = d[rx]; d[rx] = (reg == 7 ? SP : a[reg]); if(reg == 7) SP = t; else a[reg] = t; cycleCount += 6; return; }

            if(opmode >= 4 && opmode <= 6 && mode == 1) // CMPM (Ay)+, (Ax)+
            {
                if((op & 0x01F0) == 0x0100) // SBCD
            {
                if((op & 0x0008) == 0)
                {
                    byte res = DoSbcd((byte)d[rx], (byte)d[reg]);
                    d[rx] = (d[rx] & 0xFFFFFF00u) | res;
                    cycleCount += 6;
                }
                else
                {
                    uint bcdSrcStep = (reg == 7) ? 2u : 1u;
                    uint bcdDstStep = (rx == 7) ? 2u : 1u;
                    uint sA = (reg == 7 ? SP : a[reg]) - bcdSrcStep; if(reg == 7) SP = sA; else a[reg] = sA;
                    uint dA = (rx == 7 ? SP : a[rx]) - bcdDstStep; if(rx == 7) SP = dA; else a[rx] = dA;
                    Write8(dA, DoSbcd(Read8(dA), Read8(sA)));
                    cycleCount += 18;
                }
                return;
            }
            int size = DecodeSize2(opmode & 3);
                uint sStep = (reg == 7 && size == 1) ? 2u : (uint)size;
                uint dStep = (rx == 7 && size == 1) ? 2u : (uint)size;
                uint srcA = (reg == 7 ? SP : a[reg]);
                uint dstA = (rx == 7 ? SP : a[rx]);
                if(reg == 7) SP = srcA + sStep; else a[reg] = srcA + sStep;
                if(rx == 7) SP = dstA + dStep; else a[rx] = dstA + dStep;
                DoSub(ReadSized(dstA, size), ReadSized(srcA, size), size, false, false);
                cycleCount += (ulong)(size == 4 ? 20 : 12);
                return;
            }
            int sz = DecodeSize2(opmode & 3);
            var loc = ResolveEA(mode, reg, sz, out int c2);
            if(opmode < 3)
            {
                uint res = DoLogic(d[rx] & ReadEA(loc, sz), sz);
                d[rx] = (d[rx] & ~SizeMask(sz)) | res;
            }
            else
            {
                WriteEA(loc, sz, DoLogic(ReadEA(loc, sz) & d[rx], sz));
            }
            cycleCount += (ulong)(4 + c2);
        }

        private void ExecGroupD(ushort op) // ADD / ADDA / ADDX
        {
            int rx = (op >> 9) & 7;
            int opmode = (op >> 6) & 7;
            int mode = (op >> 3) & 7;
            int reg = op & 7;
            if(opmode == 3 || opmode == 7) // ADDA
            {
                int size = (opmode == 3) ? 2 : 4;
                var ea = ResolveEA(mode, reg, size, out int c);
                int src = SignExtend(ReadEA(ea, size), size);
                uint nv = (uint)((rx == 7 ? SP : a[rx]) + src);
                if(rx == 7) SP = nv; else a[rx] = nv;
                cycleCount += (ulong)(6 + c);
                return;
            }
            if((op & 0x0130) == 0x0100 && mode <= 1) // ADDX
            {
                int size = DecodeSize2((op >> 6) & 3);
                if(mode == 0)
                {
                    uint res = DoAdd(d[rx], d[reg], size, extend: true);
                    d[rx] = (d[rx] & ~SizeMask(size)) | res;
                }
                else
                {
                    uint step = (rx == 7 && size == 1) ? 2u : (uint)size;
                    uint sStep = (reg == 7 && size == 1) ? 2u : (uint)size;
                    uint srcA = (reg == 7 ? SP : a[reg]) - sStep;
                    if(reg == 7) SP = srcA; else a[reg] = srcA;
                    uint dstA = (rx == 7 ? SP : a[rx]) - step;
                    if(rx == 7) SP = dstA; else a[rx] = dstA;
                    WriteSized(dstA, size, DoAdd(ReadSized(dstA, size), ReadSized(srcA, size), size, extend: true));
                }
                cycleCount += (ulong)(mode == 1 ? 18 : 4);
                return;
            }
            if(opmode >= 4 && opmode <= 6 && mode == 1) // CMPM (Ay)+, (Ax)+
            {
                if((op & 0x01F0) == 0x0100) // SBCD
            {
                if((op & 0x0008) == 0)
                {
                    byte res = DoSbcd((byte)d[rx], (byte)d[reg]);
                    d[rx] = (d[rx] & 0xFFFFFF00u) | res;
                    cycleCount += 6;
                }
                else
                {
                    uint bcdSrcStep = (reg == 7) ? 2u : 1u;
                    uint bcdDstStep = (rx == 7) ? 2u : 1u;
                    uint sA = (reg == 7 ? SP : a[reg]) - bcdSrcStep; if(reg == 7) SP = sA; else a[reg] = sA;
                    uint dA = (rx == 7 ? SP : a[rx]) - bcdDstStep; if(rx == 7) SP = dA; else a[rx] = dA;
                    Write8(dA, DoSbcd(Read8(dA), Read8(sA)));
                    cycleCount += 18;
                }
                return;
            }
            int size = DecodeSize2(opmode & 3);
                uint sStep = (reg == 7 && size == 1) ? 2u : (uint)size;
                uint dStep = (rx == 7 && size == 1) ? 2u : (uint)size;
                uint srcA = (reg == 7 ? SP : a[reg]);
                uint dstA = (rx == 7 ? SP : a[rx]);
                if(reg == 7) SP = srcA + sStep; else a[reg] = srcA + sStep;
                if(rx == 7) SP = dstA + dStep; else a[rx] = dstA + dStep;
                DoSub(ReadSized(dstA, size), ReadSized(srcA, size), size, false, false);
                cycleCount += (ulong)(size == 4 ? 20 : 12);
                return;
            }
            int sz = DecodeSize2(opmode & 3);
            var loc = ResolveEA(mode, reg, sz, out int c2);
            if(opmode < 3)
            {
                uint res = DoAdd(d[rx], ReadEA(loc, sz), sz);
                d[rx] = (d[rx] & ~SizeMask(sz)) | res;
            }
            else
            {
                WriteEA(loc, sz, DoAdd(ReadEA(loc, sz), d[rx], sz));
            }
            cycleCount += (ulong)(4 + c2);
        }

        private void ExecGroupE(ushort op) // Shifts & Rotates
        {
            int szBits = (op >> 6) & 3;
            bool left = (op & 0x0100) != 0;
            if(szBits == 3) // Memory shift by 1
            {
                int kind = (op >> 9) & 3;
                var ea = ResolveEA((op >> 3) & 7, op & 7, 2, out int c);
                uint v = ReadEA(ea, 2);
                v = ShiftVal(v, 2, 1, kind, left);
                WriteEA(ea, 2, v);
                cycleCount += (ulong)(8 + c);
                return;
            }
            int size = DecodeSize2(szBits);
            int kindR = (op >> 3) & 3;
            int reg = op & 7;
            bool regCount = (op & 0x0020) != 0;
            int cnt = regCount ? (int)(d[(op >> 9) & 7] & 63) : (((op >> 9) & 7) == 0 ? 8 : ((op >> 9) & 7));
            uint val = d[reg] & SizeMask(size);
            uint res = ShiftVal(val, size, cnt, kindR, left);
            d[reg] = (d[reg] & ~SizeMask(size)) | res;
            cycleCount += (ulong)(6 + 2 * cnt);
        }

        private uint ShiftVal(uint v, int size, int cnt, int kind, bool left)
        {
            uint mask = SizeMask(size);
            uint msb = SizeMsb(size);
            int bits = size * 8;
            v &= mask;
            if(cnt == 0)
            {
                FlagC = (kind == 2) ? FlagX : false;
                FlagV = false;
                SetFlagsNZ(v, size);
                return v;
            }
            bool lastOut = false;
            bool vFlag = false;
            for(int i = 0; i < cnt; i++)
            {
                if(left)
                {
                    lastOut = (v & msb) != 0;
                    uint next = (v << 1) & mask;
                    if(kind == 2) next |= FlagX ? 1u : 0u; // ROXL
                    else if(kind == 3) next |= lastOut ? 1u : 0u; // ROL
                    if(kind == 0 && ((v ^ next) & msb) != 0) vFlag = true;
                    if(kind == 2) FlagX = lastOut;
                    v = next;
                }
                else
                {
                    lastOut = (v & 1u) != 0;
                    uint next = v >> 1;
                    if(kind == 0 && (v & msb) != 0) next |= msb; // ASR
                    else if(kind == 2 && FlagX) next |= msb;     // ROXR
                    else if(kind == 3 && lastOut) next |= msb;   // ROR
                    if(kind == 2) FlagX = lastOut;
                    v = next;
                }
            }
            FlagC = lastOut;
            if(kind <= 1) FlagX = lastOut;
            FlagV = vFlag;
            SetFlagsNZ(v, size);
            return v & mask;
        }

        private readonly uint[] d = new uint[8];
        private readonly uint[] a = new uint[8];
        private uint usp;
        private uint ssp;
        private ushort sr;
        private uint pc;
        private int pendingIrqMask;
        private bool stopped;
        private bool halted;
        private bool resetLoaded;
        private ulong executedInstructions;
        private ulong cycleCount;
        private ulong cycleBudgetDebt;
    }
}
