using System;

namespace Antmicro.Renode.Peripherals.Sound
{
    /// <summary>
    /// Texas Instruments SN76489 Programmable Sound Generator (PSG) for Sega Mega Drive.
    /// 3 square-wave tone channels + 1 white/periodic LFSR noise channel, 4-bit logarithmic attenuation.
    /// Mapped at 68000 $C00011 (and Z80 $7F11).
    /// </summary>
    public class MegaDrivePsg
    {
        private readonly ushort[] toneReg = new ushort[4];
        private readonly byte[] volReg = { 15, 15, 15, 15 };
        private readonly double[] phase = new double[4];
        private readonly int[] polarity = { 1, 1, 1, 1 };
        private ushort lfsr = 0x8000;
        private int latchedCh;
        private bool latchedVol;

        private static readonly double[] VolTable = BuildVolTable();

        private static double[] BuildVolTable()
        {
            var t = new double[16];
            for(int i = 0; i < 15; i++)
            {
                // 2 dB per step
                t[i] = Math.Pow(10.0, -0.1 * i);
            }
            t[15] = 0.0;
            return t;
        }

        public void Reset()
        {
            Array.Clear(toneReg, 0, 4);
            for(int i = 0; i < 4; i++) { volReg[i] = 15; phase[i] = 0; polarity[i] = 1; }
            lfsr = 0x8000;
            latchedCh = 0;
            latchedVol = false;
        }

        public void Write(byte val)
        {
            if((val & 0x80) != 0)
            {
                latchedCh = (val >> 5) & 3;
                latchedVol = (val & 0x10) != 0;
                if(latchedVol)
                {
                    volReg[latchedCh] = (byte)(val & 0x0F);
                }
                else
                {
                    if(latchedCh == 3)
                    {
                        toneReg[3] = (ushort)(val & 0x07);
                        lfsr = 0x8000;
                    }
                    else
                    {
                        toneReg[latchedCh] = (ushort)((toneReg[latchedCh] & 0x3F0) | (val & 0x0F));
                    }
                }
            }
            else
            {
                if(latchedVol)
                {
                    volReg[latchedCh] = (byte)(val & 0x0F);
                }
                else if(latchedCh == 3)
                {
                    toneReg[3] = (ushort)(val & 0x07);
                    lfsr = 0x8000;
                }
                else
                {
                    toneReg[latchedCh] = (ushort)((toneReg[latchedCh] & 0x00F) | ((val & 0x3F) << 4));
                }
            }
        }

        public byte[] GetTelemetry()
        {
            // 8 bytes: 4x vol + 4x toneReg LSB/mode
            return new byte[]
            {
                volReg[0], volReg[1], volReg[2], volReg[3],
                (byte)(toneReg[0] & 0xFF), (byte)(toneReg[1] & 0xFF),
                (byte)(toneReg[2] & 0xFF), (byte)(toneReg[3] & 0x07),
            };
        }

        /// <summary>Generate one mono sample at 44100 Hz (PSG clock = 3.579545 MHz / 16).</summary>
        public double NextSample(double sampleRate = 44100.0)
        {
            const double psgTickRate = 3579545.0 / 16.0; // ~223,721.56 Hz
            double ticksPerSample = psgTickRate / sampleRate;
            double mix = 0.0;

            int ch3Edges = 0;
            for(int ch = 0; ch < 3; ch++)
            {
                int period = toneReg[ch] == 0 ? 1 : toneReg[ch];
                phase[ch] += ticksPerSample;
                if(phase[ch] >= period)
                {
                    int flips = (int)(phase[ch] / period);
                    phase[ch] -= flips * period;
                    if((flips & 1) != 0) polarity[ch] = -polarity[ch];
                    if(ch == 2) ch3Edges = flips;
                }
                mix += polarity[ch] * VolTable[volReg[ch]];
            }

            // Noise channel (mode 3 clocks directly from Tone 2 / Ch3 divider edges)
            int nRateBits = toneReg[3] & 3;
            bool whiteNoise = (toneReg[3] & 4) != 0;
            if(nRateBits == 3)
            {
                for(int e = 0; e < ch3Edges; e++)
                {
                    polarity[3] = -polarity[3];
                    if(polarity[3] > 0)
                    {
                        int fb = whiteNoise ? (((lfsr & 1) ^ ((lfsr >> 3) & 1)) & 1) : (lfsr & 1);
                        lfsr = (ushort)((lfsr >> 1) | (fb << 15));
                    }
                }
            }
            else
            {
                int nPeriod = nRateBits == 0 ? 16 : (nRateBits == 1 ? 32 : 64);
                phase[3] += ticksPerSample;
                while(phase[3] >= nPeriod)
                {
                    phase[3] -= nPeriod;
                    polarity[3] = -polarity[3];
                    if(polarity[3] > 0)
                    {
                        int fb = whiteNoise ? (((lfsr & 1) ^ ((lfsr >> 3) & 1)) & 1) : (lfsr & 1);
                        lfsr = (ushort)((lfsr >> 1) | (fb << 15));
                    }
                }
            }
            mix += ((lfsr & 1) != 0 ? 1.0 : 0.0) * VolTable[volReg[3]];
            return mix * 0.20;
        }
    }
}
