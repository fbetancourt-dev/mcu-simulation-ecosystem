//
// Copyright (c) 2010-2025 Antmicro
//
// This file is licensed under the MIT License.
// Full license text is available in 'licenses/MIT.txt'.
//
using System.Linq;

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.GPIOPort
{
    public class SAM4S_PIO : BaseGPIOPort, IDoubleWordPeripheral, IProvidesRegisterCollection<DoubleWordRegisterCollection>, IKnownSize
    {
        // Status register reset value is defined at product level, thus there's an appropriate variable in the constructor
        public SAM4S_PIO(IMachine machine, uint statusRegisterResetVal = 0xFFFFFFFF) : base(machine, NumberOfPins)
        {
            innerLock = new object();
            IRQ = new GPIO();
            irqManager = new GPIOInterruptManager(IRQ, State);
            enabled = new IFlagRegisterField[NumberOfPins];
            useAdditionalIrqMode = new IFlagRegisterField[NumberOfPins];
            selectEdgeLevel = new IFlagRegisterField[NumberOfPins];
            selectFallRiseLowHigh = new IFlagRegisterField[NumberOfPins];
            outputData = new IFlagRegisterField[NumberOfPins];
            outputDataWriteEnabled = new IFlagRegisterField[NumberOfPins];

            irqManager = new GPIOInterruptManager(IRQ, State);
            ResetDirection();
            RegistersCollection = new DoubleWordRegisterCollection(this);
            DefineRegisters(statusRegisterResetVal);
        }

        public uint ReadDoubleWord(long offset)
        {
            lock(innerLock)
            {
                return RegistersCollection.Read(offset);
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            lock(innerLock)
            {
                RegistersCollection.Write(offset, value);
            }
        }

        public override void OnGPIO(int number, bool value)
        {
            if(!CheckPinNumber(number))
            {
                return;
            }

            lock(innerLock)
            {
                if((irqManager.PinDirection[number] & GPIOInterruptManager.Direction.Input) == 0)
                {
                    this.Log(LogLevel.Warning, "Writing to an output GPIO pin #{0}", number);
                    return;
                }

                base.OnGPIO(number, value);
                irqManager.RefreshInterrupts();
            }
        }

        public override void Reset()
        {
            lock(innerLock)
            {
                base.Reset();
                irqManager.Reset();
                ResetDirection();
                RegistersCollection.Reset();
                ifsr = 0;
                mdsr = 0;
                pusr = 0;
                abcdsr1 = 0;
                abcdsr2 = 0;
                ifscsr = 0;
                scdr = 0;
                ppdsr = 0;
                schmitt = 0;
            }
        }

        public DoubleWordRegisterCollection RegistersCollection { get; }

        public GPIO IRQ { get; }

        public long Size => 0x200;

        private void ResetDirection()
        {
            for(int i = 0; i < NumberOfPins; i++)
            {
                irqManager.PinDirection[i] = GPIOInterruptManager.Direction.Input;
            }
        }

        private void DefineRegisters(uint statusRegisterResetVal)
        {
            Registers.PioEnable.Define(this)
                .WithFlags(0, 32, FieldMode.WriteOneToClear,
                        writeCallback: (i, _, value) =>
                        {
                            if(value)
                            {
                                if((wpmr & 1u) != 0)
                                {
                                    wpsr = 1u | (0x00u << 8);
                                    return;
                                }
                                enabled[i].Value = true;
                                UpdateIOLine(i);
                            }
                        },
                        name: "PER")
            ;

            Registers.PioDisable.Define(this)
                .WithFlags(0, 32, FieldMode.WriteOneToClear,
                        writeCallback: (i, _, value) =>
                        {
                            if(value)
                            {
                                if((wpmr & 1u) != 0)
                                {
                                    wpsr = 1u | (0x04u << 8);
                                    return;
                                }
                                enabled[i].Value = false;
                                UpdateIOLine(i);
                            }
                        },
                        name: "PDR")
            ;

            Registers.PioStatus.Define(this, statusRegisterResetVal)
                .WithFlags(0, 32, out enabled, FieldMode.Read, name: "PSR")
            ;

            Registers.OutputEnable.Define(this)
                .WithFlags(0, 32, FieldMode.WriteOneToClear,
                        writeCallback: (i, _, value) =>
                        {
                            if(value)
                            {
                                if((wpmr & 1u) != 0)
                                {
                                    wpsr = 1u | (0x10u << 8);
                                    return;
                                }
                                irqManager.PinDirection[i] |= GPIOInterruptManager.Direction.Output;
                                UpdateIOLine(i);
                            }
                        },
                        name: "OER")
            ;

            Registers.OutputDisable.Define(this)
                .WithFlags(0, 32, FieldMode.WriteOneToClear,
                        writeCallback: (i, _, value) =>
                        {
                            if(value)
                            {
                                if((wpmr & 1u) != 0)
                                {
                                    wpsr = 1u | (0x14u << 8);
                                    return;
                                }
                                irqManager.PinDirection[i] &= ~GPIOInterruptManager.Direction.Output;
                                UpdateIOLine(i);
                            }
                        },
                        name: "ODR")
            ;

            Registers.OutputStatus.Define(this)
                .WithFlags(0, 32, FieldMode.Read,
                        valueProviderCallback: (i, _) =>
                        {
                            return (irqManager.PinDirection[i] & GPIOInterruptManager.Direction.Output) != 0;
                        },
                        name: "OSR")
            ;

            Registers.GlitchInputFilterEnable.Define(this)
                .WithValueField(0, 32, FieldMode.Write, writeCallback: (_, v) => { if((wpmr & 1u) != 0) { wpsr = 1u | (0x20u << 8); return; } ifsr |= (uint)v; }, name: "IFER");

            Registers.GlitchInputFilterDisable.Define(this)
                .WithValueField(0, 32, FieldMode.Write, writeCallback: (_, v) => { if((wpmr & 1u) != 0) { wpsr = 1u | (0x24u << 8); return; } ifsr &= ~(uint)v; }, name: "IFDR");

            Registers.GlitchInputFilterStatus.Define(this)
                .WithValueField(0, 32, FieldMode.Read, valueProviderCallback: _ => ifsr, name: "IFSR");

            Registers.SetOutputData.Define(this)
                .WithFlags(0, 32, FieldMode.WriteOneToClear,
                        writeCallback: (i, _, value) =>
                        {
                            if(value)
                            {
                                outputData[i].Value = true;
                                UpdateIOLine(i);
                            }
                        },
                        name: "SODR")
            ;

            Registers.ClearOutputData.Define(this)
                .WithFlags(0, 32, FieldMode.WriteOneToClear,
                        writeCallback: (i, _, value) =>
                        {
                            if(value)
                            {
                                outputData[i].Value = false;
                                UpdateIOLine(i);
                            }
                        },
                        name: "CODR")
            ;

            Registers.OutputDataStatus.Define(this)
                .WithFlags(0, 32, out outputData,
                        writeCallback: (i, _, value) =>
                        {
                            // Bits in this register can be Read/Write if 1 is set in OutputWriteEnable
                            if(outputDataWriteEnabled[i].Value)
                            {
                                outputData[i].Value = value;
                                UpdateIOLine(i);
                            }
                        },
                        name: "ODSR")
            ;

            Registers.PinDataStatus.Define(this)
                .WithFlags(0, 32, FieldMode.Read, valueProviderCallback: (i, _) => State[i], name: "PDSR")
            ;

            Registers.InterruptEnable.Define(this)
                .WithFlags(0, 32, FieldMode.WriteOneToClear,
                        writeCallback: (i, _, value) =>
                        {
                            if(value)
                            {
                                irqManager.InterruptEnable[i] = true;
                            }
                        },
                        name: "IER")
            ;

            Registers.InterruptDisable.Define(this)
                .WithFlags(0, 32, FieldMode.WriteOneToClear,
                        writeCallback: (i, _, value) =>
                        {
                            if(value)
                            {
                                irqManager.InterruptEnable[i] = false;
                            }
                        },
                        name: "IDR")
            ;

            Registers.InterruptMask.Define(this)
                .WithFlags(0, 32, FieldMode.Read, valueProviderCallback: (i, _) => irqManager.InterruptEnable[i], name: "IMR")
            ;

            Registers.InterruptStatus.Define(this)
                .WithFlags(0, 32, FieldMode.Read,
                        valueProviderCallback: (i, _) =>
                        {
                            var result = irqManager.ActiveInterrupts.ElementAt(i);
                            irqManager.ClearInterrupt(i);
                            return result;
                        },
                        name: "ISR")
            ;

            Registers.MultiDriverEnable.Define(this)
                .WithValueField(0, 32, FieldMode.Write, writeCallback: (_, v) => { if((wpmr & 1u) != 0) { wpsr = 1u | (0x50u << 8); return; } mdsr |= (uint)v; }, name: "MDER");

            Registers.MultiDriverDisable.Define(this)
                .WithValueField(0, 32, FieldMode.Write, writeCallback: (_, v) => { if((wpmr & 1u) != 0) { wpsr = 1u | (0x54u << 8); return; } mdsr &= ~(uint)v; }, name: "MDDR");

            Registers.MultiDriverStatus.Define(this)
                .WithValueField(0, 32, FieldMode.Read, valueProviderCallback: _ => mdsr, name: "MDSR");

            Registers.PullUpDisable.Define(this)
                .WithValueField(0, 32, FieldMode.Write, writeCallback: (_, v) => { if((wpmr & 1u) != 0) { wpsr = 1u | (0x60u << 8); return; } pusr |= (uint)v; }, name: "PUDR");

            Registers.PullUpEnable.Define(this)
                .WithValueField(0, 32, FieldMode.Write, writeCallback: (_, v) => { if((wpmr & 1u) != 0) { wpsr = 1u | (0x64u << 8); return; } pusr &= ~(uint)v; }, name: "PUER");

            Registers.PadPullUpStatus.Define(this)
                .WithValueField(0, 32, FieldMode.Read, valueProviderCallback: _ => pusr, name: "PUSR");

            Registers.PeripheralSelect1.Define(this)
                .WithValueField(0, 32, valueProviderCallback: _ => abcdsr1, writeCallback: (_, v) => { if((wpmr & 1u) != 0) { wpsr = 1u | (0x70u << 8); return; } abcdsr1 = (uint)v; }, name: "ABCDSR1");

            Registers.PeripheralSelect2.Define(this)
                .WithValueField(0, 32, valueProviderCallback: _ => abcdsr2, writeCallback: (_, v) => { if((wpmr & 1u) != 0) { wpsr = 1u | (0x74u << 8); return; } abcdsr2 = (uint)v; }, name: "ABCDSR2");

            Registers.InputFilterSlowClockDisable.Define(this)
                .WithValueField(0, 32, FieldMode.Write, writeCallback: (_, v) => ifscsr &= ~(uint)v, name: "IFSCDR");

            Registers.InputFilterSlowClockEnable.Define(this)
                .WithValueField(0, 32, FieldMode.Write, writeCallback: (_, v) => ifscsr |= (uint)v, name: "IFSCER");

            Registers.InputFilterSlowClockStatus.Define(this)
                .WithValueField(0, 32, FieldMode.Read, valueProviderCallback: _ => ifscsr, name: "IFSCSR");

            Registers.SlowClockDividerDebouncing.Define(this)
                .WithValueField(0, 32, valueProviderCallback: _ => scdr, writeCallback: (_, v) => scdr = (uint)v & 0x3FFFu, name: "SCDR");

            Registers.PadPullDownDisable.Define(this)
                .WithValueField(0, 32, FieldMode.Write, writeCallback: (_, v) => { if((wpmr & 1u) != 0) { wpsr = 1u | (0x90u << 8); return; } ppdsr &= ~(uint)v; }, name: "PPDDR");

            Registers.PadPullDownEnable.Define(this)
                .WithValueField(0, 32, FieldMode.Write, writeCallback: (_, v) => { if((wpmr & 1u) != 0) { wpsr = 1u | (0x94u << 8); return; } ppdsr |= (uint)v; }, name: "PPDER");

            Registers.PadPullDownStatus.Define(this)
                .WithValueField(0, 32, FieldMode.Read, valueProviderCallback: _ => ppdsr, name: "PPDSR");

            Registers.OutputWriteEnable.Define(this)
                .WithFlags(0, 32, FieldMode.WriteOneToClear,
                        writeCallback: (i, _, value) =>
                        {
                            if(value)
                            {
                                if((wpmr & 1u) != 0)
                                {
                                    wpsr = 1u | (0xA0u << 8);
                                    return;
                                }
                                outputDataWriteEnabled[i].Value = true;
                            }
                        },
                        name: "OWER")
            ;

            Registers.OutputWriteDisable.Define(this)
                .WithFlags(0, 32, FieldMode.WriteOneToClear,
                        writeCallback: (i, _, value) =>
                        {
                            if(value)
                            {
                                if((wpmr & 1u) != 0)
                                {
                                    wpsr = 1u | (0xA4u << 8);
                                    return;
                                }
                                outputDataWriteEnabled[i].Value = false;
                            }
                        },
                        name: "OWDR")
            ;

            Registers.OutputWriteStatus.Define(this)
                .WithFlags(0, 32, out outputDataWriteEnabled, FieldMode.Read, name: "OWSR")
            ;

            Registers.AdditionalInterruptModesEnable.Define(this)
                .WithFlags(0, 32, FieldMode.WriteOneToClear,
                        writeCallback: (i, _, value) =>
                        {
                            if(value)
                            {
                                useAdditionalIrqMode[i].Value = true;
                                UpdateInterruptType(i);
                            }
                        },
                        name: "AIMER")
            ;

            Registers.AdditionalInterruptModesDisable.Define(this)
                .WithFlags(0, 32, FieldMode.WriteOneToClear,
                        writeCallback: (i, _, value) =>
                        {
                            if(value)
                            {
                                useAdditionalIrqMode[i].Value = false;
                                UpdateInterruptType(i);
                            }
                        },
                        name: "AIMDR")
            ;

            Registers.AdditionalInterruptModesMask.Define(this)
                .WithFlags(0, 32, out useAdditionalIrqMode, FieldMode.Read, name: "AIMMR")
            ;

            Registers.EdgeSelect.Define(this)
                .WithFlags(0, 32, FieldMode.WriteOneToClear,
                        writeCallback: (i, _, value) =>
                        {
                            if(value)
                            {
                                selectEdgeLevel[i].Value = false;
                                UpdateInterruptType(i);
                            }
                        },
                        name: "ESR")
            ;

            Registers.LevelSelect.Define(this)
                .WithFlags(0, 32, FieldMode.WriteOneToClear,
                        writeCallback: (i, _, value) =>
                        {
                            if(value)
                            {
                                selectEdgeLevel[i].Value = true;
                                UpdateInterruptType(i);
                            }
                        },
                        name: "LSR")
            ;

            Registers.EdgeLevelStatus.Define(this)
                .WithFlags(0, 32, out selectEdgeLevel, FieldMode.Read, name: "ELSR")
            ;

            Registers.FallingEdgeLowLevelSelect.Define(this)
                .WithFlags(0, 32, FieldMode.WriteOneToClear,
                        writeCallback: (i, _, value) =>
                        {
                            if(value)
                            {
                                selectFallRiseLowHigh[i].Value = false;
                                UpdateInterruptType(i);
                            }
                        },
                        name: "FELLSR")
            ;

            Registers.RisingEdgeHighLevelSelect.Define(this)
                .WithFlags(0, 32, FieldMode.WriteOneToClear,
                        writeCallback: (i, _, value) =>
                        {
                            if(value)
                            {
                                selectFallRiseLowHigh[i].Value = true;
                                UpdateInterruptType(i);
                            }
                        },
                        name: "REHLSR")
            ;

            Registers.FallRiseLowHighStatus.Define(this)
                .WithFlags(0, 32, out selectFallRiseLowHigh, FieldMode.Read, name: "FRLHSR")
            ;

            Registers.LockStatus.Define(this)
                .WithTaggedFlags("LOCKSR", 0, 32)
            ;

            Registers.WriteProtectionMode.Define(this)
                .WithValueField(0, 32,
                    valueProviderCallback: _ => wpmr & 1u,
                    writeCallback: (_, val) =>
                    {
                        uint v = (uint)val;
                        if((v & 0xFFFFFF00u) == 0x50494F00u) // "PIO"
                        {
                            wpmr = v & 1u;
                        }
                        else if((wpmr & 1u) != 0)
                        {
                            wpsr = 1u | (0xE4u << 8);
                        }
                    }, name: "WPMR")
            ;

            Registers.WriteProtectionStatus.Define(this)
                .WithValueField(0, 32, FieldMode.Read,
                    valueProviderCallback: _ =>
                    {
                        uint v = wpsr;
                        wpsr = 0;
                        return v;
                    }, name: "WPSR")
            ;

            Registers.SchmittTrigger.Define(this)
                .WithValueField(0, 32, valueProviderCallback: _ => schmitt, writeCallback: (_, v) => schmitt = (uint)v, name: "SCHMITT");

            Registers.ParallelCaptureMode.Define(this)
                .WithTaggedFlag("PCEN", 0)
                .WithReservedBits(1, 3)
                .WithTag("DSIZE", 4, 2)
                .WithReservedBits(6, 3)
                .WithTaggedFlag("ALWYS", 9)
                .WithTaggedFlag("HALFS", 10)
                .WithTaggedFlag("FRSTS", 11)
                .WithReservedBits(12, 20)
            ;

            Registers.ParallelCaptureInterruptEnable.Define(this)
                .WithTaggedFlag("DRDY", 0)
                .WithTaggedFlag("OVRE", 1)
                .WithTaggedFlag("ENDRX", 2)
                .WithTaggedFlag("RXBUFF", 3)
                .WithReservedBits(4, 28)
            ;

            Registers.ParallelCaptureInterruptDisable.Define(this)
                .WithTaggedFlag("DRDY", 0)
                .WithTaggedFlag("OVRE", 1)
                .WithTaggedFlag("ENDRX", 2)
                .WithTaggedFlag("RXBUFF", 3)
                .WithReservedBits(4, 28)
            ;

            Registers.ParallelCaptureInterruptMask.Define(this)
                .WithTaggedFlag("DRDY", 0)
                .WithTaggedFlag("OVRE", 1)
                .WithTaggedFlag("ENDRX", 2)
                .WithTaggedFlag("RXBUFF", 3)
                .WithReservedBits(4, 28)
            ;

            Registers.ParallelCaptureInterruptStatus.Define(this)
                .WithTaggedFlag("DRDY", 0)
                .WithTaggedFlag("OVRE", 1)
                .WithTaggedFlag("ENDRX", 2)
                .WithTaggedFlag("RXBUFF", 3)
                .WithReservedBits(4, 28)
            ;

            Registers.ParallelCaptureReceptionHolding.Define(this)
                .WithTag("RDATA", 0, 32)
            ;

            RegistersCollection.DefineRegister(0x0118)
                .WithValueField(0, 32, valueProviderCallback: _ => driver, writeCallback: (_, v) => driver = (uint)v, name: "PIO_DRIVER");

            RegistersCollection.DefineRegister(0x01FC)
                .WithValueField(0, 32, FieldMode.Read, valueProviderCallback: _ => 0x00000210u, name: "PIO_VERSION");
        }

        private void UpdateIOLine(int number)
        {
            if((irqManager.PinDirection[number] & GPIOInterruptManager.Direction.Output) != 0 && enabled[number].Value)
            {
                this.Log(LogLevel.Debug, "Setting connection on pin {0} to {1}", number, outputData[number].Value);
                Connections[number].Set(outputData[number].Value);
            }
        }

        private void UpdateInterruptType(int number)
        {
            if(!useAdditionalIrqMode[number].Value)
            {
                irqManager.InterruptType[number] = GPIOInterruptManager.InterruptTrigger.BothEdges;
            }
            else if(selectEdgeLevel[number].Value && selectFallRiseLowHigh[number].Value)
            {
                irqManager.InterruptType[number] = GPIOInterruptManager.InterruptTrigger.ActiveHigh;
            }
            else if(!selectEdgeLevel[number].Value && selectFallRiseLowHigh[number].Value)
            {
                irqManager.InterruptType[number] = GPIOInterruptManager.InterruptTrigger.RisingEdge;
            }
            else if(selectEdgeLevel[number].Value && !selectFallRiseLowHigh[number].Value)
            {
                irqManager.InterruptType[number] = GPIOInterruptManager.InterruptTrigger.ActiveLow;
            }
            else
            {
                irqManager.InterruptType[number] = GPIOInterruptManager.InterruptTrigger.FallingEdge;
            }
            this.Log(LogLevel.Debug, "Setting interrupt trigger type to {0}", irqManager.InterruptType[number]);
        }

        private IFlagRegisterField[] enabled;
        private IFlagRegisterField[] outputData;
        private IFlagRegisterField[] outputDataWriteEnabled;
        private IFlagRegisterField[] useAdditionalIrqMode;
        private IFlagRegisterField[] selectEdgeLevel;
        private IFlagRegisterField[] selectFallRiseLowHigh;
        private readonly GPIOInterruptManager irqManager;
        private readonly object innerLock;
        private uint wpmr;
        private uint wpsr;
        private uint driver;
        private uint ifsr, mdsr, pusr, abcdsr1, abcdsr2, ifscsr, scdr, ppdsr, schmitt;

        private const int NumberOfPins = 32;

        public enum Registers
        {
            PioEnable = 0x0000, // WO
            PioDisable = 0x0004, // WO
            PioStatus = 0x0008, // RO
            // Reserved = 0x000C
            OutputEnable = 0x0010, // WO
            OutputDisable = 0x0014, // WO
            OutputStatus = 0x0018, // RO
            // Reserved = 0x001C
            GlitchInputFilterEnable = 0x0020, // WO
            GlitchInputFilterDisable = 0x0024, // WO
            GlitchInputFilterStatus = 0x0028, // RO
            // Reserved = 0x002C
            SetOutputData = 0x0030, // WO
            ClearOutputData = 0x0034, // WO
            OutputDataStatus = 0x0038, // (RO or RW)
            PinDataStatus = 0x003C, // RO
            InterruptEnable = 0x0040, // WO
            InterruptDisable = 0x0044, // WO
            InterruptMask = 0x0048, // RO
            InterruptStatus = 0x004C, //RO
            MultiDriverEnable = 0x0050, // WO
            MultiDriverDisable = 0x0054, // WO
            MultiDriverStatus = 0x0058, // RO
            // Reserved = 0x005C
            PullUpDisable = 0x0060, // WO
            PullUpEnable = 0x0064, // WO
            PadPullUpStatus = 0x0068, // RO
            // Reserved = 0x006C
            PeripheralSelect1 = 0x0070, // RW
            PeripheralSelect2 = 0x0074, // RW
            // Reserved = 0x0078–0x007C
            InputFilterSlowClockDisable = 0x0080, // WO
            InputFilterSlowClockEnable = 0x0084, // WO
            InputFilterSlowClockStatus = 0x0088, // RO
            SlowClockDividerDebouncing = 0x008C, // RW
            PadPullDownDisable = 0x0090, // WO
            PadPullDownEnable = 0x0094, // WO
            PadPullDownStatus = 0x0098, // RO
            // Reserved = 0x009C
            OutputWriteEnable = 0x00A0, // WO
            OutputWriteDisable = 0x00A4, // WO
            OutputWriteStatus = 0x00A8, // RO
            // Reserved = 0x00AC
            AdditionalInterruptModesEnable = 0x00B0, // WO
            AdditionalInterruptModesDisable = 0x00B4, // WO
            AdditionalInterruptModesMask = 0x00B8, // RO
            // Reserved = 0x00BC
            EdgeSelect = 0x00C0, // WO
            LevelSelect = 0x00C4, // WO
            EdgeLevelStatus = 0x00C8, // RO
            // Reserved = 0x00CC
            FallingEdgeLowLevelSelect = 0x00D0, // WO
            RisingEdgeHighLevelSelect = 0x00D4, // WO
            FallRiseLowHighStatus = 0x00D8, // RO
            // Reserved = 0x00DC
            LockStatus = 0x00E0, // RO
            WriteProtectionMode = 0x00E4, // RW
            WriteProtectionStatus = 0x00E8, // RO
            // Reserved = 0x00EC–0x00FC
            SchmittTrigger = 0x0100, // RW
            // Reserved = 0x0104–0x010C
            // Reserved = 0x0110
            // Reserved = 0x0114–0x011C
            // Reserved = 0x0120–0x014C
            ParallelCaptureMode = 0x0150, // RW
            ParallelCaptureInterruptEnable = 0x0154, // WO
            ParallelCaptureInterruptDisable = 0x0158, // WO
            ParallelCaptureInterruptMask = 0x015C, // RO
            ParallelCaptureInterruptStatus = 0x0160, // RO
            ParallelCaptureReceptionHolding = 0x0164, // RO
        }
    }
}