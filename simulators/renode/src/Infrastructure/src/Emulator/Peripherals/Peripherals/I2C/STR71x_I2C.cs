//
// Copyright (c) 2026 Antmicro / MCU Simulation Ecosystem
//
// This file is licensed under the MIT License.
// Full license text is available in 'licenses/MIT.txt'.
//
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.I2C
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_I2C : BasicDoubleWordPeripheral, IKnownSize
    {
        public STR71x_I2C(IMachine machine, ushort defaultDeviceId = 0x00C7) : base(machine)
        {
            this.defaultDeviceId = defaultDeviceId;
            IRQ = new GPIO();
            ErrorIRQ = new GPIO();
            DefineRegisters();
            Reset();
        }

        public override void Reset()
        {
            base.Reset();
            cr = 0;
            sr1 = 0;
            sr2 = 0;
            ccr = 0;
            oar1 = 0;
            oar2 = 0;
            dr = defaultDeviceId;
            eccr = 0;
            sr2Read = false;
            UpdateInterrupts();
        }

        public GPIO IRQ { get; }
        public GPIO ErrorIRQ { get; }

        public long Size => 0x1000;

        private void UpdateInterrupts()
        {
            var ite = (cr & 0x0001) != 0;
            var eventPending = (sr1 & 0x009B) != 0;
            var errorPending = (sr2 & 0x0016) != 0; // BERR (0x02) | ARLO (0x04) | AF (0x10)
            IRQ.Set(ite && eventPending);
            ErrorIRQ.Set(ite && errorPending);
        }

        private void DefineRegisters()
        {
            Registers.CR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => cr,
                    writeCallback: (_, val) =>
                    {
                        cr = (ushort)val;
                        if(sr2Read)
                        {
                            sr2 &= unchecked((ushort)~0x0020); // ENDAD cleared after SR2 read + CR write
                            sr2Read = false;
                        }
                        if((cr & 0x0020) == 0)
                        {
                            sr1 = 0;
                            sr2 = 0;
                        }
                        else if((cr & 0x0002) != 0)
                        {
                            cr &= unchecked((ushort)~0x0002);
                            sr1 = 0;
                            sr2 = 0;
                        }
                        else if((cr & 0x0008) != 0)
                        {
                            sr1 |= 0x0093; // SB | EVF | BTF | M/SL
                        }
                        UpdateInterrupts();
                    }, name: "I2C_CR")
                .WithReservedBits(16, 16);

            Registers.SR1.Define(this)
                .WithValueField(0, 16, FieldMode.Read, valueProviderCallback: _ => sr1, name: "I2C_SR1")
                .WithReservedBits(16, 16);

            Registers.SR2.Define(this)
                .WithValueField(0, 16, FieldMode.Read, valueProviderCallback: _ =>
                {
                    sr2Read = true;
                    return sr2;
                }, name: "I2C_SR2")
                .WithReservedBits(16, 16);

            Registers.CCR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => ccr,
                    writeCallback: (_, val) => ccr = (ushort)val,
                    name: "I2C_CCR")
                .WithReservedBits(16, 16);

            Registers.OAR1.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => oar1,
                    writeCallback: (_, val) => oar1 = (ushort)val,
                    name: "I2C_OAR1")
                .WithReservedBits(16, 16);

            Registers.OAR2.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => oar2,
                    writeCallback: (_, val) => oar2 = (ushort)val,
                    name: "I2C_OAR2")
                .WithReservedBits(16, 16);

            Registers.DR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => dr,
                    writeCallback: (_, val) =>
                    {
                        var v = (ushort)val;
                        if((cr & 0x0020) != 0)
                        {
                            if((sr1 & 0x0001) != 0)
                            {
                                cr &= unchecked((ushort)~0x0008);
                                sr1 = (ushort)((sr1 & ~0x0001) | 0x009A);
                                sr2 |= 0x0020; // ENDAD
                                dr = defaultDeviceId;
                            }
                            else if((v & 0xFF) == 0x0D)
                            {
                                dr = defaultDeviceId;
                            }
                            else if((v & 0x01) == 0)
                            {
                                dr = v;
                            }
                            UpdateInterrupts();
                        }
                    }, name: "I2C_DR")
                .WithReservedBits(16, 16);

            Registers.ECCR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => eccr,
                    writeCallback: (_, val) => eccr = (ushort)val,
                    name: "I2C_ECCR")
                .WithReservedBits(16, 16);
        }

        private readonly ushort defaultDeviceId;
        private bool sr2Read;
        private ushort cr;
        private ushort sr1;
        private ushort sr2;
        private ushort ccr;
        private ushort oar1;
        private ushort oar2;
        private ushort dr;
        private ushort eccr;

        private enum Registers : long
        {
            CR   = 0x00,
            SR1  = 0x04,
            SR2  = 0x08,
            CCR  = 0x0C,
            OAR1 = 0x10,
            OAR2 = 0x14,
            DR   = 0x18,
            ECCR = 0x1C,
        }
    }
}
