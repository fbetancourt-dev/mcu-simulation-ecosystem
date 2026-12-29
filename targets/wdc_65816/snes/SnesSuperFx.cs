using System;

namespace Antmicro.Renode.Peripherals.Video
{
    /// <summary>
    /// Nintendo Super FX (GSU-1 / Mario Chip 1) 16-bit RISC Graphics Support Unit.
    /// Implements R0-R15 register file, SFR flags, 512-byte instruction cache,
    /// full GSU-1 ISA (with ALT1/ALT2/ALT3/TO/FROM/WITH prefixes), 16-bit multiplier,
    /// primary/secondary pixel cache, and hardware PLOT/RPIX bitplane renderer
    /// targeting 64 KB / 128 KB Game Pak RAM ($70-$71:$0000-$FFFF).
    /// </summary>
    public class SnesSuperFx
    {
        public readonly byte[] Ram = new byte[128 * 1024]; // 128 KB Game Pak RAM
        private readonly ushort[] r = new ushort[16];      // R0..R15 (R14=ROM ptr, R15=PC)
        private readonly byte[] cache = new byte[512];     // 512-byte code cache
        private readonly bool[] cacheValid = new bool[32]; // 32 x 16-byte cache lines
        private int masterTickAccum;

        // GSU Registers
        private ushort sfr;      // Status/Flag Register
        private byte bramr;      // Backup RAM Register
        private byte pbr;        // Program Bank Register
        private byte rombr;      // ROM Bank Register
        private byte cfgr;       // Config Register (bit 7 = IRQ mask)
        private byte scbr;       // Screen Base Register (1 KB units)
        private byte clsr;       // Clock Speed Register (0=10.74 MHz, 1=21.48 MHz)
        private byte scmr;       // Screen Mode Register (BPP, Height, RON, RAN)
        private byte rambr;      // RAM Bank Register (0 or 1)
        private ushort cbr;      // Cache Base Register

        // Prefix / Pipeline state
        private int sreg;        // Source register (FROM / WITH)
        private int dreg;        // Destination register (TO / WITH)
        private byte romBuffer;  // R14 ROM prefetch buffer
        private ushort ramAddr;  // Last RAM address for SBK

        // Plotter state
        private byte colr;       // Color register
        private byte por;        // Plot Option Register (CMODE)

        // SFR Flag masks
        private const ushort FlagZ = 0x0002;
        private const ushort FlagCY = 0x0004;
        private const ushort FlagS = 0x0008;
        private const ushort FlagOV = 0x0010;
        private const ushort FlagG = 0x0020;
        private const ushort FlagR = 0x0040;
        private const ushort FlagAlt1 = 0x0100;
        private const ushort FlagAlt2 = 0x0200;
        private const ushort FlagIl = 0x0400;
        private const ushort FlagIh = 0x0800;
        private const ushort FlagB = 0x1000;
        private const ushort FlagIrq = 0x8000;

        public Func<uint, byte> ReadRomByte { get; set; }
        public Action<bool> OnIrqChanged { get; set; }

        public bool IsRunning => (sfr & FlagG) != 0;
        public bool Ron => (scmr & 0x10) != 0;
        public bool Ran => (scmr & 0x08) != 0;

        public void Reset()
        {
            Array.Clear(Ram, 0, Ram.Length);
            Array.Clear(r, 0, 16);
            Array.Clear(cache, 0, cache.Length);
            Array.Clear(cacheValid, 0, 32);
            masterTickAccum = 0;
            sfr = 0;
            bramr = 0;
            pbr = 0;
            rombr = 0;
            cfgr = 0;
            scbr = 0;
            clsr = 0;
            scmr = 0;
            rambr = 0;
            cbr = 0;
            sreg = 0;
            dreg = 0;
            romBuffer = 0;
            ramAddr = 0;
            colr = 0;
            por = 0;
            OnIrqChanged?.Invoke(false);
        }

