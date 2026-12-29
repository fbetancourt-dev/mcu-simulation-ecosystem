using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Utilities;
using ELFSharp.ELF;

namespace Antmicro.Renode.Peripherals.CPU
{
    /// <summary>
    /// Direct fast-path 24-bit little-endian bus interface for WDC 65C816 systems (e.g. Super Nintendo / Ricoh 5A22).
    /// </summary>
    public interface ISnesBus
    {
        byte Read8(uint addr24);
        void Write8(uint addr24, byte value);
        void TickCycles(int masterCycles);
        bool IsHaltedForDma { get; }
    }

    /// <summary>
    /// WDC 65C816 (8/16-bit) CPU core model for Renode (Ricoh 5A22 compatible).
    /// Implements 24-bit segmented addressing (PBR:PC, DBR, Direct Page D),
    /// Emulation (6502) and Native (16-bit M/X) modes, all 256 opcodes including
    /// MVN/MVP block moves, stack-relative, 24-bit long addressing, BCD arithmetic,
    /// WAI/STP, and Native/Emulation NMI/IRQ/BRK/COP/RESET vectors.
    /// </summary>
    public class Wdc65816 : BaseCPU, IGPIOReceiver
    {
        public Wdc65816(IMachine machine, uint id = 0, string cpuType = "wdc65816")
            : base(id, cpuType, machine, Endianess.LittleEndian)
        {
            PerformanceInMips = 8; // High-throughput Renode grant; SnesMemoryMap paces VBlank at 60.0988 Hz
            ResetRegisters();
        }

        public override string Architecture => "65c816";
        public override ulong ExecutedInstructions => executedInstructions;
        public ulong CycleCount => cycleCount;
        public ISnesBus DirectBus { get; set; }

        // Status flags (P register)
        private const byte FlagC = 0x01;
        private const byte FlagZ = 0x02;
        private const byte FlagI = 0x04;
        private const byte FlagD = 0x08;
        private const byte FlagX = 0x10; // Index 8-bit (or Break in emulation)
        private const byte FlagM = 0x20; // Accumulator 8-bit (or Unused=1 in emulation)
        private const byte FlagV = 0x40;
        private const byte FlagN = 0x80;

        private ushort a;   // Full 16-bit C (B:A)
        private ushort x;   // 16-bit X
        private ushort y;   // 16-bit Y
        private ushort sp;  // 16-bit Stack Pointer
        private ushort d;   // 16-bit Direct Page
        private byte dbr;   // Data Bank Register
        private byte pbr;   // Program Bank Register
        private ushort pc;  // 16-bit Program Counter
        private byte p;     // Processor Status
        private bool emu;   // Emulation mode (E flag)
        private bool waiting;
        private bool stopped;
        private bool resetLoaded;

        private volatile bool nmiPending;
        private volatile bool irqLine;
        private ulong executedInstructions;
        private ulong cycleCount;
        private long cycleBudgetDebt;

        public override RegisterValue PC
        {
            get => ((uint)pbr << 16) | pc;
            set
            {
                uint v = (uint)value;
                pbr = (byte)((v >> 16) & 0xFF);
                pc = (ushort)(v & 0xFFFF);
            }
        }

        public ushort A { get => a; set => a = value; }
        public ushort X { get => x; set => x = emu || (p & FlagX) != 0 ? (ushort)(value & 0xFF) : value; }
        public ushort Y { get => y; set => y = emu || (p & FlagX) != 0 ? (ushort)(value & 0xFF) : value; }
        public ushort SP { get => sp; set => sp = value; }
        public ushort D { get => d; set => d = value; }
        public byte DBR { get => dbr; set => dbr = value; }
        public byte PBR { get => pbr; set => pbr = value; }
        public byte P { get => p; set => SetP(value); }
        public bool E { get => emu; }

        private bool Is8BitM => emu || (p & FlagM) != 0;
        private bool Is8BitX => emu || (p & FlagX) != 0;

        private void ResetRegisters()
        {
            a = 0;
            x = 0;
            y = 0;
            sp = 0x01FF;
            d = 0;
            dbr = 0;
            pbr = 0;
            pc = 0;
            emu = true;
            p = FlagM | FlagX | FlagI;
            waiting = false;
            stopped = false;
            nmiPending = false;
            irqLine = false;
            resetLoaded = false;
            cycleBudgetDebt = 0;
        }

        public override void Reset()
        {
            base.Reset();
            ResetRegisters();
            executedInstructions = 0;
            cycleCount = 0;
        }

        public void SoftReset()
        {
            ResetRegisters();
        }

        public void TriggerNmi() => nmiPending = true;
        public void SetIrq(bool active) => irqLine = active;

        public void OnGPIO(int number, bool value)
        {
            if(number == 0 && value) nmiPending = true;
            else if(number == 1) irqLine = value;
        }

        public override ExecutionResult ExecuteInstructions(ulong numberOfInstructionsToExecute, out ulong numberOfExecutedInstructions)
        {
            numberOfExecutedInstructions = 0;
            if(DirectBus == null)
            {
                return ExecutionResult.WaitingForInterrupt;
            }

            DirectBus.TickCycles(0);
            ulong target = numberOfInstructionsToExecute;

            while(numberOfExecutedInstructions < target)
            {
                if(!resetLoaded)
                {
                    pbr = 0;
                    pc = Read16Bus(0x00FFFC);
                    resetLoaded = true;
                }

                if(stopped)
                {
                    DirectBus.TickCycles(48);
                    numberOfExecutedInstructions++;
                    continue;
                }

                if(nmiPending)
                {
                    nmiPending = false;
                    waiting = false;
                    ServiceInterrupt(isNmi: true);
                    DirectBus.TickCycles(48);
                    cycleCount += 8;
                    continue;
                }

                if(irqLine)
                {
                    waiting = false;
                    if((p & FlagI) == 0)
                    {
                        ServiceInterrupt(isNmi: false);
                        DirectBus.TickCycles(48);
                        cycleCount += 8;
                        continue;
                    }
                }

                if(waiting)
                {
                    // Fast-forward idle WAI in scanline-sized chunks (up to 1364 master cycles)
                    // while respecting remaining instruction budget
                    int step = 1364;
                    DirectBus.TickCycles(step);
                    numberOfExecutedInstructions++;
                    continue;
                }

                int cpuCycles = StepOne();
                int masterCycles = cpuCycles * 6;
                cycleCount += (ulong)cpuCycles;
                executedInstructions++;
                numberOfExecutedInstructions++;
                DirectBus.TickCycles(masterCycles);
            }

            return ExecutionResult.Ok;
        }

