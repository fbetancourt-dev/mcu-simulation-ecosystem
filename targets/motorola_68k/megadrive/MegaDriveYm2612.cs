using System;

namespace Antmicro.Renode.Peripherals.Sound
{
    /// <summary>
    /// Yamaha YM2612 (OPN2) 6-Channel 4-Operator FM + DAC Sound Synthesizer for Sega Mega Drive.
    /// Implements all 8 FM algorithms (0-7), per-operator 4-stage ADSR + SSG-EG ($90+) envelopes,
    /// DT/MUL/TL/RS/AM registers, global LFO ($22) + AMS/FMS ($B4+), Channel 3 Special Mode ($27/$A8-$AE),
    /// L/R stereo panning, Channel 6 8-bit DAC PCM ($2A/$2B), Timers A &amp; B with rising-edge reload,
    /// and analog RC output low-pass filtering.
    /// </summary>
    public class MegaDriveYm2612
    {
        private enum EnvStage { Off, Attack, Decay1, Decay2, Release }

        private readonly byte[,] regs = new byte[2, 256];
        private byte addrLatch0;
        private byte addrLatch1;

        private readonly ushort[] fnum = new ushort[6];
        private readonly byte[] block = new byte[6];
        private readonly byte[] fnumHighLatch = new byte[6];
        private readonly byte[] alg = new byte[6];
        private readonly byte[] fb = new byte[6];
        private readonly byte[] pan = { 3, 3, 3, 3, 3, 3 };
        private readonly byte[] ams = new byte[6];
        private readonly byte[] fms = new byte[6];

        // Channel 3 Special Mode per-operator frequencies ($A8-$AE)
        private readonly ushort[] ch3OpFnum = new ushort[4];
        private readonly byte[] ch3OpBlock = new byte[4];
        private readonly byte[] ch3OpHiLatch = new byte[4];

        private readonly bool[,] keyOn = new bool[6, 4];
        private readonly double[,] opPhase = new double[6, 4];
        private readonly double[,] opEnv = new double[6, 4];
        private readonly EnvStage[,] opStage = new EnvStage[6, 4];
        private readonly bool[,] ssgInv = new bool[6, 4];
        private readonly double[] fbPrev = new double[6];

        // Global LFO ($22)
        private bool lfoEnabled;
        private int lfoFreqIdx;
        private double lfoPhase;
        private static readonly double[] LfoRates = { 3.98, 5.56, 6.02, 6.37, 6.88, 9.63, 48.1, 72.2 };
        private static readonly double[] AmsDepth = { 0.0, 0.15, 0.45, 0.72 };
        private static readonly double[] FmsDepth = { 0.0, 0.002, 0.004, 0.007, 0.011, 0.016, 0.032, 0.064 };

        // Analog RC low-pass filter state
        private double lpL, lpR;

        // DAC (Channel 6)
        private bool dacEnabled;
        private byte dacSample = 0x80;

        // Timers
        private int timerAValue;
        private int timerBValue;
        private byte timerCtrl;
        private byte status;
        private int busyCyclesRemaining;
        private double timerAAccum;
        private double timerBAccum;

        private static readonly int[] OpRegOffset = { 0x00, 0x08, 0x04, 0x0C };
        // Yamaha YM2612 hardware Detune (DT) table per key-code (0..31), scaled to Hz at 53.267 kHz FM clock
        private static readonly byte[,] DetuneTable = {
            { 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0 },
            { 0,0,0,0,1,1,1,1, 1,1,1,1,2,2,2,2, 2,3,3,3,4,4,4,5, 5,6,6,7,8,8,8,8 },
            { 1,1,1,1,2,2,2,2, 2,3,3,3,4,4,4,5, 5,6,6,7,8,8,9,10, 11,12,13,14,16,16,16,16 },
            { 2,2,2,2,2,3,3,3, 4,4,4,5,5,6,6,7, 8,8,9,10,11,12,13,14, 16,17,19,20,22,22,22,22 }
        };