        public byte ReadRegister(ushort addr)
        {
            if(addr >= 0x3100 && addr <= 0x32FF)
            {
                return cache[addr - 0x3100];
            }
            if(addr >= 0x3000 && addr <= 0x301F)
            {
                int reg = (addr - 0x3000) >> 1;
                return (addr & 1) == 0 ? (byte)(r[reg] & 0xFF) : (byte)(r[reg] >> 8);
            }
            switch(addr)
            {
                case 0x3030:
                {
                    byte lo = (byte)(sfr & 0xFF);
                    return lo;
                }
                case 0x3031:
                {
                    byte hi = (byte)(sfr >> 8);
                    sfr &= unchecked((ushort)~FlagIrq);
                    OnIrqChanged?.Invoke(false);
                    return hi;
                }
                case 0x3034: return pbr;
                case 0x3036: return rombr;
                case 0x303B: return 0x04; // GSU-1 Version Code
                case 0x303C: return rambr;
                case 0x303E: return (byte)(cbr & 0xFF);
                case 0x303F: return (byte)(cbr >> 8);
                default: return 0;
            }
        }

        public void WriteRegister(ushort addr, byte val)
        {
            if(addr >= 0x3100 && addr <= 0x32FF)
            {
                int off = addr - 0x3100;
                cache[off] = val;
                if((off & 0x0F) == 0x0F) cacheValid[off >> 4] = true;
                return;
            }
            if(addr >= 0x3000 && addr <= 0x301F)
            {
                int reg = (addr - 0x3000) >> 1;
                if((addr & 1) == 0)
                    r[reg] = (ushort)((r[reg] & 0xFF00) | val);
                else
                {
                    r[reg] = (ushort)((r[reg] & 0x00FF) | (val << 8));
                    if(reg == 15)
                    {
                        sfr |= FlagG;
                    }
                }
                return;
            }
            switch(addr)
            {
                case 0x3030:
                    sfr = (ushort)((sfr & 0xFF00) | val);
                    if((val & 0x20) == 0) { Array.Clear(cacheValid, 0, 32); cbr = 0; }
                    break;
                case 0x3031: sfr = (ushort)((sfr & 0x00FF) | (val << 8)); break;
                case 0x3033: bramr = val; break;
                case 0x3034: pbr = val; break;
                case 0x3037: cfgr = val; break;
                case 0x3038: scbr = val; break;
                case 0x3039: clsr = (byte)(val & 1); break;
                case 0x303A: scmr = val; break;
            }
        }

        private byte ReadBus(byte bank, ushort addr)
        {
            if(bank <= 0x5F && ReadRomByte != null)
            {
                return ReadRomByte(((uint)bank << 16) | addr);
            }
            if(bank == 0x70 || bank == 0x71)
            {
                return Ram[(((bank & 1) << 16) | addr) & 0x1FFFF];
            }
            return 0;
        }

        private byte FetchOp()
        {
            ushort pc = r[15];
            int rel = (ushort)(pc - cbr);
            if(rel < 512)
            {
                int line = rel >> 4;
                if(!cacheValid[line])
                {
                    ushort lineBase = (ushort)(cbr + (line << 4));
                    int cacheOff = line << 4;
                    for(int i = 0; i < 16; i++)
                    {
                        cache[cacheOff + i] = ReadBus(pbr, (ushort)(lineBase + i));
                    }
                    cacheValid[line] = true;
                }
                r[15]++;
                return cache[rel];
            }
            r[15]++;
            return ReadBus(pbr, pc);
        }

        private ushort ReadRam16(ushort addr)
        {
            int baseOff = (rambr & 1) << 16;
            byte lo = Ram[(baseOff | addr) & 0x1FFFF];
            byte hi = Ram[(baseOff | (ushort)(addr + 1)) & 0x1FFFF];
            return (ushort)(lo | (hi << 8));
        }

        private void WriteRam16(ushort addr, ushort val)
        {
            int baseOff = (rambr & 1) << 16;
            Ram[(baseOff | addr) & 0x1FFFF] = (byte)(val & 0xFF);
            Ram[(baseOff | (ushort)(addr + 1)) & 0x1FFFF] = (byte)(val >> 8);
        }

