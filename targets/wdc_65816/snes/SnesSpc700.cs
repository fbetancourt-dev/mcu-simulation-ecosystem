using System;

namespace Antmicro.Renode.Peripherals.Sound
{
    /// <summary>
    /// Sony SPC700 (S-SMP) 8-bit Audio CPU (1.024 MHz) for Super Nintendo.
    /// Includes authentic 64-byte IPL Boot ROM ($FFC0-$FFFF), 64 KB ARAM,
    /// 3 hardware timers (8 kHz / 64 kHz), $F2/$F3 S-DSP bridge, $F4-$F7 CPUIO ports,
    /// and all 256 SPC700 opcodes.
    /// </summary>
    public class SnesSpc700
    {
        public readonly byte[] Aram = new byte[65536];
        public readonly SnesDsp Dsp;

        // Authentic 64-byte Nintendo/Sony SPC700 IPL Boot ROM ($FFC0-$FFFF)
        private static readonly byte[] IplRom =
        {
            0xCD, 0xEF, 0xBD, 0xE8, 0x00, 0xC6, 0x1D, 0xD0, 0xFC, 0x8F, 0xAA, 0xF4, 0x8F, 0xBB, 0xF5, 0x78,
            0xCC, 0xF4, 0xD0, 0xFB, 0x2F, 0x19, 0xEB, 0xF4, 0xD0, 0xFC, 0x7E, 0xF4, 0xD0, 0x0B, 0xE4, 0xF5,
            0xCB, 0xF4, 0xD7, 0x00, 0xFC, 0xD0, 0xF3, 0xAB, 0x01, 0x10, 0xEF, 0x7E, 0xF4, 0x10, 0xEB, 0xBA,
            0xF6, 0xDA, 0x00, 0xBA, 0xF4, 0xC4, 0xF4, 0xDD, 0x5D, 0xD0, 0xDB, 0x1F, 0x00, 0x00, 0xC0, 0xFF
        };

        // CPU Registers
        private byte a, x, y, sp, psw;
        private ushort pc;

        // PSW Flag masks
        private const byte FlagC = 0x01;
        private const byte FlagZ = 0x02;
        private const byte FlagI = 0x04;
        private const byte FlagH = 0x08;
        private const byte FlagB = 0x10;
        private const byte FlagP = 0x20; // Direct Page ($0100 if 1, $0000 if 0)
        private const byte FlagV = 0x40;
        private const byte FlagN = 0x80;

        // S-SMP I/O ($F0-$FF)
        private byte controlReg = 0x80; // bit 7: IPL ROM enabled
        private byte dspAddr;
        public readonly byte[] CpuToApu = new byte[4];
        public readonly byte[] ApuToCpu = new byte[4];

        private readonly bool[] timerEnabled = new bool[3];
        private readonly byte[] timerTarget = new byte[3];
        private readonly int[] timerDiv = new int[3];
        private readonly byte[] timerOut = new byte[3];
        private int timerCycleAccum;

        private bool sleeping;
        private bool stopped;
        private int cycleDebt;

        public SnesSpc700()
        {
            Dsp = new SnesDsp(Aram);
            Reset();
        }

        public void Reset()
        {
            Array.Clear(Aram, 0, Aram.Length);
            Dsp.Reset();
            a = 0; x = 0; y = 0;
            sp = 0xEF;
            psw = 0x02;
            controlReg = 0x80;
            dspAddr = 0;
            Array.Clear(CpuToApu, 0, 4);
            Array.Clear(ApuToCpu, 0, 4);
            Array.Clear(timerEnabled, 0, 3);
            Array.Clear(timerTarget, 0, 3);
            Array.Clear(timerDiv, 0, 3);
            Array.Clear(timerOut, 0, 3);
            timerCycleAccum = 0;
            sleeping = false;
            stopped = false;
            cycleDebt = 0;
            t01Prescale = 0;
            pc = (ushort)(IplRom[62] | (IplRom[63] << 8)); // $FFC0
        }

        private ushort DpBase => (psw & FlagP) != 0 ? (ushort)0x0100 : (ushort)0x0000;

        private byte Read8(ushort addr)
        {
            if(addr >= 0xFFC0 && (controlReg & 0x80) != 0)
            {
                return IplRom[addr - 0xFFC0];
            }
            if(addr >= 0x00F0 && addr <= 0x00FF)
            {
                switch(addr)
                {
                    case 0x00F2: return dspAddr;
                    case 0x00F3: return Dsp.Read(dspAddr);
                    case 0x00F4: return CpuToApu[0];
                    case 0x00F5: return CpuToApu[1];
                    case 0x00F6: return CpuToApu[2];
                    case 0x00F7: return CpuToApu[3];
                    case 0x00FD: { byte v = timerOut[0]; timerOut[0] = 0; return v; }
                    case 0x00FE: { byte v = timerOut[1]; timerOut[1] = 0; return v; }
                    case 0x00FF: { byte v = timerOut[2]; timerOut[2] = 0; return v; }
                }
            }
            return Aram[addr];
        }

