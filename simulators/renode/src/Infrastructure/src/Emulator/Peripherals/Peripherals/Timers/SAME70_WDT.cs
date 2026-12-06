//
// Copyright (c) 2026 Francisco Betancourt
//
// This file is licensed under the MIT License.
//

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Timers
{
    public class SAME70_WDT : BasicDoubleWordPeripheral, IKnownSize
    {
        public SAME70_WDT(IMachine machine, uint key = 0xA5u, uint resetMode = 0x3FFF2FFFu) : base(machine)
        {
            this.key = key;
            this.resetMode = resetMode;
            IRQ = new GPIO();
            DefineRegisters();
            Reset();
        }

        public override void Reset()
        {
            base.Reset();
            mr = resetMode;
            mrWritten = false;
            sr = 0;
            IRQ.Unset();
        }

        public long Size => 0x10;

        public GPIO IRQ { get; }

        private void DefineRegisters()
        {
            Registers.Control.Define(this)
                .WithValueField(0, 32, FieldMode.Write, writeCallback: (_, val) =>
                {
                    uint v = (uint)val;
                    if((v >> 24) == key && (v & 0x1u) != 0)
                    {
                        // Watchdog counter reloaded
                        this.Log(LogLevel.Noisy, "ATSAME70 WDT: Counter restarted with key 0x{0:X2}", key);
                    }
                    else
                    {
                        this.Log(LogLevel.Warning, "ATSAME70 WDT: Invalid WDT_CR write 0x{0:X8} (expected key 0x{1:X2})", v, key);
                    }
                }, name: "WDT_CR");

            Registers.Mode.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => mr,
                    writeCallback: (_, val) =>
                    {
                        // Silicon Truth: WDT_MR is Write-Once-After-Reset
                        if(!mrWritten)
                        {
                            mr = (uint)val;
                            mrWritten = true;
                            this.Log(LogLevel.Noisy, "ATSAME70 WDT: WDT_MR latched to 0x{0:X8}", mr);
                        }
                        else
                        {
                            this.Log(LogLevel.Warning, "ATSAME70 WDT: Ignored secondary write to Write-Once WDT_MR (0x{0:X8})", (uint)val);
                        }
                    }, name: "WDT_MR");

            Registers.Status.Define(this)
                .WithValueField(0, 32, FieldMode.Read, valueProviderCallback: _ =>
                {
                    uint v = sr;
                    sr = 0;
                    IRQ.Unset();
                    return v;
                }, name: "WDT_SR");
        }

        private readonly uint key;
        private readonly uint resetMode;
        private uint mr;
        private bool mrWritten;
        private uint sr;

        private enum Registers : long
        {
            Control = 0x00,
            Mode = 0x04,
            Status = 0x08,
        }
    }
}