        private void SetFlagsZS(ushort v)
        {
            sfr = (ushort)((sfr & ~(FlagZ | FlagS)) | (v == 0 ? FlagZ : 0) | ((v & 0x8000) != 0 ? FlagS : 0));
        }

        private void SetReg(int idx, ushort val)
        {
            r[idx] = val;
            if(idx == 14 && ReadRomByte != null)
            {
                romBuffer = ReadBus(rombr, r[14]);
            }
        }

        private void ClearPrefixes()
        {
            sreg = 0;
            dreg = 0;
            sfr &= unchecked((ushort)~(FlagAlt1 | FlagAlt2 | FlagB));
        }

        public void StepCycles(int masterCycles)
        {
            if((sfr & FlagG) == 0) return;
            // 10.74 MHz (master / 2) or 21.48 MHz (master / 1), preserving odd/overshoot ticks
            masterTickAccum += masterCycles;
            int shift = (clsr & 1) != 0 ? 0 : 1;
            int gsuCycles = masterTickAccum >> shift;
            masterTickAccum -= gsuCycles << shift;

            while(gsuCycles > 0 && (sfr & FlagG) != 0)
            {
                int spent = StepOne();
                gsuCycles -= spent;
            }
            if(gsuCycles < 0)
            {
                masterTickAccum += gsuCycles << shift;
            }
        }

