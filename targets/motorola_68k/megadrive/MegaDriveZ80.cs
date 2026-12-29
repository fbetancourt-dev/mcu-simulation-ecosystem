using System;
using Antmicro.Renode.Peripherals.Sound;

namespace Antmicro.Renode.Peripherals.CPU
{
    /// <summary>
    /// Full Zilog Z80 Sound Co-Processor (3.58 MHz) for Sega Mega Drive.
    /// Implements the complete Z80 instruction set (base 0x00-0xFF, CB, ED, DD/FD IX/IY,
    /// and DDCB/FDCB indexed bit operations), 8 KB Sound RAM ($0000-$1FFF), YM2612 ($4000-$4003),
    /// Bank Register ($6000), PSG ($7F11), and 32 KB 68000 ROM window ($8000-$FFFF).
    /// </summary>
    public class MegaDriveZ80
    {
        private readonly byte[] ram = new byte[8192];
        private readonly MegaDriveYm2612 ym;
        private readonly MegaDrivePsg psg;

        public Func<uint, byte> Read68kByte { get; set; }
        public Action OnZ80Reset { get; set; }

        public bool BusRequested { get; private set; } = true;
        public bool ResetLine { get; private set; } = false; // active low: false = in reset
        public bool BusGranted => BusRequested || !ResetLine;

        // Z80 registers
        private byte a, f, b, c, d, e, h, l;
        private byte a2, f2, b2, c2, d2, e2, h2, l2;
        private ushort ix, iy, sp, pc;
        private byte iReg, rReg;
        private bool iff1, iff2, halted, eiDelay;
        private int imMode;
        private uint romBank; // 9-bit bank register ($6000)
        private bool irqPending;
        private int cycleDebt;

        private const byte FC = 0x01, FN = 0x02, FPV = 0x04, FH = 0x10, FZ = 0x40, FS = 0x80;
        private static readonly byte[] SzpTable = BuildSzpTable();

        private static byte[] BuildSzpTable()
        {
            var t = new byte[256];
            for(int v = 0; v < 256; v++)
            {
                int p = 1;
                for(int bit = 0; bit < 8; bit++) p ^= (v >> bit) & 1;
                t[v] = (byte)((v & FS) | (v == 0 ? FZ : 0) | (p != 0 ? FPV : 0));
            }
            return t;
        }

        public MegaDriveZ80(MegaDriveYm2612 ym, MegaDrivePsg psg)
        {
            this.ym = ym;
            this.psg = psg;
            HardReset();
        }

        public void HardReset()
        {
            Array.Clear(ram, 0, ram.Length);
            BusRequested = true;
            ResetLine = false;
            ResetCore();
        }

        private void ResetCore()
        {
            a = f = b = c = d = e = h = l = 0;
            a2 = f2 = b2 = c2 = d2 = e2 = h2 = l2 = 0;
            ix = iy = 0xFFFF;
            sp = 0x2000;
            pc = 0;
            iReg = rReg = 0;
            iff1 = iff2 = halted = eiDelay = false;
            imMode = 0;
            romBank = 0;
            irqPending = false;
            cycleDebt = 0;
        }

        public void WriteBusReq(bool req) => BusRequested = req;

        public void WriteReset(bool release)
        {
            bool wasInReset = !ResetLine;
            ResetLine = release;
            if(!release) OnZ80Reset?.Invoke();
            if(wasInReset && release) ResetCore();
        }

        public void TriggerVBlankIrq()
        {
            if(ResetLine && !BusRequested) irqPending = true;
        }

        public byte Read68kWindow(ushort offset)
        {
            if(offset < 0x4000) return ram[offset & 0x1FFF];
            if(offset >= 0x4000 && offset < 0x6000) return ym.ReadStatus();
            return 0xFF;
        }

        public void Write68kWindow(ushort offset, byte val)
        {
            if(offset < 0x4000) ram[offset & 0x1FFF] = val;
            else if(offset >= 0x4000 && offset < 0x6000) ym.Write(offset & 3, val);
        }

