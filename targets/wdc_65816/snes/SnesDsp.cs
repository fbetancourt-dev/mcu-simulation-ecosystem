using System;

namespace Antmicro.Renode.Peripherals.Sound
{
    /// <summary>
    /// Sony S-DSP (SNES 8-voice BRR + ADSR/GAIN + Echo + Noise audio processor, 32 kHz native).
    /// </summary>
    public class SnesDsp
    {
        public readonly byte[] Regs = new byte[128];
        private readonly byte[] aram;

        private class Voice
        {
            public ushort BrrAddr;
            public int Phase; // 16.12 fixed-point sample phase
            public readonly short[] Decoded = new short[19]; // [0..2]=prev block tail, [3..18]=16 samples
            public short Prev1, Prev2;
            public int EnvLevel; // 0..0x7FF
            public int EnvMode;  // 0=Attack, 1=Decay, 2=Sustain, 3=Release
            public int EnvCounter;
            public bool KeyOn;
            public bool Ended;
        }

        private readonly Voice[] voices = new Voice[8];
        private readonly int[] echoHistL = new int[8];
        private readonly int[] echoHistR = new int[8];
        private int echoHistIdx;
        private int echoOffset;
        private int echoLength = 4;
        private int sampleCounter;
        private int noiseCounter = 1;
        private int noiseLevel = 0x4000;

        public SnesDsp(byte[] sharedAram)
        {
            aram = sharedAram;
            for(int i = 0; i < 8; i++) voices[i] = new Voice();
        }

        public void Reset()
        {
            Array.Clear(Regs, 0, 128);
            Regs[0x6C] = 0xE0; // FLG: reset/mute/echo-off
            for(int i = 0; i < 8; i++)
            {
                voices[i].KeyOn = false;
                voices[i].Ended = true;
                voices[i].EnvLevel = 0;
                voices[i].EnvMode = 3;
                voices[i].Prev1 = 0;
                voices[i].Prev2 = 0;
                Array.Clear(voices[i].Decoded, 0, 19);
            }
            Array.Clear(echoHistL, 0, 8);
            Array.Clear(echoHistR, 0, 8);
            echoHistIdx = 0;
            echoOffset = 0;
            echoLength = 4;
            sampleCounter = 0;
            noiseCounter = 1;
            noiseLevel = 0x4000;
        }

        public byte Read(byte addr) => Regs[addr & 0x7F];

        public void Write(byte addr, byte val)
        {
            addr &= 0x7F;
            Regs[addr] = val;

            if(addr == 0x4C) // KON
            {
                for(int i = 0; i < 8; i++)
                {
                    if((val & (1 << i)) != 0)
                    {
                        TriggerKeyOn(i);
                    }
                }
            }
            else if(addr == 0x5C) // KOFF
            {
                for(int i = 0; i < 8; i++)
                {
                    if((val & (1 << i)) != 0)
                    {
                        voices[i].EnvMode = 3; // Release
                    }
                }
            }
            else if(addr == 0x7C) // ENDX (any write clears all bits)
            {
                Regs[0x7C] = 0;
            }
        }

        private void TriggerKeyOn(int ch)
        {
            var v = voices[ch];
            int dirPage = Regs[0x5D] << 8;
            int srcn = Regs[(ch << 4) | 0x04];
            int dirEntry = (dirPage + srcn * 4) & 0xFFFF;
            ushort startAddr = (ushort)(aram[dirEntry] | (aram[(dirEntry + 1) & 0xFFFF] << 8));

            v.BrrAddr = startAddr;
            v.Phase = 0;
            v.Prev1 = 0;
            v.Prev2 = 0;
            Array.Clear(v.Decoded, 0, 19);
            v.EnvLevel = 0;
            v.EnvMode = 0; // Attack
            v.EnvCounter = 1;
            v.KeyOn = true;
            v.Ended = false;
            Regs[0x7C] &= (byte)~(1 << ch);
            DecodeBrrBlock(v);
        }

