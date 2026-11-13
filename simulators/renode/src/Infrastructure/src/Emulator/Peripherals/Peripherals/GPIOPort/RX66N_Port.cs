//
// Copyright (c) 2026 Francisco Betancourt & Sam
//
// Renesas RX Family I/O Port Peripheral Model for Renode
//
// Registers:
//   0x00 - 0x1F: PDR  (Port Direction Register)
//   0x20 - 0x3F: PODR (Port Output Data Register)
//   0x40 - 0x5F: PIDR (Port Input Data Register)
//   0x60 - 0x7F: PMR  (Port Mode Register)
//

using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Logging;

namespace Antmicro.Renode.Peripherals.GPIOPort
{
    [AllowedTranslations(AllowedTranslation.DoubleWordToByte | AllowedTranslation.WordToByte)]
    public class RX66N_Port : IBytePeripheral, IGPIOReceiver, IKnownSize
    {
        private const int NumPorts = 32;
        private readonly byte[] pdr = new byte[NumPorts];
        private readonly byte[] podr = new byte[NumPorts];
        private readonly byte[] pidr = new byte[NumPorts];
        private readonly byte[] pmr = new byte[NumPorts];

        public readonly GPIO[] Connections;

        public long Size => 0x1000;

        public RX66N_Port()
        {
            Connections = new GPIO[8];
            for (int i = 0; i < Connections.Length; i++)
            {
                Connections[i] = new GPIO();
            }
        }

        public byte ReadByte(long offset)
        {
            if (offset < 0x20)
                return pdr[offset];
            if (offset >= 0x20 && offset < 0x40)
                return podr[offset - 0x20];
            if (offset >= 0x40 && offset < 0x60)
                return pidr[offset - 0x40];
            if (offset >= 0x60 && offset < 0x80)
                return pmr[offset - 0x60];

            return 0;
        }

        public void WriteByte(long offset, byte value)
        {
            if (offset < 0x20)
            {
                pdr[offset] = value;
            }
            else if (offset >= 0x20 && offset < 0x40)
            {
                int port = (int)(offset - 0x20);
                byte oldVal = podr[port];
                podr[port] = value;

                // Port 3 connections (P32 = LED0, P33 = LED1)
                if (port == 3)
                {
                    for (int bit = 0; bit < 8; bit++)
                    {
                        bool oldState = (oldVal & (1 << bit)) != 0;
                        bool newState = (value & (1 << bit)) != 0;
                        if (oldState != newState && bit < Connections.Length)
                        {
                            Connections[bit].Set(newState);
                            this.Log(LogLevel.Info, "Port3 Pin P3{0} changed to: {1}", bit, newState ? "HIGH" : "LOW");
                        }
                    }
                }
            }
            else if (offset >= 0x40 && offset < 0x60)
            {
                pidr[offset - 0x40] = value;
            }
            else if (offset >= 0x60 && offset < 0x80)
            {
                pmr[offset - 0x60] = value;
            }
        }

        public void OnGPIO(int number, bool value)
        {
            if (number >= 0 && number < 8)
            {
                if (value)
                    pidr[3] |= (byte)(1 << number);
                else
                    pidr[3] &= (byte)~(1 << number);
            }
        }

        public void Reset()
        {
            Array.Clear(pdr, 0, pdr.Length);
            Array.Clear(podr, 0, podr.Length);
            Array.Clear(pidr, 0, pidr.Length);
            Array.Clear(pmr, 0, pmr.Length);
            for (int i = 0; i < Connections.Length; i++)
            {
                Connections[i].Set(false);
            }
        }
    }
}
