using System;
using Antmicro.Migrant;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.CPU
{
    /// <summary>
    /// MOS Technology 6510 CPU (Commodore 64).
    /// Inherits all 256 NMOS opcodes and cycle-accurate bus logic from Mos6502,
    /// adding the on-chip 6-bit I/O port at $0000 (DDR) / $0001 (Port Data)
    /// and PLA memory banking (LORAM, HIRAM, CHAREN).
    /// </summary>
    public class Mos6510 : Mos6502
    {
        public Mos6510(IMachine machine, uint id = 0, string cpuType = "mos6510")
            : base(machine, id, cpuType, decimalModeEnabled: true, enableIllegalOpcodes: true)
        {
            portDdr = 0x2F;
            portData = 0x37; // Default: LORAM=1, HIRAM=1, CHAREN=1
        }

        public override string Architecture => "6510";

        public delegate bool KernalTrapDelegate(ushort pc, ref byte a, ref byte x, ref byte y, out bool carry, out int delayCycles);

        public byte PortDdr => portDdr;
        public byte PortData => portData;
        public byte EffectivePort => (byte)((portData & portDdr) | (0x17 & ~portDdr));
        public IBytePeripheral DirectMemory { get; set; }
        public KernalTrapDelegate KernalTrap { get; set; }

        protected override void StepInstruction()
        {
            if(pendingTrapCycles > 0)
            {
                int burn = Math.Min(pendingTrapCycles, 200);
                pendingTrapCycles -= burn;
                for(int i = 0; i < burn; i++) IncrementCycle();
                return;
            }
            if(KernalTrap != null)
            {
                byte a = A, x = X, y = Y;
                if(KernalTrap(pc, ref a, ref x, ref y, out bool carry, out int delayCycles))
                {
                    A = a;
                    X = x;
                    Y = y;
                    SetFlag(FlagC, carry);
                    if(pc == 0xEE13 || pc == 0xF157)
                    {
                        SetFlag(FlagZ, a == 0);
                        SetFlag(FlagN, (a & 0x80) != 0);
                    }
                    pendingTrapCycles = delayCycles;
                    pc = unchecked((ushort)(PopWord() + 1));
                    return;
                }
            }
            base.StepInstruction();
        }

        public override void Reset()
        {
            base.Reset();
            portDdr = 0x00;
            portData = 0x00;
            pendingTrapCycles = 0;
        }

        private int pendingTrapCycles;

        protected override byte ReadByte(ushort address)
        {
            if(DirectMemory != null)
            {
                IncrementCycle();
                return DirectMemory.ReadByte(address);
            }
            return base.ReadByte(address);
        }

        protected override void WriteByte(ushort address, byte value)
        {
            if(DirectMemory != null)
            {
                IncrementCycle();
                DirectMemory.WriteByte(address, value);
                return;
            }
            base.WriteByte(address, value);
        }

        private byte portDdr;
        private byte portData;
    }
}