        // Official Nintendo Sony S-DSP 512-entry 4-point Gaussian interpolation table (11-bit)
        private static readonly short[] GaussTable =
        {
            0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
            1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   2,   2,   2,   2,   2,
            2,   2,   3,   3,   3,   3,   3,   4,   4,   4,   4,   4,   5,   5,   5,   5,
            6,   6,   6,   6,   7,   7,   7,   8,   8,   8,   9,   9,   9,  10,  10,  10,
           11,  11,  11,  12,  12,  13,  13,  13,  14,  14,  15,  15,  16,  16,  17,  17,
           18,  18,  19,  19,  20,  20,  21,  21,  22,  22,  23,  24,  24,  25,  25,  26,
           27,  27,  28,  29,  29,  30,  31,  31,  32,  33,  34,  34,  35,  36,  37,  38,
           38,  39,  40,  41,  42,  43,  44,  45,  46,  47,  48,  49,  50,  51,  52,  53,
           54,  55,  56,  57,  58,  59,  60,  61,  63,  64,  65,  66,  67,  69,  70,  71,
           72,  74,  75,  76,  78,  79,  80,  82,  83,  85,  86,  87,  89,  90,  92,  93,
           95,  96,  98,  99, 101, 103, 104, 106, 107, 109, 111, 112, 114, 116, 117, 119,
          121, 123, 124, 126, 128, 130, 132, 134, 135, 137, 139, 141, 143, 145, 147, 149,
          151, 153, 155, 157, 159, 161, 163, 165, 167, 169, 171, 173, 175, 178, 180, 182,
          184, 186, 188, 191, 193, 195, 197, 200, 202, 204, 207, 209, 211, 214, 216, 218,
          221, 223, 225, 228, 230, 233, 235, 237, 240, 242, 245, 247, 250, 252, 255, 257,
          260, 262, 265, 267, 270, 272, 275, 277, 280, 283, 285, 288, 290, 293, 295, 298,
          301, 303, 306, 308, 311, 314, 316, 319, 321, 324, 327, 329, 332, 334, 337, 340,
          342, 345, 347, 350, 353, 355, 358, 360, 363, 365, 368, 371, 373, 376, 378, 381,
          383, 386, 388, 391, 393, 396, 398, 401, 403, 406, 408, 411, 413, 416, 418, 421,
          423, 426, 428, 430, 433, 435, 438, 440, 442, 445, 447, 449, 452, 454, 456, 458,
          461, 463, 465, 467, 470, 472, 474, 476, 478, 480, 482, 484, 487, 489, 491, 493,
          495, 497, 499, 501, 503, 505, 507, 509, 511, 513, 515, 517, 519, 521, 523, 524,
          526, 528, 530, 532, 534, 535, 537, 539, 541, 542, 544, 546, 548, 549, 551, 553,
          554, 556, 558, 559, 561, 562, 564, 565, 567, 568, 570, 571, 573, 574, 576, 577,
          579, 580, 581, 583, 584, 585, 587, 588, 589, 591, 592, 593, 594, 596, 597, 598,
          599, 600, 602, 603, 604, 605, 606, 607, 608, 609, 610, 611, 612, 613, 614, 615,
          616, 617, 618, 619, 620, 621, 622, 622, 623, 624, 625, 626, 626, 627, 628, 629,
          629, 630, 631, 631, 632, 633, 633, 634, 635, 635, 636, 636, 637, 637, 638, 638,
          639, 639, 640, 640, 641, 641, 642, 642, 642, 643, 643, 643, 644, 644, 644, 645,
          645, 645, 645, 646, 646, 646, 646, 646, 647, 647, 647, 647, 647, 647, 647, 647,
          647, 647, 647, 647, 647, 647, 647, 647, 647, 647, 646, 646, 646, 646, 646, 645,
          645, 645, 645, 644, 644, 644, 643, 643, 643, 642, 642, 642, 641, 641, 640, 640,
        };

