//
// Copyright (c) 2026 Francisco Betancourt
//
// This file is licensed under the MIT License.
//

using System;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.I2C;

namespace Antmicro.Renode.Peripherals.Sensors
{
    public class FXOS8700 : II2CPeripheral
    {
        public FXOS8700()
        {
            Reset();
        }

        public void Reset()
        {
            regAddr = 0;
            ctrlReg1 = 0;
        }

        public void Write(byte[] data)
        {
            if(data == null || data.Length == 0)
            {
                return;
            }
            regAddr = data[0];
            for(int i = 1; i < data.Length; i++)
            {
                byte addr = (byte)(regAddr + i - 1);
                if(addr == 0x2A) // CTRL_REG1
                {
                    ctrlReg1 = data[i];
                }
            }
        }

        public byte[] Read(int count = 1)
        {
            byte[] result = new byte[count];
            for(int i = 0; i < count; i++)
            {
                byte addr = (byte)(regAddr + i);
                switch(addr)
                {
                    case 0x0D: // WHO_AM_I
                        result[i] = 0xC7;
                        break;
                    case 0x2A: // CTRL_REG1
                        result[i] = ctrlReg1;
                        break;
                    default:
                        result[i] = 0x00;
                        break;
                }
            }
            return result;
        }

        public void FinishTransmission()
        {
        }

        private byte regAddr;
        private byte ctrlReg1;
    }
}
