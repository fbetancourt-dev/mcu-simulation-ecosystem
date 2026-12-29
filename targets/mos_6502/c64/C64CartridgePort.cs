using System;
using System.IO;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Memory
{
    /// <summary>
    /// Commodore 64 Expansion Cartridge Port (44-pin: ROML $8000-$9FFF, ROMH $A000-$BFFF / $E000-$FFFF).
    /// Controlled by EXROM and GAME active-low lines.
    /// </summary>
    public class C64CartridgePort : IBytePeripheral, IKnownSize
    {
        public C64CartridgePort(IMachine machine)
        {
            romL = new byte[0x2000];
            romH = new byte[0x2000];
            Reset();
        }

        public long Size => 0x4000;
        public bool ExromLow { get; set; }
        public bool GameLow { get; set; }
        public bool CartridgeInserted => ExromLow || GameLow;

        public void Reset()
        {
            ExromLow = false;
            GameLow = false;
        }

        public void LoadRomL(string path)
        {
            byte[] data = File.ReadAllBytes(path);
            Array.Copy(data, 0, romL, 0, Math.Min(data.Length, romL.Length));
            ExromLow = true;
            this.Log(LogLevel.Info, "Cartridge ROML loaded: {0}", path);
        }

        public byte ReadByte(long offset)
        {
            int addr = (int)(offset & 0x3FFF);
            return addr < 0x2000 ? romL[addr] : romH[addr - 0x2000];
        }

        public void WriteByte(long offset, byte value)
        {
            // ROM cartridge ignores writes
        }

        private readonly byte[] romL;
        private readonly byte[] romH;
    }
}