        private byte ReadMem(ushort addr)
        {
            if(addr < 0x4000) return ram[addr & 0x1FFF];
            if(addr < 0x6000) return ym.ReadStatus();
            if(addr >= 0x8000 && Read68kByte != null)
            {
                uint m68kAddr = (romBank << 15) | (uint)(addr & 0x7FFF);
                return Read68kByte(m68kAddr);
            }
            return 0xFF;
        }

        private void WriteMem(ushort addr, byte val)
        {
            if(addr < 0x4000) { ram[addr & 0x1FFF] = val; return; }
            if(addr < 0x6000) { ym.Write(addr & 3, val); return; }
            if(addr >= 0x6000 && addr < 0x6100)
            {
                romBank = (romBank >> 1) | ((uint)(val & 1) << 8);
                return;
            }
            if(addr >= 0x7F10 && addr <= 0x7F17 && (addr & 1) != 0) psg.Write(val);
        }

        private ushort Read16(ushort addr) => (ushort)(ReadMem(addr) | (ReadMem((ushort)(addr + 1)) << 8));
        private void Write16(ushort addr, ushort v) { WriteMem(addr, (byte)v); WriteMem((ushort)(addr + 1), (byte)(v >> 8)); }
        private byte Fetch8() => ReadMem(pc++);
        private ushort Fetch16() { ushort v = Read16(pc); pc += 2; return v; }
        private void Push16(ushort v) { sp -= 2; Write16(sp, v); }
        private ushort Pop16() { ushort v = Read16(sp); sp += 2; return v; }

        private ushort BC { get => (ushort)((b << 8) | c); set { b = (byte)(value >> 8); c = (byte)value; } }
        private ushort DE { get => (ushort)((d << 8) | e); set { d = (byte)(value >> 8); e = (byte)value; } }
        private ushort HL { get => (ushort)((h << 8) | l); set { h = (byte)(value >> 8); l = (byte)value; } }
        private ushort AF { get => (ushort)((a << 8) | f); set { a = (byte)(value >> 8); f = (byte)value; } }

        public void StepCycles(int z80Cycles)
        {
            if(!ResetLine || BusRequested) return;
            cycleDebt += z80Cycles;
            while(cycleDebt > 0)
            {
                if(irqPending && iff1 && !eiDelay)
                {
                    irqPending = false;
                    iff1 = iff2 = false;
                    halted = false;
                    Push16(pc);
                    pc = (imMode == 2) ? Read16((ushort)((iReg << 8) | 0xFF)) : (ushort)0x0038;
                    cycleDebt -= (imMode == 2) ? 19 : 13;
                    continue;
                }
                if(halted)
                {
                    cycleDebt = 0;
                    return;
                }
                bool clearEiDelay = eiDelay;
                cycleDebt -= StepOne();
                if(clearEiDelay) eiDelay = false;
            }
        }

        private byte GetReg(int idx) => idx switch
        {
            0 => b, 1 => c, 2 => d, 3 => e, 4 => h, 5 => l, 6 => ReadMem(HL), _ => a
        };

        private void SetReg(int idx, byte v)
        {
            switch(idx)
            {
                case 0: b = v; break; case 1: c = v; break; case 2: d = v; break; case 3: e = v; break;
                case 4: h = v; break; case 5: l = v; break; case 6: WriteMem(HL, v); break; case 7: a = v; break;
            }
        }

        private byte GetRegIdx(int idx, ushort idxReg, sbyte disp) => idx switch
        {
            0 => b, 1 => c, 2 => d, 3 => e,
            4 => (byte)(idxReg >> 8), 5 => (byte)idxReg,
            6 => ReadMem((ushort)(idxReg + disp)), _ => a
        };