        private void Write8(ushort addr, byte val)
        {
            if(addr >= 0x00F0 && addr <= 0x00FF)
            {
                switch(addr)
                {
                    case 0x00F1:
                        controlReg = val;
                        if((val & 0x10) != 0) { CpuToApu[0] = 0; CpuToApu[1] = 0; }
                        if((val & 0x20) != 0) { CpuToApu[2] = 0; CpuToApu[3] = 0; }
                        for(int t = 0; t < 3; t++)
                        {
                            bool en = (val & (1 << t)) != 0;
                            if(en && !timerEnabled[t])
                            {
                                timerDiv[t] = 0;
                                timerOut[t] = 0;
                            }
                            timerEnabled[t] = en;
                        }
                        return;
                    case 0x00F2: dspAddr = val; return;
                    case 0x00F3: Dsp.Write(dspAddr, val); return;
                    case 0x00F4: ApuToCpu[0] = val; return;
                    case 0x00F5: ApuToCpu[1] = val; return;
                    case 0x00F6: ApuToCpu[2] = val; return;
                    case 0x00F7: ApuToCpu[3] = val; return;
                    case 0x00FA: timerTarget[0] = val; return;
                    case 0x00FB: timerTarget[1] = val; return;
                    case 0x00FC: timerTarget[2] = val; return;
                }
            }
            Aram[addr] = val;
        }

        private ushort Read16(ushort addr) => (ushort)(Read8(addr) | (Read8((ushort)(addr + 1)) << 8));
        private ushort Read16Dp(byte dp) => (ushort)(Read8((ushort)(DpBase + dp)) | (Read8((ushort)(DpBase + (byte)(dp + 1))) << 8));

        private byte Fetch8() => Read8(pc++);
        private ushort Fetch16() { byte lo = Fetch8(); byte hi = Fetch8(); return (ushort)(lo | (hi << 8)); }

        private void Push8(byte v) { Write8((ushort)(0x0100 | sp), v); sp--; }
        private byte Pull8() { sp++; return Read8((ushort)(0x0100 | sp)); }
        private void Push16(ushort v) { Push8((byte)(v >> 8)); Push8((byte)v); }
        private ushort Pull16() { byte lo = Pull8(); byte hi = Pull8(); return (ushort)(lo | (hi << 8)); }

        private void SetNZ(byte v)
        {
            psw = (byte)((psw & ~(FlagN | FlagZ)) | (v == 0 ? FlagZ : 0) | (v & 0x80));
        }

        private void SetNZ16(ushort v)
        {
            psw = (byte)((psw & ~(FlagN | FlagZ)) | (v == 0 ? FlagZ : 0) | ((v & 0x8000) != 0 ? FlagN : 0));
        }

        private byte Adc(byte xVal, byte yVal)
        {
            int c = (psw & FlagC) != 0 ? 1 : 0;
            int sum = xVal + yVal + c;
            if(sum > 0xFF) psw |= FlagC; else psw &= unchecked((byte)~FlagC);
            if(((~(xVal ^ yVal) & (xVal ^ sum)) & 0x80) != 0) psw |= FlagV; else psw &= unchecked((byte)~FlagV);
            if((((xVal & 0xF) + (yVal & 0xF) + c) & 0x10) != 0) psw |= FlagH; else psw &= unchecked((byte)~FlagH);
            byte res = (byte)sum;
            SetNZ(res);
            return res;
        }

        private byte Sbc(byte xVal, byte yVal)
        {
            int b = (psw & FlagC) != 0 ? 0 : 1;
            int diff = xVal - yVal - b;
            if(diff >= 0) psw |= FlagC; else psw &= unchecked((byte)~FlagC);
            if((((xVal ^ yVal) & (xVal ^ diff)) & 0x80) != 0) psw |= FlagV; else psw &= unchecked((byte)~FlagV);
            if((((xVal & 0xF) - (yVal & 0xF) - b) & 0x10) == 0) psw |= FlagH; else psw &= unchecked((byte)~FlagH);
            byte res = (byte)diff;
            SetNZ(res);
            return res;
        }

        private void Cmp(byte xVal, byte yVal)
        {
            int diff = xVal - yVal;
            if(diff >= 0) psw |= FlagC; else psw &= unchecked((byte)~FlagC);
            SetNZ((byte)diff);
        }

