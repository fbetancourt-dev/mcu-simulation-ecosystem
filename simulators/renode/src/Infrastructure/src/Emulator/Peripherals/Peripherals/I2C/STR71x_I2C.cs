//
// Copyright (c) 2026 Antmicro / MCU Simulation Ecosystem
//
// This file is licensed under the MIT License.
// Full license text is available in 'licenses/MIT.txt'.
//
using System.Collections.Generic;

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Miscellaneous;

namespace Antmicro.Renode.Peripherals.I2C
{
    [AllowedTranslations(AllowedTranslation.ByteToWord)]
    public class STR71x_I2C : SimpleContainer<II2CPeripheral>, IWordPeripheral, IDoubleWordPeripheral, IKnownSize, IProvidesRegisterCollection<DoubleWordRegisterCollection>
    {
        public STR71x_I2C(IMachine machine, ushort defaultDeviceId = 0x00C7, STR71x_APBBridge apb = null, int apbBit = -1) : base(machine)
        {
            this.defaultDeviceId = defaultDeviceId;
            this.apb = apb;
            this.apbBit = apbBit;
            IRQ = new GPIO();
            ErrorIRQ = new GPIO();
            RegistersCollection = new DoubleWordRegisterCollection(this);
            DefineRegisters();
            Reset();
        }

        public ushort ReadWord(long offset)
        {
            return (ushort)RegistersCollection.Read(offset);
        }

        public void WriteWord(long offset, ushort value)
        {
            if(apb != null && apbBit >= 0 && !apb.IsPeripheralClockEnabled(apbBit))
            {
                return;
            }
            RegistersCollection.Write(offset, value);
        }

        public uint ReadDoubleWord(long offset)
        {
            return RegistersCollection.Read(offset);
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if(apb != null && apbBit >= 0 && !apb.IsPeripheralClockEnabled(apbBit))
            {
                return;
            }
            RegistersCollection.Write(offset, value);
        }

        private readonly STR71x_APBBridge apb;
        private readonly int apbBit;

        public override void Reset()
        {
            RegistersCollection.Reset();
            cr = 0;
            sr1 = 0;
            sr2 = 0;
            ccr = 0;
            oar1 = 0;
            oar2 = 0;
            dr = defaultDeviceId;
            eccr = 0;
            sr1Read = false;
            sr2Read = false;
            activeSlave?.FinishTransmission();
            activeSlave = null;
            activeReadMode = false;
            txBuffer.Clear();
            UpdateInterrupts();
        }

        public GPIO IRQ { get; }
        public GPIO ErrorIRQ { get; }

        public DoubleWordRegisterCollection RegistersCollection { get; }

        public long Size => 0x1000;

        private void FlushActiveTransfer(bool finish)
        {
            if(activeSlave == null)
            {
                return;
            }
            if(!activeReadMode && txBuffer.Count > 0)
            {
                activeSlave.Write(txBuffer.ToArray());
                txBuffer.Clear();
            }
            if(finish)
            {
                activeSlave.FinishTransmission();
                activeSlave = null;
            }
        }

        private void UpdateInterrupts()
        {
            var ite = (cr & 0x0001) != 0;
            var eventPending = (sr1 & 0x0080) != 0; // EVF (bit 7)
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
                        cr = (ushort)(val & 0x003F);
                        if(sr2Read)
                        {
                            var hadEndad = (sr2 & 0x0020) != 0;
                            sr2 &= unchecked((ushort)~0x003E); // ENDAD | AF | STOPF | ARLO | BERR cleared after SR1 + SR2 read + CR write
                            sr1 &= unchecked((ushort)~0x0080); // EVF
                            if(hadEndad && activeSlave != null)
                            {
                                sr1 |= 0x0088; // Ready for first byte (EV7/EV8: BTF | EVF)
                            }
                            sr1Read = false;
                            sr2Read = false;
                        }
                        if((cr & 0x0020) == 0) // PE=0
                        {
                            FlushActiveTransfer(true);
                            activeReadMode = false;
                            sr1Read = false;
                            sr2Read = false;
                            cr &= unchecked((ushort)~0x000A);
                            sr1 = 0;
                            sr2 = 0;
                        }
                        else
                        {
                            if((cr & 0x0002) != 0) // STOP (bit 1)
                            {
                                if(activeSlave != null && activeReadMode && (sr1 & 0x0008) != 0)
                                {
                                    var lastBytes = activeSlave.Read(1);
                                    dr = (lastBytes != null && lastBytes.Length > 0) ? lastBytes[0] : (ushort)0xFF;
                                }
                                FlushActiveTransfer(true);
                                activeReadMode = false;
                                cr &= unchecked((ushort)~0x0002);
                                sr1 &= unchecked((ushort)~0x00BB); // Clear EVF, TRA, BUSY, BTF, M/SL, SB
                            }
                            if((cr & 0x0008) != 0) // START (bit 3)
                            {
                                FlushActiveTransfer(false);
                                cr &= unchecked((ushort)~0x0008);
                                sr1 |= 0x0093; // SB | EVF | BUSY | M/SL
                            }
                        }
                        UpdateInterrupts();
                    }, name: "I2C_CR")
                .WithReservedBits(16, 16);

