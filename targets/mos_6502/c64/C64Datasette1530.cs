using System;
using System.IO;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Storage
{
    /// <summary>
    /// Commodore 1530 C2N Datasette (Cassette Tape Unit).
    /// Connects to MOS 6510 port bits 3..5 (Write, Motor, Sense) and CIA1 FLAG.
    /// </summary>
    public class C64Datasette1530 : IBytePeripheral, IKnownSize
    {
        public C64Datasette1530(IMachine machine)
        {
            Reset();
        }

        public long Size => 0x10;
        public bool TapeInserted => tapData != null && tapData.Length > 0;
        public bool PlayPressed { get; set; }
        public bool MotorOn { get; private set; }
        public uint PositionBytes { get; private set; }
        public bool SenseLow => TapeInserted && PlayPressed;

        public void Reset()
        {
            PlayPressed = false;
            MotorOn = false;
            PositionBytes = 0;
        }

        public void LoadTap(string path)
        {
            tapData = File.ReadAllBytes(path);
            PositionBytes = 0;
            this.Log(LogLevel.Info, "1530 Datasette: Loaded {0} ({1} bytes)", path, tapData.Length);
        }

        public void UpdateFrom6510Port(byte portVal)
        {
            // Bit 5: Cassette motor control (active-low on 6510 hardware)
            MotorOn = (portVal & 0x20) == 0 && PlayPressed && TapeInserted;
            if(MotorOn && PositionBytes < (uint)(tapData?.Length ?? 0))
            {
                PositionBytes++;
            }
        }

        public byte ReadByte(long offset)
        {
            return (byte)((SenseLow ? 0x00 : 0x10) | (MotorOn ? 0x20 : 0x00));
        }

        public void WriteByte(long offset, byte value)
        {
            PlayPressed = (value & 0x01) != 0;
        }

        private byte[] tapData;
    }
}