        private static short Clamp16(int v) => (short)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));

        private void DecodeBrrBlock(Voice v)
        {
            // Preserve last 3 samples for continuous 4-point Gaussian interpolation across blocks
            v.Decoded[0] = v.Decoded[16];
            v.Decoded[1] = v.Decoded[17];
            v.Decoded[2] = v.Decoded[18];

            byte hdr = aram[v.BrrAddr & 0xFFFF];
            int shift = (hdr >> 4) & 0x0F;
            int filter = (hdr >> 2) & 0x03;

            for(int i = 0; i < 8; i++)
            {
                byte b = aram[(v.BrrAddr + 1 + i) & 0xFFFF];
                for(int n = 0; n < 2; n++)
                {
                    int nib = n == 0 ? (b >> 4) : (b & 0x0F);
                    if(nib >= 8) nib -= 16;

                    int s = (shift <= 12) ? ((nib << shift) >> 1) : (nib < 0 ? -2048 : 0);
                    int p1 = v.Prev1;
                    int p2 = v.Prev2;
                    switch(filter)
                    {
                        case 1: s += p1 + ((-p1) >> 4); break;
                        case 2: s += (p1 << 1) + ((-((p1 << 1) + p1)) >> 5) - p2 + (p2 >> 4); break;
                        case 3: s += (p1 << 1) + ((-(p1 * 13)) >> 6) - p2 + (((p2 << 1) + p2) >> 4); break;
                    }
                    s = Clamp16(s);
                    s = unchecked((short)(s << 1)); // Hardware 15-bit wrap + double amplitude
                    v.Prev2 = v.Prev1;
                    v.Prev1 = (short)(s >> 1);
                    v.Decoded[3 + i * 2 + n] = (short)s;
                }
            }
        }

        private static readonly int[] RateTable =
        {
            0, 2048, 1536, 1280, 1024, 768, 640, 512,
            384, 320, 256, 192, 160, 128, 96, 80,
            64, 48, 40, 32, 24, 20, 16, 12,
            10, 8, 6, 5, 4, 3, 2, 1
        };

        private void StepEnvelope(int ch, Voice v)
        {
            if(v.EnvMode == 3) // Release
            {
                v.EnvLevel -= 8;
                if(v.EnvLevel <= 0)
                {
                    v.EnvLevel = 0;
                    v.KeyOn = false;
                }
                return;
            }

            byte adsr1 = Regs[(ch << 4) | 0x05];
            byte adsr2 = Regs[(ch << 4) | 0x06];
            if((adsr1 & 0x80) != 0) // ADSR mode
            {
                if(v.EnvMode == 0) // Attack
                {
                    int ar = adsr1 & 0x0F;
                    int rate = RateTable[ar * 2 + 1];
                    if(--v.EnvCounter <= 0)
                    {
                        v.EnvCounter = rate > 0 ? rate : 1;
                        v.EnvLevel += (ar == 15) ? 1024 : 32;
                        if(v.EnvLevel >= 0x7FF)
                        {
                            v.EnvLevel = 0x7FF;
                            v.EnvMode = 1;
                        }
                    }
                }
                else if(v.EnvMode == 1) // Decay
                {
                    int dr = (adsr1 >> 4) & 0x07;
                    int rate = RateTable[dr * 2 + 16];
                    if(--v.EnvCounter <= 0)
                    {
                        v.EnvCounter = rate > 0 ? rate : 1;
                        v.EnvLevel -= ((v.EnvLevel - 1) >> 8) + 1;
                        int sl = ((adsr2 >> 5) & 7) * 0x100 + 0x100;
                        if(v.EnvLevel <= sl)
                        {
                            v.EnvLevel = sl;
                            v.EnvMode = 2;
                        }
                    }
                }
                else // Sustain
                {
                    int sr = adsr2 & 0x1F;
                    int rate = RateTable[sr];
                    if(rate != 0 && --v.EnvCounter <= 0)
                    {
                        v.EnvCounter = rate;
                        v.EnvLevel -= ((v.EnvLevel - 1) >> 8) + 1;
                        if(v.EnvLevel < 0) v.EnvLevel = 0;
                    }
                }
            }
            else // GAIN mode
            {
                byte gain = Regs[(ch << 4) | 0x07];
                if((gain & 0x80) == 0)
                {
                    v.EnvLevel = (gain & 0x7F) << 4;
                }
                else
                {
                    int mode = (gain >> 5) & 3;
                    int rate = RateTable[gain & 0x1F];
                    if(rate != 0 && --v.EnvCounter <= 0)
                    {
                        v.EnvCounter = rate;
                        if(mode == 0) v.EnvLevel -= 32;
                        else if(mode == 1) v.EnvLevel -= ((v.EnvLevel - 1) >> 8) + 1;
                        else if(mode == 2) v.EnvLevel += 32;
                        else v.EnvLevel += (v.EnvLevel < 0x600) ? 32 : 8;
                        if(v.EnvLevel < 0) v.EnvLevel = 0;
                        if(v.EnvLevel > 0x7FF) v.EnvLevel = 0x7FF;
                    }
                }
            }
            Regs[(ch << 4) | 0x08] = (byte)(v.EnvLevel >> 4);
        }

        public void StepSample32k(out short outL, out short outR)
        {
            sampleCounter++;
            byte flg = Regs[0x6C];
            if((flg & 0x80) != 0)
            {
                outL = 0;
                outR = 0;
                return;
            }

            // Update LFSR noise without modulo division
            int nrate = RateTable[flg & 0x1F];
            if(nrate != 0 && --noiseCounter <= 0)
            {
                noiseCounter = nrate;
                int fb = ((noiseLevel << 13) ^ (noiseLevel << 14)) & 0x4000;
                noiseLevel = ((noiseLevel >> 1) & 0x3FFF) | fb;
            }

            int mixL = 0, mixR = 0;
            int echoInL = 0, echoInR = 0;
            byte pmon = Regs[0x2D];
            byte non = Regs[0x3D];
            byte eon = Regs[0x4D];
            int prevOut = 0;

            for(int ch = 0; ch < 8; ch++)
            {
                var v = voices[ch];
                if(!v.KeyOn || v.Ended)
                {
                    prevOut = 0;
                    continue;
                }

                StepEnvelope(ch, v);
                if(!v.KeyOn)
                {
                    prevOut = 0;
                    continue;
                }

                int idx = v.Phase >> 12;
                while(idx >= 16)
                {
                    idx -= 16;
                    v.Phase -= 16 << 12;
                    byte hdr = aram[v.BrrAddr & 0xFFFF];
                    if((hdr & 0x01) != 0)
                    {
                        Regs[0x7C] |= (byte)(1 << ch);
                        if((hdr & 0x02) != 0)
                        {
                            int dirPage = Regs[0x5D] << 8;
                            int srcn = Regs[(ch << 4) | 0x04];
                            int dirEntry = (dirPage + srcn * 4) & 0xFFFF;
                            v.BrrAddr = (ushort)(aram[(dirEntry + 2) & 0xFFFF] | (aram[(dirEntry + 3) & 0xFFFF] << 8));
                            DecodeBrrBlock(v);
                        }
                        else
                        {
                            v.Ended = true;
                            v.KeyOn = false;
                            v.EnvLevel = 0;
                            break;
                        }
                    }
                    else
                    {
                        v.BrrAddr = (ushort)(v.BrrAddr + 9);
                        DecodeBrrBlock(v);
                    }
                }
                if(!v.KeyOn || v.Ended)
                {
                    prevOut = 0;
                    continue;
                }

                // O(1) 4-point Sony S-DSP Gaussian interpolation (hardware 16-bit wrap on first 3 taps)
                int gi = (v.Phase >> 4) & 0xFF;
                int g0 = (GaussTable[255 - gi] * v.Decoded[idx]) >> 11;
                int g1 = (GaussTable[511 - gi] * v.Decoded[idx + 1]) >> 11;
                int g2 = (GaussTable[256 + gi] * v.Decoded[idx + 2]) >> 11;
                int g3 = (GaussTable[gi] * v.Decoded[idx + 3]) >> 11;
                int sum3 = (short)(g0 + g1 + g2);
                int interp = Clamp16(sum3 + g3) & ~1;
                int raw = ((non & (1 << ch)) != 0) ? (short)(noiseLevel << 1) : interp;
                int sample = (raw * v.EnvLevel) >> 11;
                Regs[(ch << 4) | 0x09] = (byte)(sample >> 8);

                int pitch = Regs[(ch << 4) | 0x02] | ((Regs[(ch << 4) | 0x03] & 0x3F) << 8);
                if(ch > 0 && (pmon & (1 << ch)) != 0)
                {
                    pitch += ((prevOut >> 5) * pitch) >> 10;
                    if(pitch < 0) pitch = 0;
                    else if(pitch > 0x3FFF) pitch = 0x3FFF;
                }
                v.Phase += pitch;
                prevOut = sample;

                sbyte volL = (sbyte)Regs[(ch << 4) | 0x00];
                sbyte volR = (sbyte)Regs[(ch << 4) | 0x01];
                int chL = (sample * volL) >> 7;
                int chR = (sample * volR) >> 7;
                mixL = Clamp16(mixL + chL);
                mixR = Clamp16(mixR + chR);
                if((eon & (1 << ch)) != 0)
                {
                    echoInL = Clamp16(echoInL + chL);
                    echoInR = Clamp16(echoInR + chR);
                }
            }

            // Master Volume
            sbyte mvolL = (sbyte)Regs[0x0C];
            sbyte mvolR = (sbyte)Regs[0x1C];
            mixL = (mixL * mvolL) >> 7;
            mixR = (mixR * mvolR) >> 7;

            // Echo FIR (skip 8-tap FIR when echo write disabled and echo volume is zero)
            sbyte evolL = (sbyte)Regs[0x2C];
            sbyte evolR = (sbyte)Regs[0x3C];
            if((flg & 0x20) == 0 || evolL != 0 || evolR != 0)
            {
                if(echoOffset == 0)
                {
                    int edl = Regs[0x7D] & 0x0F;
                    echoLength = edl == 0 ? 4 : (edl << 11);
                }
                int esa = Regs[0x6D] << 8;
                int eAddr = (esa + echoOffset) & 0xFFFF;

                int eL = (short)(aram[eAddr] | (aram[(eAddr + 1) & 0xFFFF] << 8)) >> 1;
                int eR = (short)(aram[(eAddr + 2) & 0xFFFF] | (aram[(eAddr + 3) & 0xFFFF] << 8)) >> 1;
                echoHistL[echoHistIdx] = eL;
                echoHistR[echoHistIdx] = eR;

                int firL = 0, firR = 0;
                for(int t = 0; t < 7; t++)
                {
                    sbyte c = (sbyte)Regs[(t << 4) | 0x0F];
                    int hi = (echoHistIdx + 1 + t) & 7;
                    firL += (echoHistL[hi] * c) >> 6;
                    firR += (echoHistR[hi] * c) >> 6;
                }
                firL = (short)firL;
                firR = (short)firR;
                {
                    sbyte c7 = (sbyte)Regs[(7 << 4) | 0x0F];
                    int hi7 = (echoHistIdx + 8) & 7;
                    firL = Clamp16(firL + ((echoHistL[hi7] * c7) >> 6)) & ~1;
                    firR = Clamp16(firR + ((echoHistR[hi7] * c7) >> 6)) & ~1;
                }
                echoHistIdx = (echoHistIdx + 1) & 7;

                mixL = Clamp16(mixL + ((firL * evolL) >> 7));
                mixR = Clamp16(mixR + ((firR * evolR) >> 7));

                if((flg & 0x20) == 0)
                {
                    sbyte efb = (sbyte)Regs[0x0D];
                    int wL = Clamp16(echoInL + ((firL * efb) >> 7)) & ~1;
                    int wR = Clamp16(echoInR + ((firR * efb) >> 7)) & ~1;
                    aram[eAddr] = (byte)(wL & 0xFF);
                    aram[(eAddr + 1) & 0xFFFF] = (byte)(wL >> 8);
                    aram[(eAddr + 2) & 0xFFFF] = (byte)(wR & 0xFF);
                    aram[(eAddr + 3) & 0xFFFF] = (byte)(wR >> 8);
                }
                echoOffset += 4;
                if(echoOffset >= echoLength) echoOffset = 0;
            }

            if((flg & 0x40) != 0) // Mute flag
            {
                outL = 0;
                outR = 0;
                return;
            }

            outL = (short)Math.Max(-32768, Math.Min(32767, mixL));
            outR = (short)Math.Max(-32768, Math.Min(32767, mixR));
        }
    }
}