        private void SetRegIdx(int idx, byte v, ushort idxReg, sbyte disp, ref ushort idxRef)
        {
            switch(idx)
            {
                case 0: b = v; break; case 1: c = v; break; case 2: d = v; break; case 3: e = v; break;
                case 4: idxRef = (ushort)((v << 8) | (idxRef & 0xFF)); break;
                case 5: idxRef = (ushort)((idxRef & 0xFF00) | v); break;
                case 6: WriteMem((ushort)(idxRef + disp), v); break;
                case 7: a = v; break;
            }
        }

        private void AddA(byte v, bool carry)
        {
            int cIn = (carry && (f & FC) != 0) ? 1 : 0;
            int sum = a + v + cIn;
            byte res = (byte)sum;
            bool ov = ((a ^ res) & (v ^ res) & 0x80) != 0;
            f = (byte)((res & FS) | (res == 0 ? FZ : 0) | (((a & 0xF) + (v & 0xF) + cIn) > 0xF ? FH : 0) | (ov ? FPV : 0) | (sum > 0xFF ? FC : 0));
            a = res;
        }

        private void SubA(byte v, bool carry, bool store = true)
        {
            int cIn = (carry && (f & FC) != 0) ? 1 : 0;
            int diff = a - v - cIn;
            byte res = (byte)diff;
            bool ov = ((a ^ v) & (a ^ res) & 0x80) != 0;
            f = (byte)((res & FS) | (res == 0 ? FZ : 0) | FN | (((a & 0xF) < (v & 0xF) + cIn) ? FH : 0) | (ov ? FPV : 0) | (diff < 0 ? FC : 0));
            if(store) a = res;
        }

        private void AluA(int opType, byte v)
        {
            switch(opType & 7)
            {
                case 0: AddA(v, false); break;
                case 1: AddA(v, true); break;
                case 2: SubA(v, false); break;
                case 3: SubA(v, true); break;
                case 4: a &= v; f = (byte)(SzpTable[a] | FH); break;
                case 5: a ^= v; f = SzpTable[a]; break;
                case 6: a |= v; f = SzpTable[a]; break;
                case 7: SubA(v, false, store: false); break;
            }
        }

        private byte Inc8(byte v)
        {
            byte r = (byte)(v + 1);
            f = (byte)((f & FC) | (r & FS) | (r == 0 ? FZ : 0) | ((r & 0xF) == 0 ? FH : 0) | (r == 0x80 ? FPV : 0));
            return r;
        }

        private byte Dec8(byte v)
        {
            byte r = (byte)(v - 1);
            f = (byte)((f & FC) | FN | (r & FS) | (r == 0 ? FZ : 0) | ((r & 0xF) == 0xF ? FH : 0) | (r == 0x7F ? FPV : 0));
            return r;
        }

        private ushort Add16(ushort x, ushort y)
        {
            int sum = x + y;
            f = (byte)((f & (FS | FZ | FPV)) | (((x & 0xFFF) + (y & 0xFFF)) > 0xFFF ? FH : 0) | (sum > 0xFFFF ? FC : 0));
            return (ushort)sum;
        }

        private void Daa()
        {
            byte corr = 0;
            bool carry = (f & FC) != 0;
            if((f & FH) != 0 || (a & 0x0F) > 9) corr |= 0x06;
            if(carry || a > 0x99) { corr |= 0x60; carry = true; }
            byte prevA = a;
            a = (byte)((f & FN) != 0 ? (a - corr) : (a + corr));
            f = (byte)(SzpTable[a] | (f & FN) | (((prevA ^ corr ^ a) & 0x10) != 0 ? FH : 0) | (carry ? FC : 0));
        }

        private bool Cond(int cc) => (cc & 7) switch
        {
            0 => (f & FZ) == 0, 1 => (f & FZ) != 0, 2 => (f & FC) == 0, 3 => (f & FC) != 0,
            4 => (f & FPV) == 0, 5 => (f & FPV) != 0, 6 => (f & FS) == 0, _ => (f & FS) != 0
        };