        private byte Asl(byte v) { if((v & 0x80) != 0) psw |= FlagC; else psw &= unchecked((byte)~FlagC); v <<= 1; SetNZ(v); return v; }
        private byte Lsr(byte v) { if((v & 1) != 0) psw |= FlagC; else psw &= unchecked((byte)~FlagC); v >>= 1; SetNZ(v); return v; }
        private byte Rol(byte v) { int c = (psw & FlagC) != 0 ? 1 : 0; if((v & 0x80) != 0) psw |= FlagC; else psw &= unchecked((byte)~FlagC); v = (byte)((v << 1) | c); SetNZ(v); return v; }
        private byte Ror(byte v) { int c = (psw & FlagC) != 0 ? 1 : 0; if((v & 1) != 0) psw |= FlagC; else psw &= unchecked((byte)~FlagC); v = (byte)((v >> 1) | (c << 7)); SetNZ(v); return v; }

        private int Branch(bool cond)
        {
            sbyte rel = (sbyte)Fetch8();
            if(cond) { pc = (ushort)(pc + rel); return 4; }
            return 2;
        }

        public void StepCycles(int spcCycles)
        {
            int executed = cycleDebt;
            while(executed < spcCycles)
            {
                int cyc = (sleeping || stopped) ? 2 : StepOne();
                executed += cyc;
                timerCycleAccum += cyc;
                while(timerCycleAccum >= 16) // 1.024 MHz / 16 = 64 kHz
                {
                    timerCycleAccum -= 16;
                    StepTimer(2, 1); // T2 @ 64 kHz
                    if(++t01Prescale >= 8) // 64 kHz / 8 = 8 kHz
                    {
                        t01Prescale = 0;
                        StepTimer(0, 1);
                        StepTimer(1, 1);
                    }
                }
            }
            cycleDebt = executed - spcCycles;
        }

        private int t01Prescale;

        private void StepTimer(int idx, int inc)
        {
            if(!timerEnabled[idx]) return;
            for(int i = 0; i < inc; i++)
            {
                timerDiv[idx] = (timerDiv[idx] + 1) & 0xFF;
                if(timerDiv[idx] == (timerTarget[idx] & 0xFF))
                {
                    timerDiv[idx] = 0;
                    timerOut[idx] = (byte)((timerOut[idx] + 1) & 0x0F);
                }
            }
        }

        // Addressing helpers
        private ushort DpAddr() => (ushort)(DpBase + Fetch8());
        private ushort DpXAddr() => (ushort)(DpBase + (byte)(Fetch8() + x));
        private ushort DpYAddr() => (ushort)(DpBase + (byte)(Fetch8() + y));
        private ushort IndXAddr() => (ushort)(DpBase + x);
        private ushort IndYAddr() => (ushort)(DpBase + y);
        private ushort DpXIndAddr() => Read16Dp((byte)(Fetch8() + x));
        private ushort DpIndYAddr() => (ushort)(Read16Dp(Fetch8()) + y);
        private ushort AbsXAddr() => (ushort)(Fetch16() + x);
        private ushort AbsYAddr() => (ushort)(Fetch16() + y);