        private byte Read8(uint addr24) => DirectBus.Read8(addr24 & 0xFFFFFFu);
        private void Write8(uint addr24, byte val) => DirectBus.Write8(addr24 & 0xFFFFFFu, val);

        private ushort Read16Bus(uint addr24)
        {
            byte lo = Read8(addr24);
            byte hi = Read8((addr24 + 1) & 0xFFFFFFu);
            return (ushort)(lo | (hi << 8));
        }

        private ushort Read16BankWrap(byte bank, ushort addr)
        {
            byte lo = Read8(((uint)bank << 16) | addr);
            byte hi = Read8(((uint)bank << 16) | (ushort)(addr + 1));
            return (ushort)(lo | (hi << 8));
        }

        private ushort Read16ZeroWrap(ushort addr)
        {
            byte lo = Read8(addr);
            byte hi = Read8((ushort)(addr + 1));
            return (ushort)(lo | (hi << 8));
        }

        private uint Read24ZeroWrap(ushort addr)
        {
            uint b0 = Read8(addr);
            uint b1 = Read8((ushort)(addr + 1));
            uint b2 = Read8((ushort)(addr + 2));
            return b0 | (b1 << 8) | (b2 << 16);
        }

        private byte Fetch8()
        {
            byte v = Read8(((uint)pbr << 16) | pc);
            pc++;
            return v;
        }

        private ushort Fetch16()
        {
            byte lo = Fetch8();
            byte hi = Fetch8();
            return (ushort)(lo | (hi << 8));
        }

        private uint Fetch24()
        {
            uint b0 = Fetch8();
            uint b1 = Fetch8();
            uint b2 = Fetch8();
            return b0 | (b1 << 8) | (b2 << 16);
        }

        private void Push8(byte val)
        {
            Write8(sp, val);
            if(emu) sp = (ushort)(0x0100 | ((sp - 1) & 0xFF));
            else sp--;
        }

        private byte Pull8()
        {
            if(emu) sp = (ushort)(0x0100 | ((sp + 1) & 0xFF));
            else sp++;
            return Read8(sp);
        }

        private void Push16(ushort val)
        {
            Push8((byte)(val >> 8));
            Push8((byte)(val & 0xFF));
        }

        private ushort Pull16()
        {
            byte lo = Pull8();
            byte hi = Pull8();
            return (ushort)(lo | (hi << 8));
        }

        private void SetP(byte val)
        {
            if(emu)
            {
                p = (byte)(val | FlagM | FlagX);
                sp = (ushort)(0x0100 | (sp & 0xFF));
                x &= 0x00FF;
                y &= 0x00FF;
            }
            else
            {
                p = val;
                if((p & FlagX) != 0)
                {
                    x &= 0x00FF;
                    y &= 0x00FF;
                }
            }
        }

        private void SetNZ8(byte v)
        {
            p = (byte)((p & ~(FlagN | FlagZ)) | (v == 0 ? FlagZ : 0) | (v & 0x80));
        }

        private void SetNZ16(ushort v)
        {
            p = (byte)((p & ~(FlagN | FlagZ)) | (v == 0 ? FlagZ : 0) | ((v & 0x8000) != 0 ? FlagN : 0));
        }

        private void SetNZ(ushort v, bool is8)
        {
            if(is8) SetNZ8((byte)v);
            else SetNZ16(v);
        }

        private ushort ReadM(uint addr24)
        {
            if(Is8BitM) return Read8(addr24);
            return Read16Bus(addr24);
        }

        private void WriteM(uint addr24, ushort val)
        {
            if(Is8BitM) Write8(addr24, (byte)val);
            else
            {
                Write8(addr24, (byte)(val & 0xFF));
                Write8((addr24 + 1) & 0xFFFFFFu, (byte)(val >> 8));
            }
        }

        private ushort ReadX(uint addr24)
        {
            if(Is8BitX) return Read8(addr24);
            return Read16Bus(addr24);
        }

        private void ServiceInterrupt(bool isNmi)
        {
            if(!emu) Push8(pbr);
            Push16(pc);
            Push8(emu ? (byte)(p & ~0x10) : p);
            p |= FlagI;
            p &= unchecked((byte)~FlagD);
            pbr = 0;
            ushort vec = emu ? (isNmi ? (ushort)0xFFFA : (ushort)0xFFFE)
                             : (isNmi ? (ushort)0xFFEA : (ushort)0xFFEE);
            pc = Read16Bus(vec);
        }

        // --- Addressing Modes ---
        private uint AddrImmM() { uint addr = ((uint)pbr << 16) | pc; pc += (ushort)(Is8BitM ? 1 : 2); return addr; }
        private uint AddrImmX() { uint addr = ((uint)pbr << 16) | pc; pc += (ushort)(Is8BitX ? 1 : 2); return addr; }
        private uint AddrDp() { return (ushort)(d + Fetch8()); }
        private uint AddrDpX() { byte off = Fetch8(); return emu && (d & 0xFF) == 0 ? (uint)((d & 0xFF00) | ((off + x) & 0xFF)) : (uint)(ushort)(d + off + x); }
        private uint AddrDpY() { byte off = Fetch8(); return emu && (d & 0xFF) == 0 ? (uint)((d & 0xFF00) | ((off + y) & 0xFF)) : (uint)(ushort)(d + off + y); }
        private uint AddrAbs() { return ((uint)dbr << 16) | Fetch16(); }
        private uint AddrAbsX() { return ((((uint)dbr << 16) | Fetch16()) + x) & 0xFFFFFFu; }
        private uint AddrAbsY() { return ((((uint)dbr << 16) | Fetch16()) + y) & 0xFFFFFFu; }
        private uint AddrLong() { return Fetch24(); }
        private uint AddrLongX() { return (Fetch24() + x) & 0xFFFFFFu; }
        private uint AddrIndDp() { ushort ptr = Read16ZeroWrap((ushort)(d + Fetch8())); return ((uint)dbr << 16) | ptr; }
        private uint AddrIndDpX() { ushort ptr = Read16ZeroWrap((ushort)(d + Fetch8() + x)); return ((uint)dbr << 16) | ptr; }
        private uint AddrIndDpY() { ushort ptr = Read16ZeroWrap((ushort)(d + Fetch8())); return ((((uint)dbr << 16) | ptr) + y) & 0xFFFFFFu; }
        private uint AddrIndLongDp() { return Read24ZeroWrap((ushort)(d + Fetch8())); }
        private uint AddrIndLongDpY() { return (Read24ZeroWrap((ushort)(d + Fetch8())) + y) & 0xFFFFFFu; }
        private uint AddrSr() { return (ushort)(sp + Fetch8()); }
        private uint AddrSrIndY() { ushort ptr = Read16ZeroWrap((ushort)(sp + Fetch8())); return ((((uint)dbr << 16) | ptr) + y) & 0xFFFFFFu; }

