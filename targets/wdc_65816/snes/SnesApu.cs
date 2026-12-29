using System;

namespace Antmicro.Renode.Peripherals.Sound
{
    /// <summary>
    /// Super Nintendo (SNES) S-APU Bridge: Sony SPC700 (1.024 MHz) + S-DSP (32 kHz native 8-voice BRR)
    /// plus lightweight fallback synth gated strictly to the built-in 65C816 demo ROM.
    /// </summary>
    public class SnesApu
    {
        public readonly SnesSpc700 Spc = new SnesSpc700();
        public bool EnableDemoSynth { get; set; }
        public Action<short, short> OnSample32k { get; set; }
        private int masterCycleRem;
        private int dspSampleDiv;

        // Lightweight 4-voice synth for built-in demo ROM
        private readonly double[] phase = new double[4];
        private readonly double[] freq = new double[4];
        private readonly double[] env = new double[4];
        private readonly int[] waveType = { 0, 1, 2, 0 };

        public byte[] ApuToCpu => Spc.ApuToCpu;

        public void Reset()
        {
            Spc.Reset();
            masterCycleRem = 0;
            dspSampleDiv = 0;
            for(int i = 0; i < 4; i++)
            {
                phase[i] = 0;
                freq[i] = 0;
                env[i] = 0;
            }
        }

        public byte ReadPort(int idx) => Spc.ApuToCpu[idx & 3];

        public void WritePort(int idx, byte val)
        {
            idx &= 3;
            Spc.CpuToApu[idx] = val;

            // Built-in demo ROM quick synth trigger ($2141 = $FE)
            if(EnableDemoSynth && idx == 1 && val == 0xFE)
            {
                int v = Spc.CpuToApu[0] & 3;
                byte note = Spc.CpuToApu[2];
                waveType[v] = Spc.CpuToApu[3] & 3;
                if(note == 0) env[v] = 0;
                else { freq[v] = 440.0 * Math.Pow(2.0, (note - 69) / 12.0); env[v] = 0.28; }
            }
        }

        public void StepMasterCycles(int masterCycles)
        {
            // Unified integer timebase: 21.477272 MHz / 21 ≈ 1.024 MHz SPC700, 1 S-DSP sample per 32 SPC clocks
            masterCycleRem += masterCycles;
            int totalSpc = masterCycleRem / 21;
            masterCycleRem -= totalSpc * 21;
            while(totalSpc > 0)
            {
                int chunk = Math.Min(totalSpc, 32 - dspSampleDiv);
                Spc.StepCycles(chunk);
                totalSpc -= chunk;
                dspSampleDiv += chunk;
                if(dspSampleDiv >= 32)
                {
                    dspSampleDiv -= 32;
                    StepSample32k(out short l, out short r);
                    OnSample32k?.Invoke(l, r);
                }
            }
        }

        public void StepSample32k(out short left, out short right)
        {
            Spc.Dsp.StepSample32k(out short dspL, out short dspR);
            double mixL = dspL;
            double mixR = dspR;

            if(EnableDemoSynth)
            {
                const double sr = 32000.0;
                for(int i = 0; i < 4; i++)
                {
                    if(env[i] > 0.001 && freq[i] > 10.0)
                    {
                        double ph = phase[i];
                        double s = waveType[i] == 0 ? (ph < 0.5 ? 1.0 : -1.0)
                                 : waveType[i] == 1 ? (4.0 * Math.Abs(ph - 0.5) - 1.0)
                                 : (2.0 * ph - 1.0);
                        double add = s * env[i] * 22000.0;
                        mixL += add;
                        mixR += add;
                        ph += freq[i] / sr;
                        if(ph >= 1.0) ph -= 1.0;
                        phase[i] = ph;
                        env[i] *= 0.99984;
                    }
                }
            }

            left = (short)Math.Max(-32768.0, Math.Min(32767.0, mixL));
            right = (short)Math.Max(-32768.0, Math.Min(32767.0, mixR));
        }
    }
}
