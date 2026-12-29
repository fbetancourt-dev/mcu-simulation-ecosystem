using System;

namespace Antmicro.Renode.Peripherals.Input
{
    /// <summary>
    /// Super Nintendo (SNES) 12-button Standard Controller + Auto-Joypad Reader ($4016/$4017, $4218-$421F).
    /// Bit order in 16-bit auto-joypad register ($4218-$4219, MSB first):
    ///   15: B, 14: Y, 13: Select, 12: Start, 11: Up, 10: Down, 9: Left, 8: Right,
    ///   7: A, 6: X, 5: L, 4: R, 3..0: 0 (signature)
    /// </summary>
    public class SnesJoypad
    {
        private readonly ushort[] state = new ushort[2];
        private readonly ushort[] shift = new ushort[2];
        private bool strobe;

        public void Reset()
        {
            state[0] = 0;
            state[1] = 0;
            shift[0] = 0;
            shift[1] = 0;
            strobe = false;
        }

        public void SetButtonState(int port, ushort mask)
        {
            if((uint)port < 2)
            {
                // Keep bits 15..4 (B,Y,Sel,Start,U,D,L,R,A,X,L,R)
                state[port] = (ushort)(mask & 0xFFF0);
            }
        }

        public ushort GetAutoRead(int port) => (uint)port < 2 ? state[port] : (ushort)0;

        public void Write4016(byte val)
        {
            bool next = (val & 1) != 0;
            if(strobe && !next)
            {
                shift[0] = state[0];
                shift[1] = state[1];
            }
            strobe = next;
            if(strobe)
            {
                shift[0] = state[0];
                shift[1] = state[1];
            }
        }

        public byte ReadPort(int port)
        {
            if((uint)port >= 2) return 0;
            if(strobe)
            {
                return (byte)((state[port] >> 15) & 1);
            }
            byte bit = (byte)((shift[port] >> 15) & 1);
            shift[port] = (ushort)((shift[port] << 1) | 1);
            return bit;
        }
    }
}