        // --- ALU Helpers ---
        private void DoAdc(uint addr24)
        {
            if(Is8BitM)
            {
                byte op = Read8(addr24);
                byte acc = (byte)(a & 0xFF);
                int c = (p & FlagC) != 0 ? 1 : 0;
                int res;
                if((p & FlagD) != 0)
                {
                    int lo = (acc & 0x0F) + (op & 0x0F) + c;
                    if(lo > 9) lo += 6;
                    int hi = (acc >> 4) + (op >> 4) + (lo > 0x0F ? 1 : 0);
                    int bin = acc + op + c;
                    if(((~(acc ^ op) & (acc ^ (hi << 4))) & 0x80) != 0) p |= FlagV; else p &= unchecked((byte)~FlagV);
                    if(hi > 9) hi += 6;
                    if(hi > 0x0F) p |= FlagC; else p &= unchecked((byte)~FlagC);
                    res = ((hi & 0x0F) << 4) | (lo & 0x0F);
                }
                else
                {
                    res = acc + op + c;
                    if(res > 0xFF) p |= FlagC; else p &= unchecked((byte)~FlagC);
                    if(((~(acc ^ op) & (acc ^ res)) & 0x80) != 0) p |= FlagV; else p &= unchecked((byte)~FlagV);
                }
                a = (ushort)((a & 0xFF00) | (res & 0xFF));
                SetNZ8((byte)res);
            }
            else
            {
                ushort op = Read16Bus(addr24);
                int c = (p & FlagC) != 0 ? 1 : 0;
                int res;
                if((p & FlagD) != 0)
                {
                    int d0 = (a & 0x000F) + (op & 0x000F) + c; if(d0 > 9) d0 += 6;
                    int d1 = ((a >> 4) & 0xF) + ((op >> 4) & 0xF) + (d0 > 0xF ? 1 : 0); if(d1 > 9) d1 += 6;
                    int d2 = ((a >> 8) & 0xF) + ((op >> 8) & 0xF) + (d1 > 0xF ? 1 : 0); if(d2 > 9) d2 += 6;
                    int d3 = ((a >> 12) & 0xF) + ((op >> 12) & 0xF) + (d2 > 0xF ? 1 : 0);
                    int tmp = (d3 << 12) | ((d2 & 0xF) << 8) | ((d1 & 0xF) << 4) | (d0 & 0xF);
                    if(((~(a ^ op) & (a ^ tmp)) & 0x8000) != 0) p |= FlagV; else p &= unchecked((byte)~FlagV);
                    if(d3 > 9) d3 += 6;
                    if(d3 > 0xF) p |= FlagC; else p &= unchecked((byte)~FlagC);
                    res = ((d3 & 0xF) << 12) | ((d2 & 0xF) << 8) | ((d1 & 0xF) << 4) | (d0 & 0xF);
                }
                else
                {
                    res = a + op + c;
                    if(res > 0xFFFF) p |= FlagC; else p &= unchecked((byte)~FlagC);
                    if(((~(a ^ op) & (a ^ res)) & 0x8000) != 0) p |= FlagV; else p &= unchecked((byte)~FlagV);
                }
                a = (ushort)(res & 0xFFFF);
                SetNZ16(a);
            }
        }

        private void DoSbc(uint addr24)
        {
            if(Is8BitM)
            {
                byte op = (byte)(Read8(addr24) ^ 0xFF);
                byte acc = (byte)(a & 0xFF);
                int c = (p & FlagC) != 0 ? 1 : 0;
                int res;
                if((p & FlagD) != 0)
                {
                    byte rawOp = (byte)(op ^ 0xFF);
                    int lo = (acc & 0x0F) - (rawOp & 0x0F) - (1 - c);
                    int borrow = 0;
                    if(lo < 0) { lo -= 6; borrow = 1; }
                    int hi = (acc >> 4) - (rawOp >> 4) - borrow;
                    if(hi < 0) { hi -= 6; p &= unchecked((byte)~FlagC); } else p |= FlagC;
                    int bin = acc + op + c;
                    if(((~(acc ^ op) & (acc ^ bin)) & 0x80) != 0) p |= FlagV; else p &= unchecked((byte)~FlagV);
                    res = ((hi & 0x0F) << 4) | (lo & 0x0F);
                }
                else
                {
                    res = acc + op + c;
                    if(res > 0xFF) p |= FlagC; else p &= unchecked((byte)~FlagC);
                    if(((~(acc ^ op) & (acc ^ res)) & 0x80) != 0) p |= FlagV; else p &= unchecked((byte)~FlagV);
                }
                a = (ushort)((a & 0xFF00) | (res & 0xFF));
                SetNZ8((byte)res);
            }
            else
            {
                ushort rawOp = Read16Bus(addr24);
                ushort op = (ushort)(rawOp ^ 0xFFFF);
                int c = (p & FlagC) != 0 ? 1 : 0;
                int res;
                if((p & FlagD) != 0)
                {
                    int b = 1 - c;
                    int d0 = (a & 0xF) - (rawOp & 0xF) - b; if(d0 < 0) { d0 -= 6; b = 1; } else b = 0;
                    int d1 = ((a >> 4) & 0xF) - ((rawOp >> 4) & 0xF) - b; if(d1 < 0) { d1 -= 6; b = 1; } else b = 0;
                    int d2 = ((a >> 8) & 0xF) - ((rawOp >> 8) & 0xF) - b; if(d2 < 0) { d2 -= 6; b = 1; } else b = 0;
                    int d3 = ((a >> 12) & 0xF) - ((rawOp >> 12) & 0xF) - b;
                    if(d3 < 0) { d3 -= 6; p &= unchecked((byte)~FlagC); } else p |= FlagC;
                    int bin = a + op + c;
                    if(((~(a ^ op) & (a ^ bin)) & 0x8000) != 0) p |= FlagV; else p &= unchecked((byte)~FlagV);
                    res = ((d3 & 0xF) << 12) | ((d2 & 0xF) << 8) | ((d1 & 0xF) << 4) | (d0 & 0xF);
                }
                else
                {
                    res = a + op + c;
                    if(res > 0xFFFF) p |= FlagC; else p &= unchecked((byte)~FlagC);
                    if(((~(a ^ op) & (a ^ res)) & 0x8000) != 0) p |= FlagV; else p &= unchecked((byte)~FlagV);
                }
                a = (ushort)(res & 0xFFFF);
                SetNZ16(a);
            }
        }

