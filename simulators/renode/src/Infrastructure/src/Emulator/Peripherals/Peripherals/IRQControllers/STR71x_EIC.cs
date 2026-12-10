//
// Copyright (c) 2026 Antmicro / MCU Simulation Ecosystem
//
// This file is licensed under the MIT License.
// Full license text is available in 'licenses/MIT.txt'.
//
using System;

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.CPU;
using Antmicro.Renode.Peripherals.Miscellaneous;

namespace Antmicro.Renode.Peripherals.IRQControllers
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_EIC : BasicDoubleWordPeripheral, IIRQController, IKnownSize
    {
        public STR71x_EIC(IMachine machine, STR71x_APBBridge apb = null, int apbBit = -1) : base(machine)
        {
            this.apb = apb;
            this.apbBit = apbBit;
            IRQ = new GPIO();
            FIQ = new GPIO();
            sir = new uint[NumberOfChannels];
            prioStack = new uint[StackDepth];
            cicrStack = new uint[StackDepth];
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

        private readonly STR71x_APBBridge apb;
        private readonly int apbBit;

        public void OnGPIO(int number, bool value)
        {
            if(number < 0 || number >= NumberOfChannels + 2)
            {
                this.Log(LogLevel.Warning, "Invalid GPIO number {0}", number);
                return;
            }

            lock(irqLock)
            {
                if(number >= NumberOfChannels)
                {
                    // Dedicated external FIQ0 / FIQ1 lines (channels 32..33) -> FIP in bits [3:2]
                    if(value)
                    {
                        fir |= (1u << (2 + number - NumberOfChannels));
                    }
                    UpdateInterrupts();
                    return;
                }

                gpioState[number] = value;
                if(number == 0 && (fir & 0x1u) != 0)
                {
                    // TIM0 routed to FIQ0 when EIC_FIR.FIE0 is enabled
                    if(value)
                    {
                        fir |= (1u << 2);
                    }
                    UpdateInterrupts();
                    return;
                }
                if(number == 4 && (fir & 0x2u) != 0)
                {
                    // WDG routed to FIQ1 when EIC_FIR.FIE1 is enabled
                    if(value)
                    {
                        fir |= (1u << 3);
                    }
                    UpdateInterrupts();
                    return;
                }
                if(value)
                {
                    ipr |= (1u << number);
                }
                UpdateInterrupts();
            }
        }

        public override void Reset()
        {
            base.Reset();
            lock(irqLock)
            {
                icr = 0x0;
                cicr = 0;
                cipr = 0;
                ivr = 0;
                fir = 0;
                ier = 0;
                ipr = 0;
                sp = 0;
                Array.Clear(sir, 0, sir.Length);
                Array.Clear(prioStack, 0, prioStack.Length);
                Array.Clear(cicrStack, 0, cicrStack.Length);
                Array.Clear(gpioState, 0, gpioState.Length);
                isInWaitState = false;
                ivrReadSinceLastPending = false;
                IRQ.Unset();
                FIQ.Unset();
            }
        }

        public bool IsInWaitState
        {
            get
            {
                lock(irqLock)
                {
                    return isInWaitState;
                }
            }
        }

        public bool HasPendingInterruptWithoutIvrRead
        {
            get
            {
                lock(irqLock)
                {
                    var irqPending = (icr & 0x1u) != 0 && FindBestPendingIrq(out _, out var bestPrio) && bestPrio > (cipr & 0xFu);
                    var fiqPending = (icr & 0x2u) != 0 && ((fir & 0x3u) & ((fir >> 2) & 0x3u)) != 0;
                    return (irqPending && !ivrReadSinceLastPending) || fiqPending;
                }
            }
        }

        public GPIO IRQ { get; }
        public GPIO FIQ { get; }

        public long Size => 0x800;

        private void DefineRegisters()
        {
            Registers.ICR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => { lock(irqLock) { return icr; } },
                    writeCallback: (_, val) =>
                    {
                        lock(irqLock)
                        {
                            icr = (uint)val & 0x3u;
                            UpdateInterrupts();
                        }
                    }, name: "ICR");

            Registers.CICR.Define(this)
                .WithValueField(0, 32, FieldMode.Read,
                    valueProviderCallback: _ => { lock(irqLock) { return cicr; } },
                    name: "CICR");

            Registers.CIPR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => { lock(irqLock) { return cipr; } },
                    writeCallback: (_, val) =>
                    {
                        lock(irqLock)
                        {
                            cipr = (uint)val & 0xFu;
                            if(cipr == 0)
                            {
                                sp = 0;
                            }
                            UpdateInterrupts();
                        }
                    }, name: "CIPR");

            Registers.IVR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ =>
                    {
                        lock(irqLock)
                        {
                            if(isInWaitState && (icr & 0x1u) != 0 && FindBestPendingIrq(out var bestCh, out var bestPrio) && bestPrio > (cipr & 0xFu))
                            {
                                CheckCpuIrqMode();
                                if(sp < StackDepth)
                                {
                                    prioStack[sp] = cipr & 0xFu;
                                    cicrStack[sp] = cicr & 0x1Fu;
                                    sp++;
                                }
                                cicr = (uint)bestCh;
                                cipr = bestPrio;
                                var offsetVal = (sir[bestCh] >> 16) & 0xFFFFu;
                                ivr = (ivr & 0xFFFF0000u) | offsetVal;
                                isInWaitState = false;
                                ivrReadSinceLastPending = true;
                                UpdateInterrupts();
                            }
                            return ivr;
                        }
                    },
                    writeCallback: (_, val) =>
                    {
                        lock(irqLock)
                        {
                            ivr = (ivr & 0xFFFFu) | ((uint)val & 0xFFFF0000u);
                        }
                    }, name: "IVR");

            Registers.FIR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => { lock(irqLock) { return fir; } },
                    writeCallback: (_, val) =>
                    {
                        lock(irqLock)
                        {
                            var v = (uint)val;
                            // FIE[1:0] = bits [1:0] (RW), FIP[1:0] = bits [3:2] (rc_w1)
                            fir = (fir & ~0x3u) | (v & 0x3u);
                            fir &= ~(v & 0xCu);
                            UpdateInterrupts();
                        }
                    }, name: "FIR");

            Registers.IER.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => { lock(irqLock) { return ier; } },
                    writeCallback: (_, val) =>
                    {
                        lock(irqLock)
                        {
                            ier = (uint)val;
                            UpdateInterrupts();
                        }
                    }, name: "IER");

            Registers.IPR.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => { lock(irqLock) { return ipr; } },
                    writeCallback: (_, val) =>
                    {
                        lock(irqLock)
                        {
                            var v = (uint)val;
                            var wasPending = ipr;
                            ipr &= ~v;
                            if((icr & 0x1u) != 0 && sp > 0 && ((v & wasPending) & (1u << (int)(cicr & 0x1Fu))) != 0)
                            {
                                sp--;
                                cipr = prioStack[sp];
                                cicr = cicrStack[sp];
                            }
                            // Re-latch any still-asserted level-active IRQ lines (unless routed to FIQ)
                            for(var ch = 0; ch < NumberOfChannels; ch++)
                            {
                                if(ch == 0 && (fir & 0x1u) != 0)
                                {
                                    continue;
                                }
                                if(ch == 4 && (fir & 0x2u) != 0)
                                {
                                    continue;
                                }
                                if(gpioState[ch])
                                {
                                    ipr |= (1u << ch);
                                }
                            }
                            UpdateInterrupts();
                        }
                    }, name: "IPR");

            Registers.SIR0.DefineMany(this, NumberOfChannels, (reg, idx) =>
            {
                reg.WithValueField(0, 32,
                    valueProviderCallback: _ => { lock(irqLock) { return sir[idx]; } },
                    writeCallback: (_, val) =>
                    {
                        lock(irqLock)
                        {
                            sir[idx] = (uint)val & 0xFFFF000Fu;
                            UpdateInterrupts();
                        }
                    }, name: $"SIR{idx}");
            });
        }

        private bool FindBestPendingIrq(out int bestChannel, out uint bestPriority)
        {
            bestChannel = -1;
            bestPriority = 0;
            var active = ipr & ier;
            if(active == 0)
            {
                return false;
            }

            for(var ch = 0; ch < NumberOfChannels; ch++)
            {
                if((active & (1u << ch)) != 0)
                {
                    var prio = sir[ch] & 0xFu;
                    if(prio > bestPriority || (prio == bestPriority && ch > bestChannel))
                    {
                        bestPriority = prio;
                        bestChannel = ch;
                    }
                }
            }
            return bestChannel >= 0;
        }

        private void CheckCpuIrqMode()
        {
            try
            {
                var sysbus = machine.GetSystemBus(this);
                foreach(var cpu in sysbus.GetCPUs())
                {
                    var cpsrProp = cpu.GetType().GetProperty("CPSR");
                    if(cpsrProp != null)
                    {
                        var val = cpsrProp.GetValue(cpu);
                        if(val is RegisterValue regVal && (regVal.RawValue & 0x1Fu) != 0x12u)
                        {
                            this.Log(LogLevel.Noisy, "EIC_IVR read while CPU mode is 0x{0:X2} (not IRQ 0x12)", regVal.RawValue & 0x1Fu);
                        }
                    }
                }
            }
            catch
            {
                // Ignore if CPU/sysbus does not expose CPSR
            }
        }

        private void UpdateInterrupts()
        {
            var irqActive = (icr & 0x1u) != 0 && FindBestPendingIrq(out _, out var bestPrio) && bestPrio > (cipr & 0xFu);
            if(irqActive && !isInWaitState)
            {
                ivrReadSinceLastPending = false;
            }
            isInWaitState = irqActive;
            IRQ.Set(irqActive);

            var fiqPending = (fir & 0x3u) & ((fir >> 2) & 0x3u);
            var fiqActive = (icr & 0x2u) != 0 && fiqPending != 0;
            FIQ.Set(fiqActive);
        }

        private uint icr;
        private uint cicr;
        private uint cipr;
        private uint ivr;
        private uint fir;
        private uint ier;
        private uint ipr;
        private int sp;
        private bool isInWaitState;
        private bool ivrReadSinceLastPending;

        private readonly uint[] sir;
        private readonly uint[] prioStack;
        private readonly uint[] cicrStack;
        private readonly bool[] gpioState = new bool[NumberOfChannels];
        private readonly object irqLock = new object();

        private const int NumberOfChannels = 32;
        private const int StackDepth = 15;

        private enum Registers : long
        {
            ICR  = 0x00,
            CICR = 0x04,
            CIPR = 0x08,
            IVR  = 0x18,
            FIR  = 0x1C,
            IER  = 0x20,
            IPR  = 0x40,
            SIR0 = 0x60,
        }
    }
}