        public void Reset()
        {
            Array.Clear(regs, 0, regs.Length);
            addrLatch0 = addrLatch1 = 0;
            Array.Clear(fnum, 0, 6);
            Array.Clear(block, 0, 6);
            Array.Clear(fnumHighLatch, 0, 6);
            Array.Clear(alg, 0, 6);
            Array.Clear(fb, 0, 6);
            for(int i = 0; i < 6; i++) pan[i] = 3;
            Array.Clear(ams, 0, 6);
            Array.Clear(fms, 0, 6);
            Array.Clear(ch3OpFnum, 0, 4);
            Array.Clear(ch3OpBlock, 0, 4);
            Array.Clear(ch3OpHiLatch, 0, 4);
            Array.Clear(keyOn, 0, keyOn.Length);
            Array.Clear(opPhase, 0, opPhase.Length);
            Array.Clear(opEnv, 0, opEnv.Length);
            Array.Clear(ssgInv, 0, ssgInv.Length);
            for(int c = 0; c < 6; c++) for(int o = 0; o < 4; o++) opStage[c, o] = EnvStage.Off;
            Array.Clear(fbPrev, 0, 6);
            lfoEnabled = false;
            lfoFreqIdx = 0;
            lfoPhase = 0.0;
            lpL = lpR = 0.0;
            dacEnabled = false;
            dacSample = 0x80;
            timerAValue = timerBValue = 0;
            timerCtrl = status = 0;
            busyCyclesRemaining = 0;
            timerAAccum = timerBAccum = 0;
        }

        public byte ReadStatus() => (byte)(status | (busyCyclesRemaining > 0 ? 0x80 : 0x00));

        public void Write(int portAddr, byte val)
        {
            switch(portAddr & 3)
            {
                case 0: addrLatch0 = val; break;
                case 1: WriteReg(0, addrLatch0, val); break;
                case 2: addrLatch1 = val; break;
                case 3: WriteReg(1, addrLatch1, val); break;
            }
        }

        private void WriteReg(int bank, byte reg, byte val)
        {
            regs[bank, reg] = val;
            busyCyclesRemaining = 192;

            if(bank == 0)
            {
                if(reg == 0x22)
                {
                    lfoEnabled = (val & 0x08) != 0;
                    lfoFreqIdx = val & 0x07;
                    if(!lfoEnabled) lfoPhase = 0.0;
                }
                else if(reg == 0x24) timerAValue = (timerAValue & 0x03) | (val << 2);
                else if(reg == 0x25) timerAValue = (timerAValue & 0x3FC) | (val & 0x03);
                else if(reg == 0x26) timerBValue = val;
                else if(reg == 0x27)
                {
                    byte oldCtrl = timerCtrl;
                    timerCtrl = val;
                    if((oldCtrl & 0x01) == 0 && (val & 0x01) != 0) timerAAccum = 0;
                    if((oldCtrl & 0x02) == 0 && (val & 0x02) != 0) timerBAccum = 0;
                    if((val & 0x10) != 0) status &= 0xFE;
                    if((val & 0x20) != 0) status &= 0xFD;
                }
                else if(reg == 0x2A) dacSample = val;
                else if(reg == 0x2B) dacEnabled = (val & 0x80) != 0;
                else if(reg == 0x28)
                {
                    int ch = val & 7;
                    if(ch == 0 || ch == 1 || ch == 2 || ch == 4 || ch == 5 || ch == 6)
                    {
                        int idx = ch < 3 ? ch : (ch - 1);
                        for(int op = 0; op < 4; op++)
                        {
                            bool on = (val & (0x10 << op)) != 0;
                            if(on && !keyOn[idx, op])
                            {
                                opPhase[idx, op] = 0.0;
                                opEnv[idx, op] = 0.0;
                                ssgInv[idx, op] = (regs[idx / 3, 0x90 + OpRegOffset[op] + (idx % 3)] & 0x04) != 0;
                                opStage[idx, op] = EnvStage.Attack;
                                if(op == 0) fbPrev[idx] = 0.0;
                            }
                            else if(!on && keyOn[idx, op])
                            {
                                opStage[idx, op] = EnvStage.Release;
                            }
                            keyOn[idx, op] = on;
                        }
                    }
                }
                else if(reg >= 0xA8 && reg <= 0xAE)
                {
                    // Channel 3 Special Mode operator frequencies: $A8/$AC (op2), $A9/$AD (op0), $AA/$AE (op1)
                    int slot = (reg & 3);
                    if(slot < 3)
                    {
                        int opIdx = slot == 0 ? 1 : (slot == 1 ? 2 : 0);
                        if((reg & 0x04) != 0) ch3OpHiLatch[opIdx] = val;
                        else
                        {
                            byte hi = ch3OpHiLatch[opIdx];
                            ch3OpBlock[opIdx] = (byte)((hi >> 3) & 7);
                            ch3OpFnum[opIdx] = (ushort)(((hi & 0x07) << 8) | val);
                        }
                    }
                }
            }

            if(reg >= 0xA0 && reg <= 0xA6)
            {
                int chOffset = reg & 3;
                if(chOffset < 3)
                {
                    int ch = bank * 3 + chOffset;
                    if((reg & 0x04) != 0) fnumHighLatch[ch] = val;
                    else
                    {
                        byte hi = fnumHighLatch[ch];
                        block[ch] = (byte)((hi >> 3) & 7);
                        fnum[ch] = (ushort)(((hi & 0x07) << 8) | val);
                        if(ch == 2) { ch3OpBlock[3] = block[2]; ch3OpFnum[3] = fnum[2]; }
                    }
                }
            }
            else if(reg >= 0xB0 && reg <= 0xB2)
            {
                int ch = bank * 3 + (reg - 0xB0);
                alg[ch] = (byte)(val & 7);
                fb[ch] = (byte)((val >> 3) & 7);
            }
            else if(reg >= 0xB4 && reg <= 0xB6)
            {
                int ch = bank * 3 + (reg - 0xB4);
                pan[ch] = (byte)((val >> 6) & 3);
                ams[ch] = (byte)((val >> 4) & 3);
                fms[ch] = (byte)(val & 7);
            }
        }