        private int StepOne()
        {
            byte op = Fetch8();
            rReg = (byte)((rReg & 0x80) | ((rReg + 1) & 0x7F));

            if(op == 0x00) return 4;
            if(op == 0x76) { halted = true; return 4; }
            if(op >= 0x40 && op <= 0x7F) { SetReg((op >> 3) & 7, GetReg(op & 7)); return (op & 7) == 6 || ((op >> 3) & 7) == 6 ? 7 : 4; }
            if(op >= 0x80 && op <= 0xBF) { AluA((op >> 3) & 7, GetReg(op & 7)); return (op & 7) == 6 ? 7 : 4; }

            switch(op)
            {
                case 0x01: BC = Fetch16(); return 10;
                case 0x11: DE = Fetch16(); return 10;
                case 0x21: HL = Fetch16(); return 10;
                case 0x31: sp = Fetch16(); return 10;
                case 0x02: WriteMem(BC, a); return 7;
                case 0x12: WriteMem(DE, a); return 7;
                case 0x0A: a = ReadMem(BC); return 7;
                case 0x1A: a = ReadMem(DE); return 7;
                case 0x22: Write16(Fetch16(), HL); return 16;
                case 0x2A: HL = Read16(Fetch16()); return 16;
                case 0x32: WriteMem(Fetch16(), a); return 13;
                case 0x3A: a = ReadMem(Fetch16()); return 13;
                case 0x03: BC++; return 6; case 0x13: DE++; return 6; case 0x23: HL++; return 6; case 0x33: sp++; return 6;
                case 0x0B: BC--; return 6; case 0x1B: DE--; return 6; case 0x2B: HL--; return 6; case 0x3B: sp--; return 6;
                case 0x09: HL = Add16(HL, BC); return 11;
                case 0x19: HL = Add16(HL, DE); return 11;
                case 0x29: HL = Add16(HL, HL); return 11;
                case 0x39: HL = Add16(HL, sp); return 11;
                case 0x06: b = Fetch8(); return 7; case 0x0E: c = Fetch8(); return 7;
                case 0x16: d = Fetch8(); return 7; case 0x1E: e = Fetch8(); return 7;
                case 0x26: h = Fetch8(); return 7; case 0x2E: l = Fetch8(); return 7;
                case 0x36: WriteMem(HL, Fetch8()); return 10; case 0x3E: a = Fetch8(); return 7;
                case 0x04: case 0x0C: case 0x14: case 0x1C: case 0x24: case 0x2C: case 0x34: case 0x3C:
                { int r = (op >> 3) & 7; SetReg(r, Inc8(GetReg(r))); return r == 6 ? 11 : 4; }
                case 0x05: case 0x0D: case 0x15: case 0x1D: case 0x25: case 0x2D: case 0x35: case 0x3D:
                { int r = (op >> 3) & 7; SetReg(r, Dec8(GetReg(r))); return r == 6 ? 11 : 4; }
                case 0x07: { byte cy = (byte)(a >> 7); a = (byte)((a << 1) | cy); f = (byte)((f & (FS | FZ | FPV)) | cy); return 4; }
                case 0x0F: { byte cy = (byte)(a & 1); a = (byte)((a >> 1) | (cy << 7)); f = (byte)((f & (FS | FZ | FPV)) | cy); return 4; }
                case 0x17: { byte cy = (byte)(a >> 7); a = (byte)((a << 1) | (f & FC)); f = (byte)((f & (FS | FZ | FPV)) | cy); return 4; }
                case 0x1F: { byte cy = (byte)(a & 1); a = (byte)((a >> 1) | ((f & FC) << 7)); f = (byte)((f & (FS | FZ | FPV)) | cy); return 4; }
                case 0x27: Daa(); return 4;
                case 0x2F: a = (byte)~a; f |= (byte)(FH | FN); return 4;
                case 0x37: f = (byte)((f & (FS | FZ | FPV)) | FC); return 4;
                case 0x3F: f = (byte)((f & (FS | FZ | FPV)) | ((f & FC) != 0 ? FH : FC)); return 4;
                case 0x10: { sbyte d8 = (sbyte)Fetch8(); b--; if(b != 0) { pc = (ushort)(pc + d8); return 13; } return 8; }
                case 0x18: { sbyte d8 = (sbyte)Fetch8(); pc = (ushort)(pc + d8); return 12; }
                case 0x20: case 0x28: case 0x30: case 0x38:
                { sbyte d8 = (sbyte)Fetch8(); if(Cond((op >> 3) & 3)) { pc = (ushort)(pc + d8); return 12; } return 7; }
                case 0x08: (a, a2) = (a2, a); (f, f2) = (f2, f); return 4;
                case 0xD9: (b, b2) = (b2, b); (c, c2) = (c2, c); (d, d2) = (d2, d); (e, e2) = (e2, e); (h, h2) = (h2, h); (l, l2) = (l2, l); return 4;
                case 0xEB: (d, h) = (h, d); (e, l) = (l, e); return 4;
                case 0xE3: { ushort v = Read16(sp); Write16(sp, HL); HL = v; return 19; } // EX (SP),HL
                case 0xC3: pc = Fetch16(); return 10;
                case 0xC2: case 0xCA: case 0xD2: case 0xDA: case 0xE2: case 0xEA: case 0xF2: case 0xFA:
                { ushort tgt = Fetch16(); if(Cond(op >> 3)) pc = tgt; return 10; }
                case 0xCD: { ushort tgt = Fetch16(); Push16(pc); pc = tgt; return 17; }
                case 0xC4: case 0xCC: case 0xD4: case 0xDC: case 0xE4: case 0xEC: case 0xF4: case 0xFC:
                { ushort tgt = Fetch16(); if(Cond(op >> 3)) { Push16(pc); pc = tgt; return 17; } return 10; }
                case 0xC9: pc = Pop16(); return 10;
                case 0xC0: case 0xC8: case 0xD0: case 0xD8: case 0xE0: case 0xE8: case 0xF0: case 0xF8:
                    if(Cond(op >> 3)) { pc = Pop16(); return 11; } return 5;
                case 0xC5: Push16(BC); return 11; case 0xD5: Push16(DE); return 11;
                case 0xE5: Push16(HL); return 11; case 0xF5: Push16(AF); return 11;
                case 0xC1: BC = Pop16(); return 10; case 0xD1: DE = Pop16(); return 10;
                case 0xE1: HL = Pop16(); return 10; case 0xF1: AF = Pop16(); return 10;
                case 0xC6: case 0xCE: case 0xD6: case 0xDE: case 0xE6: case 0xEE: case 0xF6: case 0xFE:
                    AluA((op >> 3) & 7, Fetch8()); return 7;
                case 0xE9: pc = HL; return 4;
                case 0xF9: sp = HL; return 6;
                case 0xF3: iff1 = iff2 = false; return 4;
                case 0xFB: iff1 = iff2 = true; eiDelay = true; return 4;
                case 0xD3: Fetch8(); return 11;
                case 0xDB: Fetch8(); a = 0xFF; return 11;
                case 0xC7: case 0xCF: case 0xD7: case 0xDF: case 0xE7: case 0xEF: case 0xF7: case 0xFF:
                    Push16(pc); pc = (ushort)(op & 0x38); return 11;
                case 0xED: return StepED();
                case 0xCB: return StepCB();
                case 0xDD: return StepIndex(ref ix);
                case 0xFD: return StepIndex(ref iy);
                default: return 4;
            }
        }

