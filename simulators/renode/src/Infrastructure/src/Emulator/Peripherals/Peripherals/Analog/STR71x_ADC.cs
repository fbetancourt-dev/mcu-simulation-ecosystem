//
// Copyright (c) 2026 Antmicro / MCU Simulation Ecosystem
//
// This file is licensed under the MIT License.
// Full license text is available in 'licenses/MIT.txt'.
//
using System;

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Miscellaneous;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Analog
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_ADC : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_ADC(IMachine machine, STR71x_APBBridge apb = null, int apbBit = -1, STR71x_PRCCU prccu = null) : base(machine)
        {
            this.apb = apb;
            this.apbBit = apbBit;
            this.prccu = prccu;
            IRQ = new GPIO();

            var clockHz = prccu != null && prccu.CurrentApb2ClockHz > 0 ? prccu.CurrentApb2ClockHz : DefaultApb2ClockHz;
            conversionTimer = new LimitTimer(machine.ClockSource, clockHz, this, "adc_conv", limit: 1, direction: Direction.Ascending, enabled: false, workMode: WorkMode.Periodic, eventEnabled: true);
            conversionTimer.LimitReached += OnConversionTimerTick;

            if(prccu != null)
            {
                prccu.PeripheralClockChanged += newHz =>
                {
                    if(newHz > 0)
                    {
                        conversionTimer.Frequency = newHz;
                    }
                };
                prccu.AdcPowerChanged += OnAdcPowerChanged;
            }
            if(apb != null && apbBit >= 0)
            {
                adcClockEnabled = apb.IsPeripheralClockEnabled(apbBit);
                apb.ClockGatingChanged += OnClockGatingChanged;
            }

            DefineRegisters();
            Reset();
        }

        public override void WriteDoubleWord(long offset, uint value)
        {
            if(apb != null && apbBit >= 0 && !apb.IsPeripheralClockEnabled(apbBit))
            {
                return;
            }
            base.WriteDoubleWord(offset, value);
        }

        public override void Reset()
        {
            base.Reset();
            csr = 0;
            cpr = 5;
            roundRobinChannel = 0;
            Array.Clear(data, 0, data.Length);
            conversionTimer.Enabled = false;
            if(apb != null && apbBit >= 0)
            {
                adcClockEnabled = apb.IsPeripheralClockEnabled(apbBit);
            }
            UpdateTimerPeriod();
            IRQ.Unset();
        }

        public void SetChannelVoltage(int ch, double volts)
        {
            if(ch < 0 || ch >= ChannelCount)
            {
                return;
            }
            channelVoltages[ch] = Math.Max(0.0, Math.Min(2.5, volts));
        }

        public double GetChannelVoltage(int ch)
        {
            return (ch >= 0 && ch < ChannelCount) ? channelVoltages[ch] : 0.0;
        }

        public GPIO IRQ { get; }

        public long Size => 0x1000;

        private bool IsAdcPowerEnabled()
        {
            // Read the PRCCU property (not ReadDoubleWord) so BOOTCR write callbacks cannot re-enter.
            return prccu == null || prccu.IsAdcEnabled;
        }

        private bool IsConversionAllowed()
        {
            return IsAdcPowerEnabled() && (apb == null || apbBit < 0 || apb.IsPeripheralClockEnabled(apbBit));
        }

        private void OnAdcPowerChanged(bool enabled)
        {
            if(enabled)
            {
                RestartConversionTimer();
            }
            else
            {
                conversionTimer.Enabled = false;
            }
            // RM0002 §14.3.6: powering the analog section off does not clear DA/OR latches.
            UpdateInterrupt();
        }

        private void OnClockGatingChanged(uint ckdis)
        {
            if(apb == null || apbBit < 0)
            {
                return;
            }
            var enabled = (ckdis & (1u << apbBit)) == 0;
            if(enabled == adcClockEnabled)
            {
                return;
            }
            adcClockEnabled = enabled;
            RestartConversionTimer();
        }

        private static ushort EncodeSigned12Bit(double volts)
        {
            // STR71x sigma-delta ADC: 12-bit two's complement centered at 1.25V = 0x0000
            // Left-aligned in bits [15:4] with bits [3:0] = 0 (RM0002 §14.3.2 / §14.4.1):
            // 0.0V = 0x8000 (-2048 << 4), 1.25V = 0x0000, 2.5V = 0x7FF0 (+2047 << 4)
            var clamped = Math.Max(0.0, Math.Min(2.5, volts));
            var raw = (int)Math.Round(((clamped - 1.25) / 1.25) * 2048.0);
            if(raw < -2048)
            {
                raw = -2048;
            }
            else if(raw > 2047)
            {
                raw = 2047;
            }
            return (ushort)((raw & 0x0FFF) << 4);
        }

        private ulong ComputePeriodTicks()
        {
            // RM0002 §14.4.2: fMod = PCLK2 / (2 * PRESC)
            // Single-channel (AXT=1): 2048 modulator cycles per delivered sample
            // Round-robin (AXT=0): 1 channel published every 512 modulator cycles (each of 4 channels every 2048 cycles)
            var presc = Math.Max(2u, (uint)(cpr & 0x0FFF));
            var modulatorCycles = (csr & BitAXT) != 0 ? 2048ul : 512ul;
            return (ulong)presc * 2ul * modulatorCycles;
        }

        private void UpdateTimerPeriod()
        {
            conversionTimer.Limit = ComputePeriodTicks();
        }

        // Restart the conversion with the new period. Disabling the timer BEFORE changing
        // Limit is essential: with AutoUpdate=false a stale count above the new period
        // would otherwise fire a spurious tick during the Limit exchange, re-latching DAx
        // immediately after a write-0 clear.
        private void RestartConversionTimer()
        {
            conversionTimer.Enabled = false;
            UpdateTimerPeriod();
            conversionTimer.Value = 0;
            conversionTimer.Enabled = IsConversionAllowed();
        }

        private void OnConversionTimerTick()
        {
            if(!IsConversionAllowed())
            {
                return;
            }

            if((csr & BitAXT) != 0)
            {
                var ch = (csr >> 4) & 0x03;
                SampleChannel(ch);
            }
            else
            {
                SampleChannel(roundRobinChannel);
                roundRobinChannel = (roundRobinChannel + 1) % ChannelCount;
            }
            UpdateInterrupt();
        }

        private void SampleChannel(int ch)
        {
            var daBit = (ushort)(1 << ch);
            if((csr & daBit) != 0)
            {
                csr |= BitOR;
            }
            data[ch] = EncodeSigned12Bit(channelVoltages[ch]);
            csr |= daBit;
        }

        private void UpdateInterrupt()
        {
            var da = csr & MaskDA;
            var ie = (csr >> 8) & MaskDA;
            IRQ.Set((da & ie) != 0);
        }

        private void DefineRegisters()
        {
            Registers.CSR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => csr,
                    writeCallback: (_, val) =>
                    {
                        var v = (ushort)val;
                        // DA[3:0] (bits 3:0) and OR (bit 13) are cleared by writing 0; writing 1 has no effect
                        var nextDa = (ushort)(csr & v & MaskDA);
                        var nextOr = (ushort)(csr & v & BitOR);
                        var writable = (ushort)(v & (MaskIE | BitAXT | MaskA));
                        var oldConfig = (ushort)(csr & (MaskA | BitAXT));
                        csr = (ushort)(writable | nextDa | nextOr);
                        var newConfig = (ushort)(csr & (MaskA | BitAXT));
                        if(oldConfig != newConfig)
                        {
                            // AXT/channel changed: the conversion in progress is invalid, restart it
                            RestartConversionTimer();
                        }
                        else if(IsAdcPowerEnabled())
                        {
                            // DAx-only clear (or IE change): conversion continues untouched
                            conversionTimer.Enabled = true;
                        }
                        UpdateInterrupt();
                    }, name: "ADC_CSR")
                .WithReservedBits(16, 16);

            Registers.CPR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => 0,
                    writeCallback: (_, val) =>
                    {
                        cpr = (ushort)(val & 0x0FFF);
                        if(conversionTimer.Limit != ComputePeriodTicks())
                        {
                            RestartConversionTimer();
                        }
                        else if(IsAdcPowerEnabled())
                        {
                            conversionTimer.Enabled = true;
                        }
                    },
                    name: "ADC_CPR")
                .WithReservedBits(16, 16);

            for(var i = 0; i < ChannelCount; i++)
            {
                var ch = i;
                RegistersCollection.DefineRegister(ch * 8)
                    .WithValueField(0, 16, FieldMode.Read,
                        valueProviderCallback: _ => data[ch],
                        name: $"ADC_DATA{ch}")
                    .WithReservedBits(16, 16);
            }
        }

        private readonly double[] channelVoltages = { 1.65, 2.10, 0.625, 1.25 };
        private readonly ushort[] data = new ushort[ChannelCount];
        private readonly STR71x_APBBridge apb;
        private readonly int apbBit;
        private readonly STR71x_PRCCU prccu;
        private readonly LimitTimer conversionTimer;
        private ushort csr;
        private ushort cpr;
        private int roundRobinChannel;
        private bool adcClockEnabled = true;

        private const int ChannelCount = 4;
        private const ulong DefaultApb2ClockHz = 48000000ul;

        private const ushort MaskDA = 0x000F;
        private const ushort MaskA  = 0x0030;
        private const ushort BitAXT = 0x0040;
        private const ushort MaskIE = 0x0F00;
        private const ushort BitOR  = 0x2000;

        private enum Registers : long
        {
            CSR = 0x20,
            CPR = 0x30,
        }
    }
}
