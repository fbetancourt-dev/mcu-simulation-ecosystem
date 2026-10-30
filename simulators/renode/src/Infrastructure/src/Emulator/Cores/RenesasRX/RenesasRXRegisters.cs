using System;
using System.Collections.Generic;
using System.Linq;

using Antmicro.Renode.Exceptions;
using Antmicro.Renode.Peripherals.CPU.Registers;
using Antmicro.Renode.Utilities.Binding;

namespace Antmicro.Renode.Peripherals.CPU
{
    public partial class RenesasRX
    {
        public override void SetRegister(int register, RegisterValue value)
        {
            if(!mapping.TryGetValue((RenesasRXRegisters)register, out var r))
            {
                throw new RecoverableException($"Wrong register index: {register}");
            }

            SetRegisterValue32(r.Index, checked((uint)value));
        }

        public override RegisterValue GetRegister(int register)
        {
            if(!mapping.TryGetValue((RenesasRXRegisters)register, out var r))
            {
                throw new RecoverableException($"Wrong register index: {register}");
            }
            return GetRegisterValue32(r.Index);
        }

        public override IEnumerable<CPURegister> GetRegisters()
        {
            return mapping.Values.OrderBy(x => x.Index);
        }

        [Register]
        public override RegisterValue PC
        {
            get => GetRegisterValue32((int)RenesasRXRegisters.PC);
            set => SetRegisterValue32((int)RenesasRXRegisters.PC, value);
        }

        [Register]
        public RegisterValue PSW
        {
            get => GetRegisterValue32((int)RenesasRXRegisters.PSW);
            set => SetRegisterValue32((int)RenesasRXRegisters.PSW, value);
        }

        [Register]
        public RegisterValue USP
        {
            get => GetRegisterValue32((int)RenesasRXRegisters.USP);
            set => SetRegisterValue32((int)RenesasRXRegisters.USP, value);
        }

        [Register]
        public RegisterValue ISP
        {
            get => GetRegisterValue32((int)RenesasRXRegisters.ISP);
            set => SetRegisterValue32((int)RenesasRXRegisters.ISP, value);
        }

        [Register]
        public RegisterValue INTB
        {
            get => GetRegisterValue32((int)RenesasRXRegisters.INTB);
            set => SetRegisterValue32((int)RenesasRXRegisters.INTB, value);
        }

        protected override void InitializeRegisters()
        {
            mapping = new Dictionary<RenesasRXRegisters, CPURegister>
            {
                { RenesasRXRegisters.R0, new CPURegister(0, 32, isGeneral: true, isReadonly: false) },
                { RenesasRXRegisters.R1, new CPURegister(1, 32, isGeneral: true, isReadonly: false) },
                { RenesasRXRegisters.R2, new CPURegister(2, 32, isGeneral: true, isReadonly: false) },
                { RenesasRXRegisters.R3, new CPURegister(3, 32, isGeneral: true, isReadonly: false) },
                { RenesasRXRegisters.R4, new CPURegister(4, 32, isGeneral: true, isReadonly: false) },
                { RenesasRXRegisters.R5, new CPURegister(5, 32, isGeneral: true, isReadonly: false) },
                { RenesasRXRegisters.R6, new CPURegister(6, 32, isGeneral: true, isReadonly: false) },
                { RenesasRXRegisters.R7, new CPURegister(7, 32, isGeneral: true, isReadonly: false) },
                { RenesasRXRegisters.R8, new CPURegister(8, 32, isGeneral: true, isReadonly: false) },
                { RenesasRXRegisters.R9, new CPURegister(9, 32, isGeneral: true, isReadonly: false) },
                { RenesasRXRegisters.R10, new CPURegister(10, 32, isGeneral: true, isReadonly: false) },
                { RenesasRXRegisters.R11, new CPURegister(11, 32, isGeneral: true, isReadonly: false) },
                { RenesasRXRegisters.R12, new CPURegister(12, 32, isGeneral: true, isReadonly: false) },
                { RenesasRXRegisters.R13, new CPURegister(13, 32, isGeneral: true, isReadonly: false) },
                { RenesasRXRegisters.R14, new CPURegister(14, 32, isGeneral: true, isReadonly: false) },
                { RenesasRXRegisters.R15, new CPURegister(15, 32, isGeneral: true, isReadonly: false) },
                { RenesasRXRegisters.PSW, new CPURegister(16, 32, isGeneral: false, isReadonly: false) },
                { RenesasRXRegisters.PC, new CPURegister(17, 32, isGeneral: false, isReadonly: false) },
                { RenesasRXRegisters.USP, new CPURegister(18, 32, isGeneral: false, isReadonly: false) },
                { RenesasRXRegisters.ISP, new CPURegister(19, 32, isGeneral: false, isReadonly: false) },
                { RenesasRXRegisters.INTB, new CPURegister(20, 32, isGeneral: false, isReadonly: false) },
                { RenesasRXRegisters.BPC, new CPURegister(21, 32, isGeneral: false, isReadonly: false) },
                { RenesasRXRegisters.BPSW, new CPURegister(22, 32, isGeneral: false, isReadonly: false) },
                { RenesasRXRegisters.FINTV, new CPURegister(23, 32, isGeneral: false, isReadonly: false) },
                { RenesasRXRegisters.FPSW, new CPURegister(24, 32, isGeneral: false, isReadonly: false) },
                { RenesasRXRegisters.ACC0_LO, new CPURegister(25, 32, isGeneral: false, isReadonly: false) },
                { RenesasRXRegisters.ACC0_HI, new CPURegister(26, 32, isGeneral: false, isReadonly: false) },
            };
        }

        private Dictionary<RenesasRXRegisters, CPURegister> mapping;

#pragma warning disable 649
        [Import(Name = "tlib_set_register_value_32")]
        protected Action<int, uint> SetRegisterValue32;

        [Import(Name = "tlib_get_register_value_32")]
        protected Func<int, uint> GetRegisterValue32;
#pragma warning restore 649
    }

    public enum RenesasRXRegisters
    {
        R0 = 0,
        R1 = 1,
        R2 = 2,
        R3 = 3,
        R4 = 4,
        R5 = 5,
        R6 = 6,
        R7 = 7,
        R8 = 8,
        R9 = 9,
        R10 = 10,
        R11 = 11,
        R12 = 12,
        R13 = 13,
        R14 = 14,
        R15 = 15,
        PSW = 16,
        PC = 17,
        USP = 18,
        ISP = 19,
        INTB = 20,
        BPC = 21,
        BPSW = 22,
        FINTV = 23,
        FPSW = 24,
        ACC0_LO = 25,
        ACC0_HI = 26
    }
}