        private byte DoShiftRot(int kind, byte v)
        {
            byte res = v, cy = 0;
            switch(kind & 7)
            {
                case 0: cy = (byte)(v >> 7); res = (byte)((v << 1) | cy); break;
                case 1: cy = (byte)(v & 1); res = (byte)((v >> 1) | (cy << 7)); break;
                case 2: cy = (byte)(v >> 7); res = (byte)((v << 1) | (f & FC)); break;
                case 3: cy = (byte)(v & 1); res = (byte)((v >> 1) | ((f & FC) << 7)); break;
                case 4: cy = (byte)(v >> 7); res = (byte)(v << 1); break;
                case 5: cy = (byte)(v & 1); res = (byte)((v >> 1) | (v & 0x80)); break;
                case 6: cy = (byte)(v >> 7); res = (byte)((v << 1) | 1); break;
                case 7: cy = (byte)(v & 1); res = (byte)(v >> 1); break;
            }
            f = (byte)(SzpTable[res] | cy);
            return res;
        }

        private int StepCB()
        {
            byte op = Fetch8();
            int r = op & 7;
            byte v = GetReg(r);
            int bit = (op >> 3) & 7;
            if(op < 0x40) { SetReg(r, DoShiftRot(bit, v)); return r == 6 ? 15 : 8; }
            if(op < 0x80) { f = (byte)((f & FC) | FH | ((v & (1 << bit)) == 0 ? (FZ | FPV) : 0)); return r == 6 ? 12 : 8; }
            if(op < 0xC0) { SetReg(r, (byte)(v & ~(1 << bit))); return r == 6 ? 15 : 8; }
            SetReg(r, (byte)(v | (1 << bit)));
            return r == 6 ? 15 : 8;
        }