            Registers.SR1.Define(this)
                .WithValueField(0, 16, FieldMode.Read, valueProviderCallback: _ =>
                {
                    sr1Read = true;
                    return sr1;
                }, name: "I2C_SR1")
                .WithReservedBits(16, 16);

            Registers.SR2.Define(this)
                .WithValueField(0, 16, FieldMode.Read, valueProviderCallback: _ =>
                {
                    if(sr1Read)
                    {
                        sr2Read = true;
                    }
                    return sr2;
                }, name: "I2C_SR2")
                .WithReservedBits(16, 16);

            Registers.CCR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => ccr,
                    writeCallback: (_, val) => ccr = (ushort)(val & 0x00FF),
                    name: "I2C_CCR")
                .WithReservedBits(16, 16);

            Registers.OAR1.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => oar1,
                    writeCallback: (_, val) => oar1 = (ushort)(val & 0x00FF),
                    name: "I2C_OAR1")
                .WithReservedBits(16, 16);

            Registers.OAR2.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => oar2,
                    writeCallback: (_, val) => oar2 = (ushort)(val & 0x00E6),
                    name: "I2C_OAR2")
                .WithReservedBits(16, 16);

            Registers.DR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ =>
                    {
                        if(activeSlave != null && activeReadMode)
                        {
                            if(!sr1Read && (sr1 & 0x0008) != 0)
                            {
                                return dr;
                            }
                            sr1Read = false;
                            var bytes = activeSlave.Read(1);
                            dr = (bytes != null && bytes.Length > 0) ? bytes[0] : (ushort)0xFF;
                            if((cr & 0x0004) != 0) // ACK=1 -> next byte ready
                            {
                                sr1 |= 0x0088; // BTF | EVF
                            }
                            else
                            {
                                sr1 &= unchecked((ushort)~0x0088);
                            }
                            UpdateInterrupts();
                        }
                        else if((sr1 & 0x0008) != 0 && sr1Read)
                        {
                            sr1Read = false;
                            sr1 &= unchecked((ushort)~0x0088); // Clear BTF & EVF on SR1 read + DR read
                            UpdateInterrupts();
                        }
                        return dr;
                    },
                    writeCallback: (_, val) =>
                    {
                        var v = (ushort)val;
                        if((cr & 0x0020) == 0)
                        {
                            return;
                        }

                        if((sr1 & 0x0001) != 0) // SB set -> requires SR1 read before DR write
                        {
                            if(!sr1Read)
                            {
                                return;
                            }
                            sr1Read = false;
                            cr &= unchecked((ushort)~0x0008);
                            var addr7 = (v >> 1) & 0x7F;
                            activeReadMode = (v & 0x01) != 0;
                            txBuffer.Clear();

                            if(ChildCollection.Count > 0)
                            {
                                if(TryGetByAddress(addr7, out var slave))
                                {
                                    if(activeSlave != null && activeSlave != slave)
                                    {
                                        FlushActiveTransfer(true);
                                    }
                                    activeSlave = slave;
                                    var traBit = activeReadMode ? (ushort)0x0000 : (ushort)0x0020;
                                    sr1 = (ushort)((sr1 & ~0x0021) | 0x0092 | traBit);
                                    sr2 |= 0x0020; // ENDAD
                                }
                                else
                                {
                                    FlushActiveTransfer(true);
                                    sr1 = (ushort)(sr1 & ~0x0081); // Clear SB and EVF on NACK
                                    sr2 |= 0x0010; // AF (NACK on unaddressed slave)
                                }
                            }
                            else
                            {
                                sr1 = (ushort)((sr1 & ~0x0001) | 0x009A);
                                sr2 |= 0x0020; // ENDAD
                                dr = defaultDeviceId;
                            }
                        }
                        else if(activeSlave != null && !activeReadMode)
                        {
                            if((sr1 & 0x0008) != 0 && !sr1Read)
                            {
                                return;
                            }
                            sr1Read = false;
                            txBuffer.Add((byte)(v & 0xFF));
                            sr1 |= 0x0088; // EVF | BTF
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
                    }, name: "I2C_DR")
                .WithReservedBits(16, 16);

            Registers.ECCR.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => eccr,
                    writeCallback: (_, val) => eccr = (ushort)(val & 0x001F),
                    name: "I2C_ECCR")
                .WithReservedBits(16, 16);
        }

        private readonly ushort defaultDeviceId;
        private readonly List<byte> txBuffer = new List<byte>();
        private II2CPeripheral activeSlave;
        private bool activeReadMode;
        private bool sr1Read;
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