        public void Tick68kCycles(int cycles)
        {
            if(busyCyclesRemaining > 0) busyCyclesRemaining = Math.Max(0, busyCyclesRemaining - cycles);
            if((timerCtrl & 0x01) != 0)
            {
                timerAAccum += cycles / 144.0;
                int periodA = Math.Max(1, 1024 - timerAValue);
                while(timerAAccum >= periodA)
                {
                    timerAAccum -= periodA;
                    status |= 0x01;
                    // CSM Mode ($27 bit 7 == 1): auto key-on all Channel 3 operators on Timer A overflow
                    if((timerCtrl & 0x80) != 0)
                    {
                        for(int op = 0; op < 4; op++)
                        {
                            if(!keyOn[2, op])
                            {
                                opPhase[2, op] = 0.0;
                                opEnv[2, op] = 0.0;
                                ssgInv[2, op] = (regs[0, 0x90 + OpRegOffset[op] + 2] & 0x04) != 0;
                                opStage[2, op] = EnvStage.Attack;
                                if(op == 0) fbPrev[2] = 0.0;
                            }
                        }
                    }
                }
            }
            if((timerCtrl & 0x02) != 0)
            {
                timerBAccum += cycles / 2304.0;
                int periodB = Math.Max(1, 256 - timerBValue);
                while(timerBAccum >= periodB)
                {
                    timerBAccum -= periodB;
                    status |= 0x02;
                }
            }
        }

        public byte[] GetTelemetry()
        {
            var t = new byte[14];
            for(int ch = 0; ch < 6; ch++)
            {
                bool anyOn = keyOn[ch, 0] || keyOn[ch, 1] || keyOn[ch, 2] || keyOn[ch, 3];
                t[ch] = (byte)((anyOn ? 0x80 : 0) | ((block[ch] & 7) << 4) | (alg[ch] & 7));
                t[6 + ch] = (byte)(fnum[ch] >> 3);
            }
            t[12] = (byte)(dacEnabled ? 1 : 0);
            t[13] = dacSample;
            return t;
        }