        private int StepOne()
        {
            byte op = FetchOp();
            bool alt1 = (sfr & FlagAlt1) != 0;
            bool alt2 = (sfr & FlagAlt2) != 0;
            int alt = (alt2 ? 2 : 0) | (alt1 ? 1 : 0);

            // 0x00: STOP
            if(op == 0x00)
            {
                sfr &= unchecked((ushort)~FlagG);
                if((cfgr & 0x80) == 0)
                {
                    sfr |= FlagIrq;
                    OnIrqChanged?.Invoke(true);
                }
                ClearPrefixes();
                return 1;
            }
            // 0x01: NOP
            if(op == 0x01) { ClearPrefixes(); return 1; }
            // 0x02: CACHE
            if(op == 0x02)
            {
                ushort nextCbr = (ushort)(r[15] & 0xFFF0);
                if(cbr != nextCbr)
                {
                    cbr = nextCbr;
                    Array.Clear(cacheValid, 0, 32);
                }
                ClearPrefixes();
                return 1;
            }
            // 0x03: LSR
            if(op == 0x03)
            {
                ushort sv = r[sreg];
                if((sv & 1) != 0) sfr |= FlagCY; else sfr &= unchecked((ushort)~FlagCY);
                ushort res = (ushort)(sv >> 1);
                SetReg(dreg, res);
                SetFlagsZS(res);
                ClearPrefixes();
                return 1;
            }
            // 0x04: ROL
            if(op == 0x04)
            {
                ushort sv = r[sreg];
                ushort cy = (sfr & FlagCY) != 0 ? (ushort)1 : (ushort)0;
                if((sv & 0x8000) != 0) sfr |= FlagCY; else sfr &= unchecked((ushort)~FlagCY);
                ushort res = (ushort)((sv << 1) | cy);
                SetReg(dreg, res);
                SetFlagsZS(res);
                ClearPrefixes();
                return 1;
            }
            // 0x05..0x0F: Branches
            if(op >= 0x05 && op <= 0x0F)
            {
                sbyte rel = (sbyte)FetchOp();
                bool take = false;
                bool z = (sfr & FlagZ) != 0;
                bool s = (sfr & FlagS) != 0;
                bool cy = (sfr & FlagCY) != 0;
                bool ov = (sfr & FlagOV) != 0;
                switch(op)
                {
                    case 0x05: take = true; break;          // BRA
                    case 0x06: take = (s == ov); break;     // BGE
                    case 0x07: take = (s != ov); break;     // BLT
                    case 0x08: take = !z; break;            // BNE
                    case 0x09: take = z; break;             // BEQ
                    case 0x0A: take = !s; break;            // BPL
                    case 0x0B: take = s; break;             // BMI
                    case 0x0C: take = !cy; break;           // BCC
                    case 0x0D: take = cy; break;            // BCS
                    case 0x0E: take = !ov; break;           // BVC
                    case 0x0F: take = ov; break;            // BVS
                }
                if(take) r[15] = (ushort)(r[15] + rel);
                ClearPrefixes();
                return 2;
            }
            // 0x10..0x1F: TO Rn / MOVE Rn
            if(op >= 0x10 && op <= 0x1F)
            {
                int rn = op & 0x0F;
                if((sfr & FlagB) != 0)
                {
                    SetReg(rn, r[sreg]);
                    ClearPrefixes();
                }
                else
                {
                    dreg = rn;
                }
                return 1;
            }
            // 0x20..0x2F: WITH Rn
            if(op >= 0x20 && op <= 0x2F)
            {
                int rn = op & 0x0F;
                sreg = rn;
                dreg = rn;
                sfr |= FlagB;
                return 1;
            }
            // 0x30..0x3B: STW (Rn) / STB (Rn)
            if(op >= 0x30 && op <= 0x3B)
            {
                ramAddr = r[op & 0x0F];
                if(alt1) Ram[(((rambr & 1) << 16) | ramAddr) & 0x1FFFF] = (byte)(r[sreg] & 0xFF);
                else WriteRam16(ramAddr, r[sreg]);
                ClearPrefixes();
                return 1;
            }
            // 0x3C: LOOP
            if(op == 0x3C)
            {
                r[12]--;
                if(r[12] != 0) { sfr &= unchecked((ushort)~FlagZ); r[15] = r[13]; }
                else sfr |= FlagZ;
                ClearPrefixes();
                return 1;
            }
            // 0x3D..0x3F: ALT1 / ALT2 / ALT3
            if(op == 0x3D) { sfr |= FlagAlt1; return 1; }
            if(op == 0x3E) { sfr |= FlagAlt2; return 1; }
            if(op == 0x3F) { sfr |= FlagAlt1 | FlagAlt2; return 1; }
            // 0x40..0x4B: LDW (Rn) / LDB (Rn)
            if(op >= 0x40 && op <= 0x4B)
            {
                ramAddr = r[op & 0x0F];
                ushort v = alt1 ? Ram[(((rambr & 1) << 16) | ramAddr) & 0x1FFFF] : ReadRam16(ramAddr);
                SetReg(dreg, v);
                ClearPrefixes();
                return 1;
            }
            // 0x4C: PLOT / RPIX
            if(op == 0x4C)
            {
                if(alt1)
                {
                    ushort px = ReadPixel(r[1], r[2]);
                    SetReg(dreg, px);
                    SetFlagsZS(px);
                }
                else
                {
                    PlotPixel(r[1], r[2]);
                    r[1]++;
                }
                ClearPrefixes();
                return 1;
            }
            // 0x4D: SWAP
            if(op == 0x4D)
            {
                ushort sv = r[sreg];
                ushort res = (ushort)((sv >> 8) | (sv << 8));
                SetReg(dreg, res);
                SetFlagsZS(res);
                ClearPrefixes();
                return 1;
            }
            // 0x4E: COLOR / CMODE
            if(op == 0x4E)
            {
                if(alt1) por = (byte)(r[sreg] & 0x1F);
                else ApplyColorPor((byte)(r[sreg] & 0xFF));
                ClearPrefixes();
                return 1;
            }
            // 0x4F: NOT
            if(op == 0x4F)
            {
                ushort res = (ushort)~r[sreg];
                SetReg(dreg, res);
                SetFlagsZS(res);
                ClearPrefixes();
                return 1;
            }
            // 0x50..0x5F: ADD / ADC / ADDI / ADCI
            if(op >= 0x50 && op <= 0x5F)
            {
                int rn = op & 0x0F;
                ushort op2 = alt2 ? (ushort)rn : r[rn];
                int cy = alt1 && (sfr & FlagCY) != 0 ? 1 : 0;
                int sum = r[sreg] + op2 + cy;
                if(sum > 0xFFFF) sfr |= FlagCY; else sfr &= unchecked((ushort)~FlagCY);
                if(((~(r[sreg] ^ op2) & (r[sreg] ^ sum)) & 0x8000) != 0) sfr |= FlagOV; else sfr &= unchecked((ushort)~FlagOV);
                ushort res = (ushort)sum;
                SetReg(dreg, res);
                SetFlagsZS(res);
                ClearPrefixes();
                return 1;
            }
            // 0x60..0x6F: SUB / SBC / SUBI / CMP
            if(op >= 0x60 && op <= 0x6F)
            {
                int rn = op & 0x0F;
                ushort op2 = (alt == 2) ? (ushort)rn : r[rn];
                int borrow = (alt == 1 && (sfr & FlagCY) == 0) ? 1 : 0;
                int diff = r[sreg] - op2 - borrow;
                if(diff >= 0) sfr |= FlagCY; else sfr &= unchecked((ushort)~FlagCY);
                if((((r[sreg] ^ op2) & (r[sreg] ^ diff)) & 0x8000) != 0) sfr |= FlagOV; else sfr &= unchecked((ushort)~FlagOV);
                ushort res = (ushort)diff;
                if(alt != 3) SetReg(dreg, res);
                SetFlagsZS(res);
                ClearPrefixes();
                return 1;
            }
            // 0x70: MERGE
            if(op == 0x70)
            {
                ushort res = (ushort)((r[7] & 0xFF00) | (r[8] >> 8));
                SetReg(dreg, res);
                sfr = (ushort)((sfr & ~(FlagZ | FlagS | FlagCY | FlagOV))
                    | ((res & 0xF0F0) != 0 ? FlagZ : 0)
                    | ((res & 0x8080) != 0 ? FlagS : 0)
                    | ((res & 0xE0E0) != 0 ? FlagCY : 0)
                    | ((res & 0xC0C0) != 0 ? FlagOV : 0));
                ClearPrefixes();
                return 1;
            }
            // 0x71..0x7F: AND / BIC / ANDI / BICI
            if(op >= 0x71 && op <= 0x7F)
            {
                int rn = op & 0x0F;
                ushort op2 = alt2 ? (ushort)rn : r[rn];
                if(alt1) op2 = (ushort)~op2;
                ushort res = (ushort)(r[sreg] & op2);
                SetReg(dreg, res);
                SetFlagsZS(res);
                ClearPrefixes();
                return 1;
            }
            // 0x80..0x8F: MULT / UMULT / MULTI / UMULTI
            if(op >= 0x80 && op <= 0x8F)
            {
                int rn = op & 0x0F;
                int b = alt2 ? rn : r[rn];
                int res = alt1 ? ((r[sreg] & 0xFF) * (b & 0xFF)) : ((sbyte)r[sreg] * (sbyte)b);
                SetReg(dreg, (ushort)res);
                SetFlagsZS((ushort)res);
                ClearPrefixes();
                return (cfgr & 0x20) != 0 ? 1 : 2;
            }
            // 0x90: SBK
            if(op == 0x90) { WriteRam16(ramAddr, r[sreg]); ClearPrefixes(); return 1; }
            // 0x91..0x94: LINK #n
            if(op >= 0x91 && op <= 0x94) { SetReg(11, (ushort)(r[15] + (op & 0x0F))); ClearPrefixes(); return 1; }
            // 0x95: SEX
            if(op == 0x95) { ushort res = (ushort)(short)(sbyte)(r[sreg] & 0xFF); SetReg(dreg, res); SetFlagsZS(res); ClearPrefixes(); return 1; }
            // 0x96: ASR / DIV2
            if(op == 0x96)
            {
                short sv = (short)r[sreg];
                if((sv & 1) != 0) sfr |= FlagCY; else sfr &= unchecked((ushort)~FlagCY);
                ushort res = (alt1 && sv == -1) ? (ushort)0 : (ushort)(sv >> 1);
                SetReg(dreg, res);
                SetFlagsZS(res);
                ClearPrefixes();
                return 1;
            }
            // 0x97: ROR
            if(op == 0x97)
            {
                ushort sv = r[sreg];
                ushort cy = (sfr & FlagCY) != 0 ? (ushort)0x8000 : (ushort)0;
                if((sv & 1) != 0) sfr |= FlagCY; else sfr &= unchecked((ushort)~FlagCY);
                ushort res = (ushort)((sv >> 1) | cy);
                SetReg(dreg, res);
                SetFlagsZS(res);
                ClearPrefixes();
                return 1;
            }
            // 0x98..0x9D: JMP / LJMP
            if(op >= 0x98 && op <= 0x9D)
            {
                int rn = op & 0x0F;
                if(alt1) { pbr = (byte)(r[rn] & 0x7F); r[15] = r[sreg]; }
                else r[15] = r[rn];
                ClearPrefixes();
                return 1;
            }
            // 0x9E: LOB
            if(op == 0x9E) { ushort res = (ushort)(r[sreg] & 0xFF); SetReg(dreg, res); SetFlagsZS(res); ClearPrefixes(); return 1; }
            // 0x9F: FMULT / LMULT
            if(op == 0x9F)
            {
                int prod = (short)r[sreg] * (short)r[6];
                if((prod & 0x8000) != 0) sfr |= FlagCY; else sfr &= unchecked((ushort)~FlagCY);
                if(alt1) r[4] = (ushort)(prod & 0xFFFF);
                ushort res = (ushort)(prod >> 16);
                SetReg(dreg, res);
                SetFlagsZS(res);
                ClearPrefixes();
                return (cfgr & 0x20) != 0 ? 4 : 8;
            }
            // 0xA0..0xAF: IBT / LMS / SMS
            if(op >= 0xA0 && op <= 0xAF)
            {
                int rn = op & 0x0F;
                if(alt == 0)
                {
                    SetReg(rn, (ushort)(short)(sbyte)FetchOp());
                }
                else
                {
                    ramAddr = (ushort)(FetchOp() << 1);
                    if(alt1) SetReg(rn, ReadRam16(ramAddr));
                    else WriteRam16(ramAddr, r[rn]);
                }
                ClearPrefixes();
                return 2;
            }
            // 0xB0..0xBF: FROM Rn
            if(op >= 0xB0 && op <= 0xBF)
            {
                int rn = op & 0x0F;
                if((sfr & FlagB) != 0) { SetReg(dreg, r[rn]); ClearPrefixes(); }
                else sreg = rn;
                return 1;
            }
            // 0xC0: HIB
            if(op == 0xC0) { ushort res = (ushort)(r[sreg] >> 8); SetReg(dreg, res); SetFlagsZS(res); ClearPrefixes(); return 1; }
            // 0xC1..0xCF: OR / XOR / ORI / XORI
            if(op >= 0xC1 && op <= 0xCF)
            {
                int rn = op & 0x0F;
                ushort op2 = alt2 ? (ushort)rn : r[rn];
                ushort res = alt1 ? (ushort)(r[sreg] ^ op2) : (ushort)(r[sreg] | op2);
                SetReg(dreg, res);
                SetFlagsZS(res);
                ClearPrefixes();
                return 1;
            }
            // 0xD0..0xDE: INC Rn
            if(op >= 0xD0 && op <= 0xDE)
            {
                int rn = op & 0x0F;
                ushort res = (ushort)(r[rn] + 1);
                SetReg(rn, res);
                SetFlagsZS(res);
                ClearPrefixes();
                return 1;
            }
            // 0xDF: GETC / RAMB / ROMB
            if(op == 0xDF)
            {
                if(alt == 0) ApplyColorPor(romBuffer);
                else if(alt == 2) rambr = (byte)(r[sreg] & 1);
                else if(alt == 3) rombr = (byte)(r[sreg] & 0x7F);
                ClearPrefixes();
                return 1;
            }
            // 0xE0..0xEE: DEC Rn
            if(op >= 0xE0 && op <= 0xEE)
            {
                int rn = op & 0x0F;
                ushort res = (ushort)(r[rn] - 1);
                SetReg(rn, res);
                SetFlagsZS(res);
                ClearPrefixes();
                return 1;
            }
            // 0xEF: GETB / GETBH / GETBL / GETBS
            if(op == 0xEF)
            {
                ushort res = romBuffer;
                if(alt == 1) res = (ushort)((r[sreg] & 0x00FF) | (romBuffer << 8));
                else if(alt == 2) res = (ushort)((r[sreg] & 0xFF00) | romBuffer);
                else if(alt == 3) res = (ushort)(short)(sbyte)romBuffer;
                SetReg(dreg, res);
                ClearPrefixes();
                return 1;
            }
            // 0xF0..0xFF: IWT / LM / SM
            if(op >= 0xF0 && op <= 0xFF)
            {
                int rn = op & 0x0F;
                byte lo = FetchOp();
                byte hi = FetchOp();
                ushort imm = (ushort)(lo | (hi << 8));
                if(alt == 0) SetReg(rn, imm);
                else
                {
                    ramAddr = imm;
                    if(alt1) SetReg(rn, ReadRam16(ramAddr));
                    else WriteRam16(ramAddr, r[rn]);
                }
                ClearPrefixes();
                return 3;
            }
            ClearPrefixes();
            return 1;
        }