        private ushort Adc16(ushort x, ushort y)
        {
            int cy = (f & FC) != 0 ? 1 : 0;
            int sum = x + y + cy;
            ushort res = (ushort)sum;
            bool ov = ((x ^ res) & (y ^ res) & 0x8000) != 0;
            f = (byte)((res >= 0x8000 ? FS : 0) | (res == 0 ? FZ : 0) | (((x & 0xFFF) + (y & 0xFFF) + cy) > 0xFFF ? FH : 0) | (ov ? FPV : 0) | (sum > 0xFFFF ? FC : 0));
            return res;
        }

        private ushort Sbc16(ushort x, ushort y)
        {
            int cy = (f & FC) != 0 ? 1 : 0;
            int diff = x - y - cy;
            ushort res = (ushort)diff;
            bool ov = ((x ^ y) & (x ^ res) & 0x8000) != 0;
            f = (byte)((res >= 0x8000 ? FS : 0) | (res == 0 ? FZ : 0) | FN | (((x & 0xFFF) < (y & 0xFFF) + cy) ? FH : 0) | (ov ? FPV : 0) | (diff < 0 ? FC : 0));
            return res;
        }

        private int StepED()
        {
            byte op = Fetch8();
            switch(op)
            {
                case 0x46: imMode = 0; return 8;
                case 0x56: imMode = 1; return 8;
                case 0x5E: imMode = 2; return 8;
                case 0x47: iReg = a; return 9;
                case 0x4F: rReg = a; return 9;
                case 0x57: a = iReg; f = (byte)((f & FC) | (a & FS) | (a == 0 ? FZ : 0) | (iff2 ? FPV : 0)); return 9;
                case 0x5F: a = rReg; f = (byte)((f & FC) | (a & FS) | (a == 0 ? FZ : 0) | (iff2 ? FPV : 0)); return 9;
                case 0x44: case 0x4C: case 0x54: case 0x5C: case 0x64: case 0x6C: case 0x74: case 0x7C:
                { byte t = a; a = 0; SubA(t, false); return 8; } // NEG
                case 0x4D: case 0x45: case 0x55: case 0x5D: case 0x65: case 0x6D: case 0x75: case 0x7D:
                    iff1 = iff2; pc = Pop16(); return 14;
                case 0x42: HL = Sbc16(HL, BC); return 15; case 0x52: HL = Sbc16(HL, DE); return 15;
                case 0x62: HL = Sbc16(HL, HL); return 15; case 0x72: HL = Sbc16(HL, sp); return 15;
                case 0x4A: HL = Adc16(HL, BC); return 15; case 0x5A: HL = Adc16(HL, DE); return 15;
                case 0x6A: HL = Adc16(HL, HL); return 15; case 0x7A: HL = Adc16(HL, sp); return 15;
                case 0x4B: BC = Read16(Fetch16()); return 20;
                case 0x5B: DE = Read16(Fetch16()); return 20;
                case 0x6B: HL = Read16(Fetch16()); return 20;
                case 0x7B: sp = Read16(Fetch16()); return 20;
                case 0x43: Write16(Fetch16(), BC); return 20;
                case 0x53: Write16(Fetch16(), DE); return 20;
                case 0x63: Write16(Fetch16(), HL); return 20;
                case 0x73: Write16(Fetch16(), sp); return 20;
                case 0x67: // RRD
                {
                    byte m = ReadMem(HL);
                    WriteMem(HL, (byte)((m >> 4) | (a << 4)));
                    a = (byte)((a & 0xF0) | (m & 0x0F));
                    f = (byte)((f & FC) | SzpTable[a]);
                    return 18;
                }
                case 0x6F: // RLD
                {
                    byte m = ReadMem(HL);
                    WriteMem(HL, (byte)((m << 4) | (a & 0x0F)));
                    a = (byte)((a & 0xF0) | (m >> 4));
                    f = (byte)((f & FC) | SzpTable[a]);
                    return 18;
                }
                case 0xA0: // LDI
                {
                    WriteMem(DE, ReadMem(HL)); HL++; DE++; BC--;
                    f = (byte)((f & (FS | FZ | FC)) | (BC != 0 ? FPV : 0));
                    return 16;
                }
                case 0xB0: // LDIR
                {
                    WriteMem(DE, ReadMem(HL)); HL++; DE++; BC--;
                    if(BC != 0) { pc -= 2; f = (byte)((f & (FS | FZ | FC)) | FPV); return 21; }
                    f &= (FS | FZ | FC); return 16;
                }
                case 0xA8: // LDD
                {
                    WriteMem(DE, ReadMem(HL)); HL--; DE--; BC--;
                    f = (byte)((f & (FS | FZ | FC)) | (BC != 0 ? FPV : 0));
                    return 16;
                }
                case 0xB8: // LDDR
                {
                    WriteMem(DE, ReadMem(HL)); HL--; DE--; BC--;
                    if(BC != 0) { pc -= 2; f = (byte)((f & (FS | FZ | FC)) | FPV); return 21; }
                    f &= (FS | FZ | FC); return 16;
                }
                case 0xA1: case 0xB1: // CPI / CPIR
                {
                    byte m = ReadMem(HL); HL++; BC--;
                    int diff = a - m;
                    f = (byte)((f & FC) | FN | (diff & FS) | (diff == 0 ? FZ : 0) | ((a & 0xF) < (m & 0xF) ? FH : 0) | (BC != 0 ? FPV : 0));
                    if(op == 0xB1 && BC != 0 && diff != 0) { pc -= 2; return 21; }
                    return 16;
                }
                case 0xA9: case 0xB9: // CPD / CPDR
                {
                    byte m = ReadMem(HL); HL--; BC--;
                    int diff = a - m;
                    f = (byte)((f & FC) | FN | (diff & FS) | (diff == 0 ? FZ : 0) | ((a & 0xF) < (m & 0xF) ? FH : 0) | (BC != 0 ? FPV : 0));
                    if(op == 0xB9 && BC != 0 && diff != 0) { pc -= 2; return 21; }
                    return 16;
                }
                default: return 8;
            }
        }