        private void DoCmp(ushort reg, uint addr24, bool is8)
        {
            if(is8)
            {
                byte m = Read8(addr24);
                int diff = (reg & 0xFF) - m;
                if(diff >= 0) p |= FlagC; else p &= unchecked((byte)~FlagC);
                SetNZ8((byte)diff);
            }
            else
            {
                ushort m = Read16Bus(addr24);
                int diff = reg - m;
                if(diff >= 0) p |= FlagC; else p &= unchecked((byte)~FlagC);
                SetNZ16((ushort)diff);
            }
        }

        private void DoAnd(uint addr24)
        {
            if(Is8BitM) { byte v = (byte)((a & 0xFF) & Read8(addr24)); a = (ushort)((a & 0xFF00) | v); SetNZ8(v); }
            else { a &= Read16Bus(addr24); SetNZ16(a); }
        }

        private void DoOra(uint addr24)
        {
            if(Is8BitM) { byte v = (byte)((a & 0xFF) | Read8(addr24)); a = (ushort)((a & 0xFF00) | v); SetNZ8(v); }
            else { a |= Read16Bus(addr24); SetNZ16(a); }
        }

        private void DoEor(uint addr24)
        {
            if(Is8BitM) { byte v = (byte)((a & 0xFF) ^ Read8(addr24)); a = (ushort)((a & 0xFF00) | v); SetNZ8(v); }
            else { a ^= Read16Bus(addr24); SetNZ16(a); }
        }

        private void DoBit(uint addr24, bool imm = false)
        {
            if(Is8BitM)
            {
                byte m = Read8(addr24);
                if((m & (a & 0xFF)) == 0) p |= FlagZ; else p &= unchecked((byte)~FlagZ);
                if(!imm) p = (byte)((p & ~(FlagN | FlagV)) | (m & (FlagN | FlagV)));
            }
            else
            {
                ushort m = Read16Bus(addr24);
                if((m & a) == 0) p |= FlagZ; else p &= unchecked((byte)~FlagZ);
                if(!imm) p = (byte)((p & ~(FlagN | FlagV)) | ((m >> 8) & (FlagN | FlagV)));
            }
        }

        private void DoLda(uint addr24)
        {
            if(Is8BitM) { byte v = Read8(addr24); a = (ushort)((a & 0xFF00) | v); SetNZ8(v); }
            else { a = Read16Bus(addr24); SetNZ16(a); }
        }

        private void DoLdx(uint addr24)
        {
            if(Is8BitX) { x = Read8(addr24); SetNZ8((byte)x); }
            else { x = Read16Bus(addr24); SetNZ16(x); }
        }

        private void DoLdy(uint addr24)
        {
            if(Is8BitX) { y = Read8(addr24); SetNZ8((byte)y); }
            else { y = Read16Bus(addr24); SetNZ16(y); }
        }

        private void DoSta(uint addr24) => WriteM(addr24, a);
        private void DoStx(uint addr24) { if(Is8BitX) Write8(addr24, (byte)x); else { Write8(addr24, (byte)x); Write8((addr24 + 1) & 0xFFFFFFu, (byte)(x >> 8)); } }
        private void DoSty(uint addr24) { if(Is8BitX) Write8(addr24, (byte)y); else { Write8(addr24, (byte)y); Write8((addr24 + 1) & 0xFFFFFFu, (byte)(y >> 8)); } }
        private void DoStz(uint addr24) => WriteM(addr24, 0);

        private void DoAsl(uint addr24)
        {
            if(Is8BitM) { byte v = Read8(addr24); if((v & 0x80) != 0) p |= FlagC; else p &= unchecked((byte)~FlagC); v <<= 1; Write8(addr24, v); SetNZ8(v); }
            else { ushort v = Read16Bus(addr24); if((v & 0x8000) != 0) p |= FlagC; else p &= unchecked((byte)~FlagC); v <<= 1; WriteM(addr24, v); SetNZ16(v); }
        }

        private void DoLsr(uint addr24)
        {
            if(Is8BitM) { byte v = Read8(addr24); if((v & 1) != 0) p |= FlagC; else p &= unchecked((byte)~FlagC); v >>= 1; Write8(addr24, v); SetNZ8(v); }
            else { ushort v = Read16Bus(addr24); if((v & 1) != 0) p |= FlagC; else p &= unchecked((byte)~FlagC); v >>= 1; WriteM(addr24, v); SetNZ16(v); }
        }

        private void DoRol(uint addr24)
        {
            int c = (p & FlagC) != 0 ? 1 : 0;
            if(Is8BitM) { byte v = Read8(addr24); if((v & 0x80) != 0) p |= FlagC; else p &= unchecked((byte)~FlagC); v = (byte)((v << 1) | c); Write8(addr24, v); SetNZ8(v); }
            else { ushort v = Read16Bus(addr24); if((v & 0x8000) != 0) p |= FlagC; else p &= unchecked((byte)~FlagC); v = (ushort)((v << 1) | c); WriteM(addr24, v); SetNZ16(v); }
        }

        private void DoRor(uint addr24)
        {
            int c = (p & FlagC) != 0 ? 1 : 0;
            if(Is8BitM) { byte v = Read8(addr24); if((v & 1) != 0) p |= FlagC; else p &= unchecked((byte)~FlagC); v = (byte)((v >> 1) | (c << 7)); Write8(addr24, v); SetNZ8(v); }
            else { ushort v = Read16Bus(addr24); if((v & 1) != 0) p |= FlagC; else p &= unchecked((byte)~FlagC); v = (ushort)((v >> 1) | (c << 15)); WriteM(addr24, v); SetNZ16(v); }
        }

        private void DoInc(uint addr24)
        {
            if(Is8BitM) { byte v = (byte)(Read8(addr24) + 1); Write8(addr24, v); SetNZ8(v); }
            else { ushort v = (ushort)(Read16Bus(addr24) + 1); WriteM(addr24, v); SetNZ16(v); }
        }

        private void DoDec(uint addr24)
        {
            if(Is8BitM) { byte v = (byte)(Read8(addr24) - 1); Write8(addr24, v); SetNZ8(v); }
            else { ushort v = (ushort)(Read16Bus(addr24) - 1); WriteM(addr24, v); SetNZ16(v); }
        }

