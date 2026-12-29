using System;
using System.Collections.Generic;
using Antmicro.Migrant;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.UART;

namespace Antmicro.Renode.Peripherals.UART
{
    /// <summary>
    /// Apple II Super Serial Card (MOS 6551 ACIA) mapped at Slot 2 ($C0A8-$C0AB).
    /// Implements Renode IUART for direct connection to the Serial Console UI or TCP sockets.
    /// </summary>
    public class Apple2SuperSerial : IBytePeripheral, IUART, IKnownSize
    {
        public Apple2SuperSerial(IMachine machine)
        {
            rxQueue = new Queue<byte>();
            Reset();
        }

        public long Size => 0x04;
        public uint BaudRate => 9600;
        public Bits StopBits => Bits.One;
        public Parity ParityBit => Parity.None;

        [field: Transient]
        public event Action<byte> CharReceived;

        public void Reset()
        {
            lock(syncLock)
            {
                rxQueue.Clear();
                commandReg = 0x00;
                controlReg = 0x00;
                statusReg = 0x10; // TDRE = 1 (Transmitter Data Register Empty)
            }
        }

        public void WriteChar(byte value)
        {
            lock(syncLock)
            {
                rxQueue.Enqueue(value);
                statusReg |= 0x08; // RDRF = 1
            }
        }

        public byte ReadByte(long offset)
        {
            lock(syncLock)
            {
                switch(offset & 0x03)
                {
                    case 0x00: // Receiver Data
                    {
                        byte val = rxQueue.Count > 0 ? rxQueue.Dequeue() : (byte)0x00;
                        if(rxQueue.Count == 0)
                        {
                            statusReg &= unchecked((byte)~0x08);
                        }
                        return val;
                    }
                    case 0x01: // Status Register (bits 4=TDRE, 3=RDRF)
                        return (byte)(statusReg | 0x10);
                    case 0x02:
                        return commandReg;
                    case 0x03:
                        return controlReg;
                    default:
                        return 0x00;
                }
            }
        }

        public void WriteByte(long offset, byte value)
        {
            bool emit = false;
            lock(syncLock)
            {
                switch(offset & 0x03)
                {
                    case 0x00: // Transmit Data
                        emit = true;
                        break;
                    case 0x01: // Programmed Reset
                        commandReg &= 0xE0;
                        statusReg = 0x10;
                        break;
                    case 0x02:
                        commandReg = value;
                        break;
                    case 0x03:
                        controlReg = value;
                        break;
                }
            }
            if(emit)
            {
                CharReceived?.Invoke(value);
            }
        }

        private readonly Queue<byte> rxQueue;
        private readonly object syncLock = new object();
        private byte commandReg;
        private byte controlReg;
        private byte statusReg;
    }
}
