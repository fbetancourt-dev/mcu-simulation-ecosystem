//
// Copyright (c) Antmicro / Renesas RX Ecosystem
//
// This file is licensed under the MIT License.
//
using System;
using System.Collections.Generic;

using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Utilities.Binding;

using Endianess = ELFSharp.ELF.Endianess;
using ELFSharp.ELF;

namespace Antmicro.Renode.Peripherals.CPU
{
    [GPIO(NumberOfInputs = 1)]
    public partial class RenesasRX : TranslationCPU
    {
        public RenesasRX(IMachine machine, string cpuType = "rx600", Endianess endianness = Endianess.LittleEndian) 
            : base(cpuType, machine, endianness)
        {
        }

        public RenesasRX(string cpuType, IMachine machine, Endianess endianness = Endianess.LittleEndian) 
            : base(cpuType, machine, endianness)
        {
        }

        public override void OnGPIO(int number, bool value)
        {
            switch(number)
            {
            case 0:
                base.OnGPIO(number, value);
                break;
            default:
                this.Log(LogLevel.Warning, "GPIO index out of range: {0}", number);
                break;
            }
        }

        public override string Architecture => "rx";

        public override string GDBArchitecture => Architecture;

        public override List<GDBFeatureDescriptor> GDBFeatures => new List<GDBFeatureDescriptor>();

        public override Endianess DisassemblyHexFormatting => Endianess.LittleEndian;

        public override string[] AllLLVMTriples => new[] { "rx" };

        public override string GetLLVMTriple(uint flags) => AllLLVMTriples[0];

        public override string LLVMModel => Model ?? "rx600";

        protected override Interrupt DecodeInterrupt(int number)
        {
            return Interrupt.Hard;
        }

        public override void InitFromElf(IELF elf)
        {
            base.InitFromElf(elf);
            this.Log(LogLevel.Info, "Setting Entry Point from ELF to 0x{0:X}", elf.GetEntryPoint());
            PC = elf.GetEntryPoint();
            TlibSetEntryPoint((uint)elf.GetEntryPoint());
        }

        [Export]
        private int FindBestInterrupt()
        {
            return 0;
        }

        [Export]
        private void AcknowledgeInterrupt(int interruptNumber)
        {
        }

        [Export]
        private void OnCpuHalted()
        {
            IsHalted = true;
        }

        [Export]
        private void OnCpuPowerDown()
        {
            IsHalted = true;
        }

#pragma warning disable 649
        [Import(Name = "tlib_set_entry_point")]
        private readonly Action<uint> TlibSetEntryPoint;
#pragma warning restore 649
    }
}