        private double StepEnvelope(int ch, int op, int bank, int cOff, double lfoAmpMod, int chBlock)
        {
            int slot = OpRegOffset[op] + cOff;
            int rs = (regs[bank, 0x50 + slot] >> 6) & 3;
            int ar = regs[bank, 0x50 + slot] & 0x1F;
            int d1rByte = regs[bank, 0x60 + slot];
            bool amOn = (d1rByte & 0x80) != 0;
            int d1r = d1rByte & 0x1F;
            int d2r = regs[bank, 0x70 + slot] & 0x1F;
            int d1lRr = regs[bank, 0x80 + slot];
            int slIdx = (d1lRr >> 4) & 0x0F;
            int rr = (d1lRr & 0x0F) * 2 + 1;
            int ssg = regs[bank, 0x90 + slot] & 0x0F;
            double sl = slIdx == 15 ? 0.0 : Math.Pow(10.0, -(slIdx * 3.0) / 20.0);
            double ksBoost = 1.0 + (rs * chBlock * 0.08);

            double e = opEnv[ch, op];
            switch(opStage[ch, op])
            {
                case EnvStage.Attack:
                {
                    double step = ar == 0 ? 0.0 : (ar >= 30 ? 1.0 : 0.0008 * Math.Pow(1.28, ar) * ksBoost);
                    e += step;
                    if(e >= 1.0)
                    {
                        e = 1.0;
                        opStage[ch, op] = keyOn[ch, op] ? EnvStage.Decay1 : EnvStage.Release;
                    }
                    break;
                }
                case EnvStage.Decay1:
                {
                    double step = d1r == 0 ? 0.0 : 0.0002 * Math.Pow(1.24, d1r) * ksBoost;
                    e -= step;
                    if(e <= sl) { e = sl; opStage[ch, op] = EnvStage.Decay2; }
                    break;
                }
                case EnvStage.Decay2:
                {
                    if(d2r > 0)
                    {
                        e -= 0.00015 * Math.Pow(1.22, d2r) * ksBoost;
                        if(e <= 0.0)
                        {
                            if((ssg & 0x08) != 0 && (ssg & 0x01) == 0 && keyOn[ch, op])
                            {
                                e = 0.0;
                                if((ssg & 0x02) != 0) ssgInv[ch, op] = !ssgInv[ch, op];
                                opStage[ch, op] = EnvStage.Attack;
                            }
                            else
                            {
                                e = 0.0;
                                ssgInv[ch, op] = false;
                                opStage[ch, op] = EnvStage.Off;
                            }
                        }
                    }
                    break;
                }
                case EnvStage.Release:
                {
                    e -= 0.0004 * Math.Pow(1.24, rr) * ksBoost;
                    if(e <= 0.0) { e = 0.0; ssgInv[ch, op] = false; opStage[ch, op] = EnvStage.Off; }
                    break;
                }
                case EnvStage.Off:
                default:
                    return 0.0;
            }
            opEnv[ch, op] = e;
            double shaped = ((ssg & 0x08) != 0 && ssgInv[ch, op]) ? (1.0 - e) : e;
            int tl = regs[bank, 0x40 + slot] & 0x7F;
            double tlGain = Math.Pow(10.0, -(tl * 0.75) / 20.0);
            double amGain = amOn ? (1.0 - lfoAmpMod) : 1.0;
            return Math.Max(0.0, shaped * tlGain * amGain);
        }