        private int StepOne()
        {
            byte op = Fetch8();
            switch(op)
            {
                case 0x00: return 2; // NOP
                case 0x01: case 0x11: case 0x21: case 0x31: case 0x41: case 0x51: case 0x61: case 0x71:
                case 0x81: case 0x91: case 0xA1: case 0xB1: case 0xC1: case 0xD1: case 0xE1: case 0xF1:
                {
                    Push16(pc);
                    ushort vec = (ushort)(0xFFDE - ((op >> 4) * 2));
                    pc = Read16(vec);
                    return 8; // TCALL
                }
                case 0x02: case 0x22: case 0x42: case 0x62: case 0x82: case 0xA2: case 0xC2: case 0xE2:
                { ushort ad = DpAddr(); Write8(ad, (byte)(Read8(ad) | (1 << (op >> 5)))); return 4; } // SET1
                case 0x12: case 0x32: case 0x52: case 0x72: case 0x92: case 0xB2: case 0xD2: case 0xF2:
                { ushort ad = DpAddr(); Write8(ad, (byte)(Read8(ad) & ~(1 << (op >> 5)))); return 4; } // CLR1
                case 0x03: case 0x23: case 0x43: case 0x63: case 0x83: case 0xA3: case 0xC3: case 0xE3:
                { byte v = Read8(DpAddr()); return Branch((v & (1 << (op >> 5))) != 0) + 3; } // BBS
                case 0x13: case 0x33: case 0x53: case 0x73: case 0x93: case 0xB3: case 0xD3: case 0xF3:
                { byte v = Read8(DpAddr()); return Branch((v & (1 << (op >> 5))) == 0) + 3; } // BBC

                // OR A
                case 0x04: a |= Read8(DpAddr()); SetNZ(a); return 3;
                case 0x05: a |= Read8(Fetch16()); SetNZ(a); return 4;
                case 0x06: a |= Read8(IndXAddr()); SetNZ(a); return 3;
                case 0x07: a |= Read8(DpXIndAddr()); SetNZ(a); return 6;
                case 0x08: a |= Fetch8(); SetNZ(a); return 2;
                case 0x14: a |= Read8(DpXAddr()); SetNZ(a); return 4;
                case 0x15: a |= Read8(AbsXAddr()); SetNZ(a); return 5;
                case 0x16: a |= Read8(AbsYAddr()); SetNZ(a); return 5;
                case 0x17: a |= Read8(DpIndYAddr()); SetNZ(a); return 6;
                case 0x09: { ushort s = DpAddr(); ushort d = DpAddr(); byte v = (byte)(Read8(d) | Read8(s)); Write8(d, v); SetNZ(v); return 6; }
                case 0x18: { byte imm = Fetch8(); ushort d = DpAddr(); byte v = (byte)(Read8(d) | imm); Write8(d, v); SetNZ(v); return 5; }
                case 0x19: { byte v = (byte)(Read8(IndXAddr()) | Read8(IndYAddr())); Write8(IndXAddr(), v); SetNZ(v); return 5; }

                // AND A
                case 0x24: a &= Read8(DpAddr()); SetNZ(a); return 3;
                case 0x25: a &= Read8(Fetch16()); SetNZ(a); return 4;
                case 0x26: a &= Read8(IndXAddr()); SetNZ(a); return 3;
                case 0x27: a &= Read8(DpXIndAddr()); SetNZ(a); return 6;
                case 0x28: a &= Fetch8(); SetNZ(a); return 2;
                case 0x34: a &= Read8(DpXAddr()); SetNZ(a); return 4;
                case 0x35: a &= Read8(AbsXAddr()); SetNZ(a); return 5;
                case 0x36: a &= Read8(AbsYAddr()); SetNZ(a); return 5;
                case 0x37: a &= Read8(DpIndYAddr()); SetNZ(a); return 6;
                case 0x29: { ushort s = DpAddr(); ushort d = DpAddr(); byte v = (byte)(Read8(d) & Read8(s)); Write8(d, v); SetNZ(v); return 6; }
                case 0x38: { byte imm = Fetch8(); ushort d = DpAddr(); byte v = (byte)(Read8(d) & imm); Write8(d, v); SetNZ(v); return 5; }
                case 0x39: { byte v = (byte)(Read8(IndXAddr()) & Read8(IndYAddr())); Write8(IndXAddr(), v); SetNZ(v); return 5; }

                // EOR A
                case 0x44: a ^= Read8(DpAddr()); SetNZ(a); return 3;
                case 0x45: a ^= Read8(Fetch16()); SetNZ(a); return 4;
                case 0x46: a ^= Read8(IndXAddr()); SetNZ(a); return 3;
                case 0x47: a ^= Read8(DpXIndAddr()); SetNZ(a); return 6;
                case 0x48: a ^= Fetch8(); SetNZ(a); return 2;
                case 0x54: a ^= Read8(DpXAddr()); SetNZ(a); return 4;
                case 0x55: a ^= Read8(AbsXAddr()); SetNZ(a); return 5;
                case 0x56: a ^= Read8(AbsYAddr()); SetNZ(a); return 5;
                case 0x57: a ^= Read8(DpIndYAddr()); SetNZ(a); return 6;
                case 0x49: { ushort s = DpAddr(); ushort d = DpAddr(); byte v = (byte)(Read8(d) ^ Read8(s)); Write8(d, v); SetNZ(v); return 6; }
                case 0x58: { byte imm = Fetch8(); ushort d = DpAddr(); byte v = (byte)(Read8(d) ^ imm); Write8(d, v); SetNZ(v); return 5; }
                case 0x59: { byte v = (byte)(Read8(IndXAddr()) ^ Read8(IndYAddr())); Write8(IndXAddr(), v); SetNZ(v); return 5; }

                // CMP
                case 0x64: Cmp(a, Read8(DpAddr())); return 3;
                case 0x65: Cmp(a, Read8(Fetch16())); return 4;
                case 0x66: Cmp(a, Read8(IndXAddr())); return 3;
                case 0x67: Cmp(a, Read8(DpXIndAddr())); return 6;
                case 0x68: Cmp(a, Fetch8()); return 2;
                case 0x74: Cmp(a, Read8(DpXAddr())); return 4;
                case 0x75: Cmp(a, Read8(AbsXAddr())); return 5;
                case 0x76: Cmp(a, Read8(AbsYAddr())); return 5;
                case 0x77: Cmp(a, Read8(DpIndYAddr())); return 6;
                case 0x69: { byte s = Read8(DpAddr()); byte d = Read8(DpAddr()); Cmp(d, s); return 6; }
                case 0x78: { byte imm = Fetch8(); byte d = Read8(DpAddr()); Cmp(d, imm); return 5; }
                case 0x79: Cmp(Read8(IndXAddr()), Read8(IndYAddr())); return 5;
                case 0xC8: Cmp(x, Fetch8()); return 2;
                case 0x3E: Cmp(x, Read8(DpAddr())); return 3;
                case 0x1E: Cmp(x, Read8(Fetch16())); return 4;
                case 0xAD: Cmp(y, Fetch8()); return 2;
                case 0x7E: Cmp(y, Read8(DpAddr())); return 3;
                case 0x5E: Cmp(y, Read8(Fetch16())); return 4;

                // ADC
                case 0x84: a = Adc(a, Read8(DpAddr())); return 3;
                case 0x85: a = Adc(a, Read8(Fetch16())); return 4;
                case 0x86: a = Adc(a, Read8(IndXAddr())); return 3;
                case 0x87: a = Adc(a, Read8(DpXIndAddr())); return 6;
                case 0x88: a = Adc(a, Fetch8()); return 2;
                case 0x94: a = Adc(a, Read8(DpXAddr())); return 4;
                case 0x95: a = Adc(a, Read8(AbsXAddr())); return 5;
                case 0x96: a = Adc(a, Read8(AbsYAddr())); return 5;
                case 0x97: a = Adc(a, Read8(DpIndYAddr())); return 6;
                case 0x89: { byte s = Read8(DpAddr()); ushort d = DpAddr(); Write8(d, Adc(Read8(d), s)); return 6; }
                case 0x98: { byte imm = Fetch8(); ushort d = DpAddr(); Write8(d, Adc(Read8(d), imm)); return 5; }
                case 0x99: { byte v = Adc(Read8(IndXAddr()), Read8(IndYAddr())); Write8(IndXAddr(), v); return 5; }

                // SBC
                case 0xA4: a = Sbc(a, Read8(DpAddr())); return 3;
                case 0xA5: a = Sbc(a, Read8(Fetch16())); return 4;
                case 0xA6: a = Sbc(a, Read8(IndXAddr())); return 3;
                case 0xA7: a = Sbc(a, Read8(DpXIndAddr())); return 6;
                case 0xA8: a = Sbc(a, Fetch8()); return 2;
                case 0xB4: a = Sbc(a, Read8(DpXAddr())); return 4;
                case 0xB5: a = Sbc(a, Read8(AbsXAddr())); return 5;
                case 0xB6: a = Sbc(a, Read8(AbsYAddr())); return 5;
                case 0xB7: a = Sbc(a, Read8(DpIndYAddr())); return 6;
                case 0xA9: { byte s = Read8(DpAddr()); ushort d = DpAddr(); Write8(d, Sbc(Read8(d), s)); return 6; }
                case 0xB8: { byte imm = Fetch8(); ushort d = DpAddr(); Write8(d, Sbc(Read8(d), imm)); return 5; }
                case 0xB9: { byte v = Sbc(Read8(IndXAddr()), Read8(IndYAddr())); Write8(IndXAddr(), v); return 5; }

                // MOV Loads
                case 0xE8: a = Fetch8(); SetNZ(a); return 2;
                case 0xE6: a = Read8(IndXAddr()); SetNZ(a); return 3;
                case 0xBF: a = Read8(IndXAddr()); x++; SetNZ(a); return 4;
                case 0xE4: a = Read8(DpAddr()); SetNZ(a); return 3;
                case 0xF4: a = Read8(DpXAddr()); SetNZ(a); return 4;
                case 0xE5: a = Read8(Fetch16()); SetNZ(a); return 4;
                case 0xF5: a = Read8(AbsXAddr()); SetNZ(a); return 5;
                case 0xF6: a = Read8(AbsYAddr()); SetNZ(a); return 5;
                case 0xE7: a = Read8(DpXIndAddr()); SetNZ(a); return 6;
                case 0xF7: a = Read8(DpIndYAddr()); SetNZ(a); return 6;
                case 0xCD: x = Fetch8(); SetNZ(x); return 2;
                case 0xF8: x = Read8(DpAddr()); SetNZ(x); return 3;
                case 0xF9: x = Read8(DpYAddr()); SetNZ(x); return 4;
                case 0xE9: x = Read8(Fetch16()); SetNZ(x); return 4;
                case 0x8D: y = Fetch8(); SetNZ(y); return 2;
                case 0xEB: y = Read8(DpAddr()); SetNZ(y); return 3;
                case 0xFB: y = Read8(DpXAddr()); SetNZ(y); return 4;
                case 0xEC: y = Read8(Fetch16()); SetNZ(y); return 4;

                // MOV Stores
                case 0xC6: Write8(IndXAddr(), a); return 4;
                case 0xAF: Write8(IndXAddr(), a); x++; return 4;
                case 0xC4: Write8(DpAddr(), a); return 4;
                case 0xD4: Write8(DpXAddr(), a); return 5;
                case 0xC5: Write8(Fetch16(), a); return 5;
                case 0xD5: Write8(AbsXAddr(), a); return 6;
                case 0xD6: Write8(AbsYAddr(), a); return 6;
                case 0xC7: Write8(DpXIndAddr(), a); return 7;
                case 0xD7: Write8(DpIndYAddr(), a); return 7;
                case 0xD8: Write8(DpAddr(), x); return 4;
                case 0xD9: Write8(DpYAddr(), x); return 5;
                case 0xC9: Write8(Fetch16(), x); return 5;
                case 0xCB: Write8(DpAddr(), y); return 4;
                case 0xDB: Write8(DpXAddr(), y); return 5;
                case 0xCC: Write8(Fetch16(), y); return 5;
                case 0xFA: { byte v = Read8(DpAddr()); Write8(DpAddr(), v); return 5; } // MOV dp,dp
                case 0x8F: { byte imm = Fetch8(); Write8(DpAddr(), imm); return 5; }     // MOV dp,#imm

                // Transfers
                case 0x7D: a = x; SetNZ(a); return 2;
                case 0xDD: a = y; SetNZ(a); return 2;
                case 0x5D: x = a; SetNZ(x); return 2;
                case 0xFD: y = a; SetNZ(y); return 2;
                case 0x9D: x = sp; SetNZ(x); return 2;
                case 0xBD: sp = x; return 2;

                // 16-bit YA ops
                case 0xBA: { byte dp = Fetch8(); a = Read8((ushort)(DpBase + dp)); y = Read8((ushort)(DpBase + (byte)(dp + 1))); SetNZ16((ushort)(a | (y << 8))); return 5; } // MOVW YA,dp
                case 0xDA: { byte dp = Fetch8(); Write8((ushort)(DpBase + dp), a); Write8((ushort)(DpBase + (byte)(dp + 1)), y); return 5; } // MOVW dp,YA
                case 0x3A: { byte dp = Fetch8(); ushort v = (ushort)(Read16Dp(dp) + 1); Write8((ushort)(DpBase + dp), (byte)v); Write8((ushort)(DpBase + (byte)(dp + 1)), (byte)(v >> 8)); SetNZ16(v); return 6; } // INCW
                case 0x1A: { byte dp = Fetch8(); ushort v = (ushort)(Read16Dp(dp) - 1); Write8((ushort)(DpBase + dp), (byte)v); Write8((ushort)(DpBase + (byte)(dp + 1)), (byte)(v >> 8)); SetNZ16(v); return 6; } // DECW
                case 0x7A: // ADDW YA,dp
                {
                    ushort ya = (ushort)(a | (y << 8));
                    ushort op2 = Read16Dp(Fetch8());
                    int sum = ya + op2;
                    if(sum > 0xFFFF) psw |= FlagC; else psw &= unchecked((byte)~FlagC);
                    if(((~(ya ^ op2) & (ya ^ sum)) & 0x8000) != 0) psw |= FlagV; else psw &= unchecked((byte)~FlagV);
                    if((((ya & 0xFFF) + (op2 & 0xFFF)) & 0x1000) != 0) psw |= FlagH; else psw &= unchecked((byte)~FlagH);
                    a = (byte)sum; y = (byte)(sum >> 8);
                    SetNZ16((ushort)sum);
                    return 5;
                }
                case 0x9A: // SUBW YA,dp
                {
                    ushort ya = (ushort)(a | (y << 8));
                    ushort op2 = Read16Dp(Fetch8());
                    int diff = ya - op2;
                    if(diff >= 0) psw |= FlagC; else psw &= unchecked((byte)~FlagC);
                    if((((ya ^ op2) & (ya ^ diff)) & 0x8000) != 0) psw |= FlagV; else psw &= unchecked((byte)~FlagV);
                    a = (byte)diff; y = (byte)(diff >> 8);
                    SetNZ16((ushort)diff);
                    return 5;
                }
                case 0x5A: // CMPW YA,dp
                {
                    ushort ya = (ushort)(a | (y << 8));
                    ushort op2 = Read16Dp(Fetch8());
                    int diff = ya - op2;
                    if(diff >= 0) psw |= FlagC; else psw &= unchecked((byte)~FlagC);
                    SetNZ16((ushort)diff);
                    return 4;
                }

                // Shifts / Inc / Dec
                case 0x1C: a = Asl(a); return 2;
                case 0x0B: { ushort ad = DpAddr(); Write8(ad, Asl(Read8(ad))); return 4; }
                case 0x1B: { ushort ad = DpXAddr(); Write8(ad, Asl(Read8(ad))); return 5; }
                case 0x0C: { ushort ad = Fetch16(); Write8(ad, Asl(Read8(ad))); return 5; }
                case 0x5C: a = Lsr(a); return 2;
                case 0x4B: { ushort ad = DpAddr(); Write8(ad, Lsr(Read8(ad))); return 4; }
                case 0x5B: { ushort ad = DpXAddr(); Write8(ad, Lsr(Read8(ad))); return 5; }
                case 0x4C: { ushort ad = Fetch16(); Write8(ad, Lsr(Read8(ad))); return 5; }
                case 0x3C: a = Rol(a); return 2;
                case 0x2B: { ushort ad = DpAddr(); Write8(ad, Rol(Read8(ad))); return 4; }
                case 0x3B: { ushort ad = DpXAddr(); Write8(ad, Rol(Read8(ad))); return 5; }
                case 0x2C: { ushort ad = Fetch16(); Write8(ad, Rol(Read8(ad))); return 5; }
                case 0x7C: a = Ror(a); return 2;
                case 0x6B: { ushort ad = DpAddr(); Write8(ad, Ror(Read8(ad))); return 4; }
                case 0x7B: { ushort ad = DpXAddr(); Write8(ad, Ror(Read8(ad))); return 5; }
                case 0x6C: { ushort ad = Fetch16(); Write8(ad, Ror(Read8(ad))); return 5; }

                case 0xBC: a++; SetNZ(a); return 2;
                case 0xAB: { ushort ad = DpAddr(); byte v = (byte)(Read8(ad) + 1); Write8(ad, v); SetNZ(v); return 4; }
                case 0xBB: { ushort ad = DpXAddr(); byte v = (byte)(Read8(ad) + 1); Write8(ad, v); SetNZ(v); return 5; }
                case 0xAC: { ushort ad = Fetch16(); byte v = (byte)(Read8(ad) + 1); Write8(ad, v); SetNZ(v); return 5; }
                case 0x3D: x++; SetNZ(x); return 2;
                case 0xFC: y++; SetNZ(y); return 2;

                case 0x9C: a--; SetNZ(a); return 2;
                case 0x8B: { ushort ad = DpAddr(); byte v = (byte)(Read8(ad) - 1); Write8(ad, v); SetNZ(v); return 4; }
                case 0x9B: { ushort ad = DpXAddr(); byte v = (byte)(Read8(ad) - 1); Write8(ad, v); SetNZ(v); return 5; }
                case 0x8C: { ushort ad = Fetch16(); byte v = (byte)(Read8(ad) - 1); Write8(ad, v); SetNZ(v); return 5; }
                case 0x1D: x--; SetNZ(x); return 2;
                case 0xDC: y--; SetNZ(y); return 2;

                case 0x9F: a = (byte)((a >> 4) | (a << 4)); SetNZ(a); return 5; // XCN
                case 0xCF: { ushort prod = (ushort)(y * a); a = (byte)prod; y = (byte)(prod >> 8); SetNZ(y); return 9; } // MUL YA
                case 0x9E: // DIV YA,X (exact Sony SPC700 hardware algorithm)
                {
                    int ya = a | (y << 8);
                    if((y & 0x0F) >= (x & 0x0F)) psw |= FlagH; else psw &= unchecked((byte)~FlagH);
                    if(y >= x) psw |= FlagV; else psw &= unchecked((byte)~FlagV);
                    if(y < (x << 1))
                    {
                        a = (byte)(ya / x);
                        y = (byte)(ya % x);
                    }
                    else
                    {
                        a = (byte)(255 - (ya - (x << 9)) / (256 - x));
                        y = (byte)(x + (ya - (x << 9)) % (256 - x));
                    }
                    SetNZ(a);
                    return 12;
                }

                // Branches & Jumps
                case 0x2F: return Branch(true);
                case 0xF0: return Branch((psw & FlagZ) != 0);
                case 0xD0: return Branch((psw & FlagZ) == 0);
                case 0xB0: return Branch((psw & FlagC) != 0);
                case 0x90: return Branch((psw & FlagC) == 0);
                case 0x70: return Branch((psw & FlagV) != 0);
                case 0x50: return Branch((psw & FlagV) == 0);
                case 0x30: return Branch((psw & FlagN) != 0);
                case 0x10: return Branch((psw & FlagN) == 0);
                case 0x2E: return Branch(a != Read8(DpAddr())) + 3;  // CBNE dp,rel
                case 0xDE: return Branch(a != Read8(DpXAddr())) + 4; // CBNE dp+X,rel
                case 0x6E: { ushort ad = DpAddr(); byte v = (byte)(Read8(ad) - 1); Write8(ad, v); return Branch(v != 0) + 3; } // DBNZ dp,rel
                case 0xFE: y--; return Branch(y != 0) + 2; // DBNZ Y,rel

                case 0x5F: pc = Fetch16(); return 3; // JMP abs
                case 0x1F: pc = Read16((ushort)(Fetch16() + x)); return 6; // JMP [!abs+X]
                case 0x3F: { ushort t = Fetch16(); Push16(pc); pc = t; return 8; } // CALL
                case 0x4F: { byte u = Fetch8(); Push16(pc); pc = (ushort)(0xFF00 | u); return 6; } // PCALL
                case 0x6F: pc = Pull16(); return 5; // RET
                case 0x7F: psw = Pull8(); pc = Pull16(); return 6; // RETI

                // Stack
                case 0x2D: Push8(a); return 4;
                case 0x4D: Push8(x); return 4;
                case 0x6D: Push8(y); return 4;
                case 0x0D: Push8(psw); return 4;
                case 0xAE: a = Pull8(); return 4;
                case 0xCE: x = Pull8(); return 4;
                case 0xEE: y = Pull8(); return 4;
                case 0x8E: psw = Pull8(); return 4;

                // PSW Flags
                case 0x60: psw &= unchecked((byte)~FlagC); return 2;
                case 0x80: psw |= FlagC; return 2;
                case 0xED: psw ^= FlagC; return 3;
                case 0xE0: psw &= unchecked((byte)~(FlagV | FlagH)); return 2;
                case 0x20: psw &= unchecked((byte)~FlagP); return 2;
                case 0x40: psw |= FlagP; return 2;
                case 0xA0: psw |= FlagI; return 3;
                case 0xC0: psw &= unchecked((byte)~FlagI); return 3;

                // TSET1 / TCLR1
                case 0x0E: { ushort ad = Fetch16(); byte v = Read8(ad); SetNZ((byte)(a - v)); Write8(ad, (byte)(v | a)); return 6; }
                case 0x4E: { ushort ad = Fetch16(); byte v = Read8(ad); SetNZ((byte)(a - v)); Write8(ad, (byte)(v & ~a)); return 6; }

                // 1-bit C operations (mem.bit)
                case 0x0A: case 0x2A: case 0x4A: case 0x6A: case 0x8A: case 0xAA: case 0xCA: case 0xEA:
                {
                    ushort raw = Fetch16();
                    ushort ad = (ushort)(raw & 0x1FFF);
                    int bit = raw >> 13;
                    bool m = ((Read8(ad) >> bit) & 1) != 0;
                    bool c = (psw & FlagC) != 0;
                    switch(op)
                    {
                        case 0x0A: c = c || m; break;
                        case 0x2A: c = c || !m; break;
                        case 0x4A: c = c && m; break;
                        case 0x6A: c = c && !m; break;
                        case 0x8A: c = c ^ m; break;
                        case 0xAA: c = m; break;
                        case 0xCA: { byte v = Read8(ad); Write8(ad, c ? (byte)(v | (1 << bit)) : (byte)(v & ~(1 << bit))); break; }
                        case 0xEA: { byte v = Read8(ad); Write8(ad, (byte)(v ^ (1 << bit))); break; }
                    }
                    if(op != 0xCA && op != 0xEA)
                    {
                        if(c) psw |= FlagC; else psw &= unchecked((byte)~FlagC);
                    }
                    return 4;
                }

                case 0xDF: // DAA
                {
                    if((psw & FlagC) != 0 || a > 0x99) { a += 0x60; psw |= FlagC; }
                    if((psw & FlagH) != 0 || (a & 0x0F) > 0x09) a += 0x06;
                    SetNZ(a);
                    return 3;
                }
                case 0xBE: // DAS
                {
                    if((psw & FlagC) == 0 || a > 0x99) { a -= 0x60; psw &= unchecked((byte)~FlagC); }
                    if((psw & FlagH) == 0 || (a & 0x0F) > 0x09) a -= 0x06;
                    SetNZ(a);
                    return 3;
                }
                case 0x0F: Push16(pc); Push8(psw); psw = (byte)((psw | FlagB) & ~FlagI); pc = Read16(0xFFDE); return 8; // BRK
                case 0xEF: sleeping = true; return 3; // SLEEP
                case 0xFF: stopped = true; return 3;  // STOP
                default: return 2;
            }
        }
    }
}