        private void ApplyColorPor(byte c)
        {
            if((por & 0x04) != 0) c = (byte)((c & 0x0F) | (c << 4));
            if((por & 0x08) != 0) colr = (byte)((colr & 0xF0) | (c & 0x0F));
            else colr = c;
        }

        private int GetPlotAddress(int x, int y, out int bpp, out int bitPos)
        {
            int ht = (scmr & 0x20) != 0 ? 1 : 0;
            int htMode = ((scmr >> 4) & 2) | ((scmr >> 2) & 1); // bits 5 and 2 of SCMR
            int colorMode = scmr & 3;
            bpp = colorMode == 0 ? 2 : (colorMode == 3 ? 8 : 4);

            int tileCol = x >> 3;
            int tileRow = y >> 3;
            int tileIdx;
            if(htMode == 3) // OBJ mode (32x32)
            {
                tileIdx = ((tileRow & 0x1F) << 5) | (tileCol & 0x1F);
            }
            else
            {
                int colHeight = htMode == 0 ? 16 : (htMode == 1 ? 20 : 24);
                tileIdx = tileCol * colHeight + tileRow;
            }
            int tileBytes = bpp * 8;
            int baseAddr = (scbr << 10) + tileIdx * tileBytes + ((y & 7) << 1);
            bitPos = 7 - (x & 7);
            return baseAddr;
        }