        public void NextStereoSample(out double outL, out double outR, double sampleRate = 44100.0)
        {
            const double fmClock = 7670454.0 / 144.0;
            double dt = 1.0 / sampleRate;
            double lfoSin = 0.0;
            double lfoTri = 0.0;
            if(lfoEnabled)
            {
                lfoPhase += LfoRates[lfoFreqIdx] * dt;
                if(lfoPhase >= 1.0) lfoPhase -= Math.Floor(lfoPhase);
                lfoSin = Math.Sin(2.0 * Math.PI * lfoPhase);
                lfoTri = 0.5 * (1.0 + lfoSin);
            }

            double mixL = 0.0, mixR = 0.0;
            bool ch3Special = (timerCtrl & 0xC0) != 0;

            for(int ch = 0; ch < 6; ch++)
            {
                bool isDac = (ch == 5 && dacEnabled);
                if(fnum[ch] == 0 && !(ch == 2 && ch3Special) && !isDac) continue;
                int bank = ch / 3;
                int cOff = ch % 3;
                double amDepth = lfoEnabled ? lfoTri * AmsDepth[ams[ch]] : 0.0;
                double fmMult = lfoEnabled ? (1.0 + lfoSin * FmsDepth[fms[ch]]) : 1.0;

                double g0 = StepEnvelope(ch, 0, bank, cOff, amDepth, block[ch]);
                double g1 = StepEnvelope(ch, 1, bank, cOff, amDepth, block[ch]);
                double g2 = StepEnvelope(ch, 2, bank, cOff, amDepth, block[ch]);
                double g3 = StepEnvelope(ch, 3, bank, cOff, amDepth, block[ch]);

                if(fnum[ch] != 0 || (ch == 2 && ch3Special))
                {
                    for(int op = 0; op < 4; op++)
                    {
                        ushort fn = (ch == 2 && ch3Special) ? ch3OpFnum[op] : fnum[ch];
                        byte blk = (ch == 2 && ch3Special) ? ch3OpBlock[op] : block[ch];
                        double baseFreq = (fn * fmClock * Math.Pow(2.0, blk - 1)) / 1048576.0;
                        int dtMul = regs[bank, 0x30 + OpRegOffset[op] + cOff];
                        int mul = dtMul & 0x0F;
                        int dtBits = (dtMul >> 4) & 7;
                        int kc = Math.Min(31, (blk << 2) | ((fn >> 9) & 3));
                        double detuneHz = DetuneTable[dtBits & 3, kc] * 0.0508 * ((dtBits & 4) != 0 ? -1.0 : 1.0);
                        double m = mul == 0 ? 0.5 : mul;
                        double freq = Math.Max(0.0, (baseFreq + detuneHz) * m * fmMult);
                        opPhase[ch, op] += freq * dt;
                        if(opPhase[ch, op] >= 1.0) opPhase[ch, op] -= Math.Floor(opPhase[ch, op]);
                    }
                }

                if(isDac)
                {
                    double d = ((dacSample - 128) / 128.0) * 0.35;
                    if((pan[ch] & 2) != 0) mixL += d;
                    if((pan[ch] & 1) != 0) mixR += d;
                    continue;
                }

                if(g0 + g1 + g2 + g3 < 0.0005) continue;

                double fbGain = fb[ch] == 0 ? 0.0 : (0.04 * (1 << Math.Min(6, (int)fb[ch])));
                double o1 = Math.Sin(2.0 * Math.PI * opPhase[ch, 0] + fbPrev[ch] * fbGain) * g0;
                fbPrev[ch] = o1;

                double p2 = 2.0 * Math.PI * opPhase[ch, 1];
                double p3 = 2.0 * Math.PI * opPhase[ch, 2];
                double p4 = 2.0 * Math.PI * opPhase[ch, 3];
                const double modScale = 4.0;
                double chOut;

                switch(alg[ch])
                {
                    case 0:
                    {
                        double o2 = Math.Sin(p2 + o1 * modScale) * g1;
                        double o3 = Math.Sin(p3 + o2 * modScale) * g2;
                        chOut = Math.Sin(p4 + o3 * modScale) * g3;
                        break;
                    }
                    case 1:
                    {
                        double o2 = Math.Sin(p2) * g1;
                        double o3 = Math.Sin(p3 + (o1 + o2) * modScale) * g2;
                        chOut = Math.Sin(p4 + o3 * modScale) * g3;
                        break;
                    }
                    case 2:
                    {
                        double o2 = Math.Sin(p2) * g1;
                        double o3 = Math.Sin(p3 + o2 * modScale) * g2;
                        chOut = Math.Sin(p4 + (o1 + o3) * modScale) * g3;
                        break;
                    }
                    case 3:
                    {
                        double o2 = Math.Sin(p2 + o1 * modScale) * g1;
                        double o3 = Math.Sin(p3) * g2;
                        chOut = Math.Sin(p4 + (o2 + o3) * modScale) * g3;
                        break;
                    }
                    case 4:
                    {
                        double o2 = Math.Sin(p2 + o1 * modScale) * g1;
                        double o3 = Math.Sin(p3) * g2;
                        double o4 = Math.Sin(p4 + o3 * modScale) * g3;
                        chOut = (o2 + o4) * 0.5;
                        break;
                    }
                    case 5:
                    {
                        double o2 = Math.Sin(p2 + o1 * modScale) * g1;
                        double o3 = Math.Sin(p3 + o1 * modScale) * g2;
                        double o4 = Math.Sin(p4 + o1 * modScale) * g3;
                        chOut = (o2 + o3 + o4) * 0.33;
                        break;
                    }
                    case 6:
                    {
                        double o2 = Math.Sin(p2 + o1 * modScale) * g1;
                        double o3 = Math.Sin(p3) * g2;
                        double o4 = Math.Sin(p4) * g3;
                        chOut = (o2 + o3 + o4) * 0.33;
                        break;
                    }
                    default:
                    {
                        double o2 = Math.Sin(p2) * g1;
                        double o3 = Math.Sin(p3) * g2;
                        double o4 = Math.Sin(p4) * g3;
                        chOut = (o1 + o2 + o3 + o4) * 0.25;
                        break;
                    }
                }

                chOut *= 0.22;
                // YM2612 Model 1 9-bit DAC zero-crossing ladder distortion
                if(chOut > 0.0) chOut += 0.0025;
                else if(chOut < 0.0) chOut -= 0.0025;
                if((pan[ch] & 2) != 0) mixL += chOut;
                if((pan[ch] & 1) != 0) mixR += chOut;
            }

            lpL += (mixL - lpL) * 0.55;
            lpR += (mixR - lpR) * 0.55;
            outL = Math.Tanh(lpL);
            outR = Math.Tanh(lpR);
        }

        public double NextSample(double sampleRate = 44100.0)
        {
            NextStereoSample(out double l, out double r, sampleRate);
            return 0.5 * (l + r);
        }
    }
}