        private void DoTsb(uint addr24)
        {
            if(Is8BitM) { byte m = Read8(addr24); byte acc = (byte)a; if((m & acc) == 0) p |= FlagZ; else p &= unchecked((byte)~FlagZ); Write8(addr24, (byte)(m | acc)); }
            else { ushort m = Read16Bus(addr24); if((m & a) == 0) p |= FlagZ; else p &= unchecked((byte)~FlagZ); WriteM(addr24, (ushort)(m | a)); }
        }

        private void DoTrb(uint addr24)
        {
            if(Is8BitM) { byte m = Read8(addr24); byte acc = (byte)a; if((m & acc) == 0) p |= FlagZ; else p &= unchecked((byte)~FlagZ); Write8(addr24, (byte)(m & ~acc)); }
            else { ushort m = Read16Bus(addr24); if((m & a) == 0) p |= FlagZ; else p &= unchecked((byte)~FlagZ); WriteM(addr24, (ushort)(m & ~a)); }
        }

        private int Branch(bool cond)
        {
            sbyte rel = (sbyte)Fetch8();
            if(cond)
            {
                pc = (ushort)(pc + rel);
                return 3;
            }
            return 2;
        }

        private int StepOne()
        {
            byte op = Fetch8();
            switch(op)
            {
                // --- BRK / COP / RTI / RTS / RTL ---
                case 0x00: Fetch8(); if(!emu) Push8(pbr); Push16(pc); Push8(emu ? (byte)(p | 0x10) : p); p |= FlagI; p &= unchecked((byte)~FlagD); pbr = 0; pc = Read16Bus(emu ? 0xFFFEu : 0xFFE6u); return 7;
                case 0x02: Fetch8(); if(!emu) Push8(pbr); Push16(pc); Push8(p); p |= FlagI; p &= unchecked((byte)~FlagD); pbr = 0; pc = Read16Bus(emu ? 0xFFF4u : 0xFFE4u); return 7;
                case 0x40: SetP(Pull8()); pc = Pull16(); if(!emu) pbr = Pull8(); return 6;
                case 0x60: pc = (ushort)(Pull16() + 1); return 6;
                case 0x6B: pc = (ushort)(Pull16() + 1); pbr = Pull8(); return 6;

                // --- ORA ---
                case 0x01: DoOra(AddrIndDpX()); return 6;
                case 0x03: DoOra(AddrSr()); return 4;
                case 0x05: DoOra(AddrDp()); return 3;
                case 0x07: DoOra(AddrIndLongDp()); return 6;
                case 0x09: DoOra(AddrImmM()); return 2;
                case 0x0D: DoOra(AddrAbs()); return 4;
                case 0x0F: DoOra(AddrLong()); return 5;
                case 0x11: DoOra(AddrIndDpY()); return 5;
                case 0x12: DoOra(AddrIndDp()); return 5;
                case 0x13: DoOra(AddrSrIndY()); return 7;
                case 0x15: DoOra(AddrDpX()); return 4;
                case 0x17: DoOra(AddrIndLongDpY()); return 6;
                case 0x19: DoOra(AddrAbsY()); return 4;
                case 0x1D: DoOra(AddrAbsX()); return 4;
                case 0x1F: DoOra(AddrLongX()); return 5;

                // --- AND ---
                case 0x21: DoAnd(AddrIndDpX()); return 6;
                case 0x23: DoAnd(AddrSr()); return 4;
                case 0x25: DoAnd(AddrDp()); return 3;
                case 0x27: DoAnd(AddrIndLongDp()); return 6;
                case 0x29: DoAnd(AddrImmM()); return 2;
                case 0x2D: DoAnd(AddrAbs()); return 4;
                case 0x2F: DoAnd(AddrLong()); return 5;
                case 0x31: DoAnd(AddrIndDpY()); return 5;
                case 0x32: DoAnd(AddrIndDp()); return 5;
                case 0x33: DoAnd(AddrSrIndY()); return 7;
                case 0x35: DoAnd(AddrDpX()); return 4;
                case 0x37: DoAnd(AddrIndLongDpY()); return 6;
                case 0x39: DoAnd(AddrAbsY()); return 4;
                case 0x3D: DoAnd(AddrAbsX()); return 4;
                case 0x3F: DoAnd(AddrLongX()); return 5;

                // --- EOR ---
                case 0x41: DoEor(AddrIndDpX()); return 6;
                case 0x43: DoEor(AddrSr()); return 4;
                case 0x45: DoEor(AddrDp()); return 3;
                case 0x47: DoEor(AddrIndLongDp()); return 6;
                case 0x49: DoEor(AddrImmM()); return 2;
                case 0x4D: DoEor(AddrAbs()); return 4;
                case 0x4F: DoEor(AddrLong()); return 5;
                case 0x51: DoEor(AddrIndDpY()); return 5;
                case 0x52: DoEor(AddrIndDp()); return 5;
                case 0x53: DoEor(AddrSrIndY()); return 7;
                case 0x55: DoEor(AddrDpX()); return 4;
                case 0x57: DoEor(AddrIndLongDpY()); return 6;
                case 0x59: DoEor(AddrAbsY()); return 4;
                case 0x5D: DoEor(AddrAbsX()); return 4;
                case 0x5F: DoEor(AddrLongX()); return 5;

                // --- ADC ---
                case 0x61: DoAdc(AddrIndDpX()); return 6;
                case 0x63: DoAdc(AddrSr()); return 4;
                case 0x65: DoAdc(AddrDp()); return 3;
                case 0x67: DoAdc(AddrIndLongDp()); return 6;
                case 0x69: DoAdc(AddrImmM()); return 2;
                case 0x6D: DoAdc(AddrAbs()); return 4;
                case 0x6F: DoAdc(AddrLong()); return 5;
                case 0x71: DoAdc(AddrIndDpY()); return 5;
                case 0x72: DoAdc(AddrIndDp()); return 5;
                case 0x73: DoAdc(AddrSrIndY()); return 7;
                case 0x75: DoAdc(AddrDpX()); return 4;
                case 0x77: DoAdc(AddrIndLongDpY()); return 6;
                case 0x79: DoAdc(AddrAbsY()); return 4;
                case 0x7D: DoAdc(AddrAbsX()); return 4;
                case 0x7F: DoAdc(AddrLongX()); return 5;

                // --- STA ---
                case 0x81: DoSta(AddrIndDpX()); return 6;
                case 0x83: DoSta(AddrSr()); return 4;
                case 0x85: DoSta(AddrDp()); return 3;
                case 0x87: DoSta(AddrIndLongDp()); return 6;
                case 0x8D: DoSta(AddrAbs()); return 4;
                case 0x8F: DoSta(AddrLong()); return 5;
                case 0x91: DoSta(AddrIndDpY()); return 6;
                case 0x92: DoSta(AddrIndDp()); return 5;
                case 0x93: DoSta(AddrSrIndY()); return 7;
                case 0x95: DoSta(AddrDpX()); return 4;
                case 0x97: DoSta(AddrIndLongDpY()); return 6;
                case 0x99: DoSta(AddrAbsY()); return 5;
                case 0x9D: DoSta(AddrAbsX()); return 5;
                case 0x9F: DoSta(AddrLongX()); return 5;

                // --- LDA ---
                case 0xA1: DoLda(AddrIndDpX()); return 6;
                case 0xA3: DoLda(AddrSr()); return 4;
                case 0xA5: DoLda(AddrDp()); return 3;
                case 0xA7: DoLda(AddrIndLongDp()); return 6;
                case 0xA9: DoLda(AddrImmM()); return 2;
                case 0xAD: DoLda(AddrAbs()); return 4;
                case 0xAF: DoLda(AddrLong()); return 5;
                case 0xB1: DoLda(AddrIndDpY()); return 5;
                case 0xB2: DoLda(AddrIndDp()); return 5;
                case 0xB3: DoLda(AddrSrIndY()); return 7;
                case 0xB5: DoLda(AddrDpX()); return 4;
                case 0xB7: DoLda(AddrIndLongDpY()); return 6;
                case 0xB9: DoLda(AddrAbsY()); return 4;
                case 0xBD: DoLda(AddrAbsX()); return 4;
                case 0xBF: DoLda(AddrLongX()); return 5;

                // --- CMP ---
                case 0xC1: DoCmp(a, AddrIndDpX(), Is8BitM); return 6;
                case 0xC3: DoCmp(a, AddrSr(), Is8BitM); return 4;
                case 0xC5: DoCmp(a, AddrDp(), Is8BitM); return 3;
                case 0xC7: DoCmp(a, AddrIndLongDp(), Is8BitM); return 6;
                case 0xC9: DoCmp(a, AddrImmM(), Is8BitM); return 2;
                case 0xCD: DoCmp(a, AddrAbs(), Is8BitM); return 4;
                case 0xCF: DoCmp(a, AddrLong(), Is8BitM); return 5;
                case 0xD1: DoCmp(a, AddrIndDpY(), Is8BitM); return 5;
                case 0xD2: DoCmp(a, AddrIndDp(), Is8BitM); return 5;
                case 0xD3: DoCmp(a, AddrSrIndY(), Is8BitM); return 7;
                case 0xD5: DoCmp(a, AddrDpX(), Is8BitM); return 4;
                case 0xD7: DoCmp(a, AddrIndLongDpY(), Is8BitM); return 6;
                case 0xD9: DoCmp(a, AddrAbsY(), Is8BitM); return 4;
                case 0xDD: DoCmp(a, AddrAbsX(), Is8BitM); return 4;
                case 0xDF: DoCmp(a, AddrLongX(), Is8BitM); return 5;

                // --- SBC ---
                case 0xE1: DoSbc(AddrIndDpX()); return 6;
                case 0xE3: DoSbc(AddrSr()); return 4;
                case 0xE5: DoSbc(AddrDp()); return 3;
                case 0xE7: DoSbc(AddrIndLongDp()); return 6;
                case 0xE9: DoSbc(AddrImmM()); return 2;
                case 0xED: DoSbc(AddrAbs()); return 4;
                case 0xEF: DoSbc(AddrLong()); return 5;
                case 0xF1: DoSbc(AddrIndDpY()); return 5;
                case 0xF2: DoSbc(AddrIndDp()); return 5;
                case 0xF3: DoSbc(AddrSrIndY()); return 7;
                case 0xF5: DoSbc(AddrDpX()); return 4;
                case 0xF7: DoSbc(AddrIndLongDpY()); return 6;
                case 0xF9: DoSbc(AddrAbsY()); return 4;
                case 0xFD: DoSbc(AddrAbsX()); return 4;
                case 0xFF: DoSbc(AddrLongX()); return 5;

                // --- LDX / LDY / STX / STY / STZ ---
                case 0xA2: DoLdx(AddrImmX()); return 2;
                case 0xA6: DoLdx(AddrDp()); return 3;
                case 0xB6: DoLdx(AddrDpY()); return 4;
                case 0xAE: DoLdx(AddrAbs()); return 4;
                case 0xBE: DoLdx(AddrAbsY()); return 4;

                case 0xA0: DoLdy(AddrImmX()); return 2;
                case 0xA4: DoLdy(AddrDp()); return 3;
                case 0xB4: DoLdy(AddrDpX()); return 4;
                case 0xAC: DoLdy(AddrAbs()); return 4;
                case 0xBC: DoLdy(AddrAbsX()); return 4;

                case 0x86: DoStx(AddrDp()); return 3;
                case 0x96: DoStx(AddrDpY()); return 4;
                case 0x8E: DoStx(AddrAbs()); return 4;

                case 0x84: DoSty(AddrDp()); return 3;
                case 0x94: DoSty(AddrDpX()); return 4;
                case 0x8C: DoSty(AddrAbs()); return 4;

                case 0x64: DoStz(AddrDp()); return 3;
                case 0x74: DoStz(AddrDpX()); return 4;
                case 0x9C: DoStz(AddrAbs()); return 4;
                case 0x9E: DoStz(AddrAbsX()); return 5;

                // --- CPX / CPY / BIT ---
                case 0xE0: DoCmp(x, AddrImmX(), Is8BitX); return 2;
                case 0xE4: DoCmp(x, AddrDp(), Is8BitX); return 3;
                case 0xEC: DoCmp(x, AddrAbs(), Is8BitX); return 4;
                case 0xC0: DoCmp(y, AddrImmX(), Is8BitX); return 2;
                case 0xC4: DoCmp(y, AddrDp(), Is8BitX); return 3;
                case 0xCC: DoCmp(y, AddrAbs(), Is8BitX); return 4;

                case 0x89: DoBit(AddrImmM(), imm: true); return 2;
                case 0x24: DoBit(AddrDp()); return 3;
                case 0x34: DoBit(AddrDpX()); return 4;
                case 0x2C: DoBit(AddrAbs()); return 4;
                case 0x3C: DoBit(AddrAbsX()); return 4;

                // --- Shifts & RMW ---
                case 0x0A:
                    if(Is8BitM) { byte v = (byte)a; if((v & 0x80) != 0) p |= FlagC; else p &= unchecked((byte)~FlagC); v <<= 1; a = (ushort)((a & 0xFF00) | v); SetNZ8(v); }
                    else { if((a & 0x8000) != 0) p |= FlagC; else p &= unchecked((byte)~FlagC); a <<= 1; SetNZ16(a); }
                    return 2;
                case 0x06: DoAsl(AddrDp()); return 5;
                case 0x16: DoAsl(AddrDpX()); return 6;
                case 0x0E: DoAsl(AddrAbs()); return 6;
                case 0x1E: DoAsl(AddrAbsX()); return 7;

                case 0x4A:
                    if(Is8BitM) { byte v = (byte)a; if((v & 1) != 0) p |= FlagC; else p &= unchecked((byte)~FlagC); v >>= 1; a = (ushort)((a & 0xFF00) | v); SetNZ8(v); }
                    else { if((a & 1) != 0) p |= FlagC; else p &= unchecked((byte)~FlagC); a >>= 1; SetNZ16(a); }
                    return 2;
                case 0x46: DoLsr(AddrDp()); return 5;
                case 0x56: DoLsr(AddrDpX()); return 6;
                case 0x4E: DoLsr(AddrAbs()); return 6;
                case 0x5E: DoLsr(AddrAbsX()); return 7;

                case 0x2A:
                {
                    int c = (p & FlagC) != 0 ? 1 : 0;
                    if(Is8BitM) { byte v = (byte)a; if((v & 0x80) != 0) p |= FlagC; else p &= unchecked((byte)~FlagC); v = (byte)((v << 1) | c); a = (ushort)((a & 0xFF00) | v); SetNZ8(v); }
                    else { if((a & 0x8000) != 0) p |= FlagC; else p &= unchecked((byte)~FlagC); a = (ushort)((a << 1) | c); SetNZ16(a); }
                    return 2;
                }
                case 0x26: DoRol(AddrDp()); return 5;
                case 0x36: DoRol(AddrDpX()); return 6;
                case 0x2E: DoRol(AddrAbs()); return 6;
                case 0x3E: DoRol(AddrAbsX()); return 7;

                case 0x6A:
                {
                    int c = (p & FlagC) != 0 ? 1 : 0;
                    if(Is8BitM) { byte v = (byte)a; if((v & 1) != 0) p |= FlagC; else p &= unchecked((byte)~FlagC); v = (byte)((v >> 1) | (c << 7)); a = (ushort)((a & 0xFF00) | v); SetNZ8(v); }
                    else { if((a & 1) != 0) p |= FlagC; else p &= unchecked((byte)~FlagC); a = (ushort)((a >> 1) | (c << 15)); SetNZ16(a); }
                    return 2;
                }
                case 0x66: DoRor(AddrDp()); return 5;
                case 0x76: DoRor(AddrDpX()); return 6;
                case 0x6E: DoRor(AddrAbs()); return 6;
                case 0x7E: DoRor(AddrAbsX()); return 7;

                case 0x1A:
                    if(Is8BitM) { byte v = (byte)(a + 1); a = (ushort)((a & 0xFF00) | v); SetNZ8(v); }
                    else { a++; SetNZ16(a); }
                    return 2;
                case 0xE6: DoInc(AddrDp()); return 5;
                case 0xF6: DoInc(AddrDpX()); return 6;
                case 0xEE: DoInc(AddrAbs()); return 6;
                case 0xFE: DoInc(AddrAbsX()); return 7;

                case 0x3A:
                    if(Is8BitM) { byte v = (byte)(a - 1); a = (ushort)((a & 0xFF00) | v); SetNZ8(v); }
                    else { a--; SetNZ16(a); }
                    return 2;
                case 0xC6: DoDec(AddrDp()); return 5;
                case 0xD6: DoDec(AddrDpX()); return 6;
                case 0xCE: DoDec(AddrAbs()); return 6;
                case 0xDE: DoDec(AddrAbsX()); return 7;

                case 0xE8: if(Is8BitX) { x = (ushort)((x + 1) & 0xFF); SetNZ8((byte)x); } else { x++; SetNZ16(x); } return 2;
                case 0xC8: if(Is8BitX) { y = (ushort)((y + 1) & 0xFF); SetNZ8((byte)y); } else { y++; SetNZ16(y); } return 2;
                case 0xCA: if(Is8BitX) { x = (ushort)((x - 1) & 0xFF); SetNZ8((byte)x); } else { x--; SetNZ16(x); } return 2;
                case 0x88: if(Is8BitX) { y = (ushort)((y - 1) & 0xFF); SetNZ8((byte)y); } else { y--; SetNZ16(y); } return 2;

                case 0x04: DoTsb(AddrDp()); return 5;
                case 0x0C: DoTsb(AddrAbs()); return 6;
                case 0x14: DoTrb(AddrDp()); return 5;
                case 0x1C: DoTrb(AddrAbs()); return 6;

                // --- Branches ---
                case 0x10: return Branch((p & FlagN) == 0); // BPL
                case 0x30: return Branch((p & FlagN) != 0); // BMI
                case 0x50: return Branch((p & FlagV) == 0); // BVC
                case 0x70: return Branch((p & FlagV) != 0); // BVS
                case 0x80: return Branch(true);             // BRA
                case 0x90: return Branch((p & FlagC) == 0); // BCC
                case 0xB0: return Branch((p & FlagC) != 0); // BCS
                case 0xD0: return Branch((p & FlagZ) == 0); // BNE
                case 0xF0: return Branch((p & FlagZ) != 0); // BEQ
                case 0x82: { short rel = (short)Fetch16(); pc = (ushort)(pc + rel); return 4; } // BRL

                // --- Jumps / Subroutines ---
                case 0x4C: pc = Fetch16(); return 3; // JMP abs
                case 0x5C: { uint l = Fetch24(); pbr = (byte)(l >> 16); pc = (ushort)l; return 4; } // JML
                case 0x6C: pc = Read16ZeroWrap(Fetch16()); return 5; // JMP (abs)
                case 0x7C: { ushort ptr = (ushort)(Fetch16() + x); pc = Read16BankWrap(pbr, ptr); return 6; } // JMP (abs,X)
                case 0xDC: { uint l = Read24ZeroWrap(Fetch16()); pbr = (byte)(l >> 16); pc = (ushort)l; return 6; } // JML [abs]
                case 0x20: { ushort target = Fetch16(); Push16((ushort)(pc - 1)); pc = target; return 6; } // JSR abs
                case 0xFC: { ushort ptr = (ushort)(Fetch16() + x); Push16((ushort)(pc - 1)); pc = Read16BankWrap(pbr, ptr); return 8; } // JSR (abs,X)
                case 0x22: { uint l = Fetch24(); Push8(pbr); Push16((ushort)(pc - 1)); pbr = (byte)(l >> 16); pc = (ushort)l; return 8; } // JSL

                // --- Stack ---
                case 0x48: if(Is8BitM) Push8((byte)a); else Push16(a); return 3; // PHA
                case 0x68: if(Is8BitM) { byte v = Pull8(); a = (ushort)((a & 0xFF00) | v); SetNZ8(v); } else { a = Pull16(); SetNZ16(a); } return 4; // PLA
                case 0xDA: if(Is8BitX) Push8((byte)x); else Push16(x); return 3; // PHX
                case 0xFA: if(Is8BitX) { x = Pull8(); SetNZ8((byte)x); } else { x = Pull16(); SetNZ16(x); } return 4; // PLX
                case 0x5A: if(Is8BitX) Push8((byte)y); else Push16(y); return 3; // PHY
                case 0x7A: if(Is8BitX) { y = Pull8(); SetNZ8((byte)y); } else { y = Pull16(); SetNZ16(y); } return 4; // PLY
                case 0x08: Push8(p); return 3; // PHP
                case 0x28: SetP(Pull8()); return 4; // PLP
                case 0x4B: Push8(pbr); return 3; // PHK
                case 0x8B: Push8(dbr); return 3; // PHB
                case 0xAB: dbr = Pull8(); SetNZ8(dbr); return 4; // PLB
                case 0x0B: Push16(d); return 4; // PHD
                case 0x2B: d = Pull16(); SetNZ16(d); return 5; // PLD
                case 0xF4: Push16(Fetch16()); return 5; // PEA
                case 0xD4: Push16(Read16ZeroWrap((ushort)(d + Fetch8()))); return 6; // PEI
                case 0x62: { short rel = (short)Fetch16(); Push16((ushort)(pc + rel)); return 6; } // PER

                // --- Transfers ---
                case 0xAA: if(Is8BitX) { x = (ushort)(a & 0xFF); SetNZ8((byte)x); } else { x = a; SetNZ16(x); } return 2; // TAX
                case 0xA8: if(Is8BitX) { y = (ushort)(a & 0xFF); SetNZ8((byte)y); } else { y = a; SetNZ16(y); } return 2; // TAY
                case 0x8A: if(Is8BitM) { a = (ushort)((a & 0xFF00) | (x & 0xFF)); SetNZ8((byte)a); } else { a = x; SetNZ16(a); } return 2; // TXA
                case 0x98: if(Is8BitM) { a = (ushort)((a & 0xFF00) | (y & 0xFF)); SetNZ8((byte)a); } else { a = y; SetNZ16(a); } return 2; // TYA
                case 0xBA: if(Is8BitX) { x = (ushort)(sp & 0xFF); SetNZ8((byte)x); } else { x = sp; SetNZ16(x); } return 2; // TSX
                case 0x9A: sp = emu ? (ushort)(0x0100 | (x & 0xFF)) : x; return 2; // TXS
                case 0x9B: if(Is8BitX) { y = (ushort)(x & 0xFF); SetNZ8((byte)y); } else { y = x; SetNZ16(y); } return 2; // TXY
                case 0xBB: if(Is8BitX) { x = (ushort)(y & 0xFF); SetNZ8((byte)x); } else { x = y; SetNZ16(x); } return 2; // TYX
                case 0x5B: d = a; SetNZ16(d); return 2; // TCD
                case 0x7B: a = d; SetNZ16(a); return 2; // TDC
                case 0x1B: sp = emu ? (ushort)(0x0100 | (a & 0xFF)) : a; return 2; // TCS
                case 0x3B: a = sp; SetNZ16(a); return 2; // TSC
                case 0xEB: { byte lo = (byte)a; byte hi = (byte)(a >> 8); a = (ushort)((lo << 8) | hi); SetNZ8(hi); return 3; } // XBA

                // --- Flags / Mode ---
                case 0x18: p &= unchecked((byte)~FlagC); return 2; // CLC
                case 0x38: p |= FlagC; return 2; // SEC
                case 0x58: p &= unchecked((byte)~FlagI); return 2; // CLI
                case 0x78: p |= FlagI; return 2; // SEI
                case 0xB8: p &= unchecked((byte)~FlagV); return 2; // CLV
                case 0xD8: p &= unchecked((byte)~FlagD); return 2; // CLD
                case 0xF8: p |= FlagD; return 2; // SED
                case 0xC2: SetP((byte)(p & ~Fetch8())); return 3; // REP
                case 0xE2: SetP((byte)(p | Fetch8())); return 3;  // SEP
                case 0xFB: // XCE
                {
                    bool oldC = (p & FlagC) != 0;
                    if(emu) p |= FlagC; else p &= unchecked((byte)~FlagC);
                    emu = oldC;
                    SetP(p);
                    return 2;
                }

                // --- Block Move ---
                case 0x44: // MVP
                {
                    byte dstBank = Fetch8();
                    byte srcBank = Fetch8();
                    dbr = dstBank;
                    byte val = Read8(((uint)srcBank << 16) | x);
                    Write8(((uint)dstBank << 16) | y, val);
                    x = Is8BitX ? (ushort)((x - 1) & 0xFF) : (ushort)(x - 1);
                    y = Is8BitX ? (ushort)((y - 1) & 0xFF) : (ushort)(y - 1);
                    if(a != 0) { a--; pc -= 3; } else { a = 0xFFFF; }
                    return 7;
                }
                case 0x54: // MVN
                {
                    byte dstBank = Fetch8();
                    byte srcBank = Fetch8();
                    dbr = dstBank;
                    byte val = Read8(((uint)srcBank << 16) | x);
                    Write8(((uint)dstBank << 16) | y, val);
                    x = Is8BitX ? (ushort)((x + 1) & 0xFF) : (ushort)(x + 1);
                    y = Is8BitX ? (ushort)((y + 1) & 0xFF) : (ushort)(y + 1);
                    if(a != 0) { a--; pc -= 3; } else { a = 0xFFFF; }
                    return 7;
                }

                // --- Misc ---
                case 0xEA: return 2; // NOP
                case 0x42: Fetch8(); return 2; // WDM
                case 0xCB: waiting = true; return 3; // WAI
                case 0xDB: stopped = true; return 3; // STP

                default: return 2;
            }
        }
    }
}
