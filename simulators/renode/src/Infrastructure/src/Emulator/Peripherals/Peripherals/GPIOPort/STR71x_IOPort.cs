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
using Antmicro.Renode.Peripherals.Miscellaneous;

namespace Antmicro.Renode.Peripherals.GPIOPort
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class STR71x_IOPort : BaseGPIOPort, IDoubleWordPeripheral, IKnownSize, IProvidesRegisterCollection<DoubleWordRegisterCollection>
    {
        public STR71x_IOPort(IMachine machine, ushort defaultPd = 0x3000, STR71x_APBBridge apb = null, int apbBit = -1, ushort forcedOutputMask = 0x0000, ushort resetOutputMask = 0x0000) : base(machine, NumberOfPins)
        {
            this.defaultPd = defaultPd;
            this.apb = apb;
            this.apbBit = apbBit;
            this.forcedOutputMask = forcedOutputMask;
            this.resetOutputMask = resetOutputMask;
            RegistersCollection = new DoubleWordRegisterCollection(this);
            DefineRegisters();
            Reset();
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

        public override void OnGPIO(int number, bool value)
        {
            base.OnGPIO(number, value);
            if(number >= 0 && number < NumberOfPins)
            {
                externalDriven[number] = true;
            }
        }

        public override void Reset()
        {
            base.Reset();
            RegistersCollection.Reset();
            Array.Clear(externalDriven, 0, externalDriven.Length);
            pc0 = 0xFFFF;
            pc1 = (ushort)(0xFFFF & ~resetOutputMask);
            pc2 = resetOutputMask;
            pd = defaultPd;
            var outputMask = GetOutputMask();
            for(var i = 0; i < NumberOfPins; i++)
            {
                if((outputMask & (1 << i)) != 0)
                {
                    Connections[i].Set((pd & (1 << i)) != 0);
                }
            }
        }

        public DoubleWordRegisterCollection RegistersCollection { get; }

        public long Size => 0x1000;

        private ushort GetOutputMask()
        {
            return (ushort)((pc2 & ~pc1) | forcedOutputMask);
        }

        private void UpdateConnections(ushort oldMask, ushort oldPd)
        {
            var outputMask = GetOutputMask();
            for(var i = 0; i < NumberOfPins; i++)
            {
                var bit = (ushort)(1 << i);
                if((outputMask & bit) != 0 && (((oldMask ^ outputMask) & bit) != 0 || ((oldPd ^ pd) & bit) != 0))
                {
                    Connections[i].Set((pd & bit) != 0);
                }
                else if((oldMask & ~outputMask & bit) != 0)
                {
                    Connections[i].Unset();
                }
            }
        }

        private void DefineRegisters()
        {
            Registers.PC0.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => pc0,
                    writeCallback: (_, val) =>
                    {
                        var oldMask = GetOutputMask();
                        pc0 = (ushort)val;
                        UpdateConnections(oldMask, pd);
                    },
                    name: "IOPORT_PC0")
                .WithReservedBits(16, 16);

            Registers.PC1.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => pc1,
                    writeCallback: (_, val) =>
                    {
                        var oldMask = GetOutputMask();
                        pc1 = (ushort)val;
                        UpdateConnections(oldMask, pd);
                    },
                    name: "IOPORT_PC1")
                .WithReservedBits(16, 16);

            Registers.PC2.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ => pc2,
                    writeCallback: (_, val) =>
                    {
                        var oldMask = GetOutputMask();
                        pc2 = (ushort)val;
                        UpdateConnections(oldMask, pd);
                    },
                    name: "IOPORT_PC2")
                .WithReservedBits(16, 16);

            Registers.PD.Define(this)
                .WithValueField(0, 16,
                    valueProviderCallback: _ =>
                    {
                        var outputMask = GetOutputMask();
                        var hizAinMask = (ushort)(~pc2 & ~pc1 & ~pc0);
                        var latchReadMask = (ushort)(outputMask | hizAinMask);
                        var result = (ushort)(pd & latchReadMask);
                        for(var i = 0; i < NumberOfPins; i++)
                        {
                            if((latchReadMask & (1 << i)) == 0)
                            {
                                var pinHigh = externalDriven[i] ? State[i] : (((pd | defaultPd) & (1 << i)) != 0);
                                if(pinHigh)
                                {
                                    result |= (ushort)(1 << i);
                                }
                            }
                        }
                        return result;
                    },
                    writeCallback: (_, val) =>
                    {
                        var oldPd = pd;
                        var outputMask = GetOutputMask();
                        pd = (ushort)val;
                        UpdateConnections(outputMask, oldPd);
                        if(defaultPd != 0 && defaultPd != 0x0001)
                        {
                            if(((oldPd ^ pd) & (1 << 8)) != 0)
                            {
                                this.Log(LogLevel.Info, "P0.8 LED: {0}", (pd & (1 << 8)) != 0 ? "ON" : "OFF");
                            }
                            if(((oldPd ^ pd) & (1 << 9)) != 0)
                            {
                                this.Log(LogLevel.Info, "P0.9 LED: {0}", (pd & (1 << 9)) != 0 ? "ON" : "OFF");
                            }
                            if(((oldPd ^ pd) & (1 << 10)) != 0)
                            {
                                this.Log(LogLevel.Info, "P0.10 LED: {0}", (pd & (1 << 10)) != 0 ? "ON" : "OFF");
                            }
                        }
                    }, name: "IOPORT_PD")
                .WithReservedBits(16, 16);
        }

        private readonly bool[] externalDriven = new bool[NumberOfPins];
        private readonly ushort defaultPd;
        private readonly ushort forcedOutputMask;
        private readonly ushort resetOutputMask;
        private readonly STR71x_APBBridge apb;
        private readonly int apbBit;
        private ushort pc0;
        private ushort pc1;
        private ushort pc2;
        private ushort pd;

        private const int NumberOfPins = 16;

        private enum Registers : long
        {
            PC0 = 0x00,
            PC1 = 0x04,
            PC2 = 0x08,
            PD  = 0x0C,
        }
    }
}