        private void PlotPixel(int x, int y)
        {
            if((uint)x >= 256 || (uint)y >= 256) return;
            byte c = colr;
            if((por & 0x01) == 0 && (c & ((scmr & 3) == 0 ? 0x03 : ((scmr & 3) == 1 ? 0x0F : 0xFF))) == 0)
            {
                return; // Transparent pixel
            }
            int addr = GetPlotAddress(x, y, out int bpp, out int bitPos);
            int baseOff = (rambr & 1) << 16;
            byte mask = (byte)(1 << bitPos);

            for(int p = 0; p < bpp; p += 2)
            {
                int a0 = (baseOff | (addr + p * 8)) & 0x1FFFF;
                int a1 = (baseOff | (addr + p * 8 + 1)) & 0x1FFFF;
                if(((c >> p) & 1) != 0) Ram[a0] |= mask; else Ram[a0] &= (byte)~mask;
                if(((c >> (p + 1)) & 1) != 0) Ram[a1] |= mask; else Ram[a1] &= (byte)~mask;
            }
        }

        private ushort ReadPixel(int x, int y)
        {
            if((uint)x >= 256 || (uint)y >= 256) return 0;
            int addr = GetPlotAddress(x, y, out int bpp, out int bitPos);
            int baseOff = (rambr & 1) << 16;
            int val = 0;
            for(int p = 0; p < bpp; p += 2)
            {
                byte b0 = Ram[(baseOff | (addr + p * 8)) & 0x1FFFF];
                byte b1 = Ram[(baseOff | (addr + p * 8 + 1)) & 0x1FFFF];
                val |= ((b0 >> bitPos) & 1) << p;
                val |= ((b1 >> bitPos) & 1) << (p + 1);
            }
            return (ushort)val;
        }
    }
}