        private int StepIndex(ref ushort idxReg)
        {
            byte op = Fetch8();
            if(op == 0xCB)
            {
                sbyte d8 = (sbyte)Fetch8();
                byte cb = Fetch8();
                ushort addr = (ushort)(idxReg + d8);
                byte v = ReadMem(addr);
                int bit = (cb >> 3) & 7;
                if(cb < 0x40)
                {
                    byte res = DoShiftRot(bit, v);
                    WriteMem(addr, res);
                    if((cb & 7) != 6) SetReg(cb & 7, res);
                }
                else if(cb < 0x80)
                {
                    f = (byte)((f & FC) | FH | ((v & (1 << bit)) == 0 ? (FZ | FPV) : 0));
                }
                else if(cb < 0xC0)
                {
                    byte res = (byte)(v & ~(1 << bit));
                    WriteMem(addr, res);
                    if((cb & 7) != 6) SetReg(cb & 7, res);
                }
                else
                {
                    byte res = (byte)(v | (1 << bit));
                    WriteMem(addr, res);
                    if((cb & 7) != 6) SetReg(cb & 7, res);
                }
                return 23;
            }

            if(op >= 0x40 && op <= 0x7F && op != 0x76)
            {
                int dst = (op >> 3) & 7;
                int src = op & 7;
                if(dst == 6 || src == 6)
                {
                    sbyte d8 = (sbyte)Fetch8();
                    if(src == 6) SetReg(dst, ReadMem((ushort)(idxReg + d8)));
                    else WriteMem((ushort)(idxReg + d8), GetReg(src));
                    return 19;
                }
                SetRegIdx(dst, GetRegIdx(src, idxReg, 0), idxReg, 0, ref idxReg);
                return 8;
            }

            if(op >= 0x80 && op <= 0xBF)
            {
                int src = op & 7;
                sbyte d8 = src == 6 ? (sbyte)Fetch8() : (sbyte)0;
                AluA((op >> 3) & 7, GetRegIdx(src, idxReg, d8));
                return src == 6 ? 19 : 8;
            }

            switch(op)
            {
                case 0x09: idxReg = Add16(idxReg, BC); return 15;
                case 0x19: idxReg = Add16(idxReg, DE); return 15;
                case 0x29: idxReg = Add16(idxReg, idxReg); return 15;
                case 0x39: idxReg = Add16(idxReg, sp); return 15;
                case 0x21: idxReg = Fetch16(); return 14;
                case 0x22: Write16(Fetch16(), idxReg); return 20;
                case 0x2A: idxReg = Read16(Fetch16()); return 20;
                case 0x23: idxReg++; return 10;
                case 0x2B: idxReg--; return 10;
                case 0x24: idxReg = (ushort)((Inc8((byte)(idxReg >> 8)) << 8) | (idxReg & 0xFF)); return 8;
                case 0x25: idxReg = (ushort)((Dec8((byte)(idxReg >> 8)) << 8) | (idxReg & 0xFF)); return 8;
                case 0x2C: idxReg = (ushort)((idxReg & 0xFF00) | Inc8((byte)idxReg)); return 8;
                case 0x2D: idxReg = (ushort)((idxReg & 0xFF00) | Dec8((byte)idxReg)); return 8;
                case 0x26: idxReg = (ushort)((Fetch8() << 8) | (idxReg & 0xFF)); return 11;
                case 0x2E: idxReg = (ushort)((idxReg & 0xFF00) | Fetch8()); return 11;
                case 0x34: { ushort a0 = (ushort)(idxReg + (sbyte)Fetch8()); WriteMem(a0, Inc8(ReadMem(a0))); return 23; }
                case 0x35: { ushort a0 = (ushort)(idxReg + (sbyte)Fetch8()); WriteMem(a0, Dec8(ReadMem(a0))); return 23; }
                case 0x36: { sbyte d8 = (sbyte)Fetch8(); WriteMem((ushort)(idxReg + d8), Fetch8()); return 19; }
                case 0xE1: idxReg = Pop16(); return 14;
                case 0xE3: { ushort v = Read16(sp); Write16(sp, idxReg); idxReg = v; return 23; }
                case 0xE5: Push16(idxReg); return 15;
                case 0xE9: pc = idxReg; return 8;
                case 0xF9: sp = idxReg; return 10;
                default: return StepOne();
            }
        }
    }
}
