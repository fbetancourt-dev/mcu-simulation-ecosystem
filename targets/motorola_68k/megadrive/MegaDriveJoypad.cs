using System;

namespace Antmicro.Renode.Peripherals.Input
{
    /// <summary>
    /// Sega Mega Drive / Genesis DE-9 6-Button Control Pad Port ($A10003 / $A10005 / $A10009 / $A1000B).
    /// Implements the authentic 4-cycle TH handshake (exposing X/Y/Z/MODE on cycle 3 TH=1,
    /// signature 0x00 on cycle 2 TH=0, 0x0F on cycle 3 TH=0, and ~1.5 ms timeout reset).
    /// State mask: bit0=UP, bit1=DOWN, bit2=LEFT, bit3=RIGHT, bit4=B, bit5=C, bit6=A, bit7=START,
    ///             bit8=Z, bit9=Y, bit10=X, bit11=MODE.
    /// </summary>
    public class MegaDriveJoypad
    {
        private readonly ushort[] pressed = new ushort[2];
        private readonly byte[] dataReg = { 0x40, 0x40 };
        private readonly byte[] ctrlReg = { 0x00, 0x00 };
        private readonly int[] thCounter = new int[2];
        private readonly int[] thIdleLines = new int[2];

        public void Reset()
        {
            pressed[0] = pressed[1] = 0;
            dataReg[0] = dataReg[1] = 0x40;
            ctrlReg[0] = ctrlReg[1] = 0x00;
            thCounter[0] = thCounter[1] = 0;
            thIdleLines[0] = thIdleLines[1] = 0;
        }

        public void SetButtonState(int port, ushort mask)
        {
            if(port < 0 || port > 1) return;
            pressed[port] = mask;
        }

        public ushort GetButtonState(int port) => (port >= 0 && port <= 1) ? pressed[port] : (ushort)0;

        private bool GetPhysicalTh(int port) =>
            (ctrlReg[port] & 0x40) != 0 ? (dataReg[port] & 0x40) != 0 : true;

        private void UpdateThEdge(int port, bool oldTh)
        {
            bool newTh = GetPhysicalTh(port);
            if(oldTh != newTh)
            {
                thIdleLines[port] = 0;
                if(!oldTh && newTh)
                {
                    thCounter[port] = (thCounter[port] + 1) & 3;
                }
            }
        }

        public void WriteCtrl(int port, byte val)
        {
            if(port < 0 || port > 1) return;
            bool oldTh = GetPhysicalTh(port);
            ctrlReg[port] = val;
            UpdateThEdge(port, oldTh);
        }

        public byte ReadCtrl(int port) => (port >= 0 && port <= 1) ? ctrlReg[port] : (byte)0;

        /// <summary>Advance 6-button timeout (~25 scanlines ≈ 1.6 ms resets TH sequence to cycle 0).</summary>
        public void TickScanline()
        {
            for(int i = 0; i < 2; i++)
            {
                if(thCounter[i] != 0 && ++thIdleLines[i] >= 25)
                {
                    thCounter[i] = 0;
                    thIdleLines[i] = 0;
                }
            }
        }

        public void WriteData(int port, byte val)
        {
            if(port < 0 || port > 1) return;
            bool oldTh = GetPhysicalTh(port);
            dataReg[port] = val;
            UpdateThEdge(port, oldTh);
        }

        public byte ReadData(int port)
        {
            if(port < 0 || port > 1) return 0x7F;
            bool th = GetPhysicalTh(port);
            ushort p = pressed[port];
            int cyc = thCounter[port];
            byte result = th ? (byte)0x40 : (byte)0x00;

            if(th)
            {
                if(cyc == 3)
                {
                    // Cycle 3, TH=1: bit5=C, bit4=B, bit3=MODE, bit2=X, bit1=Y, bit0=Z
                    byte low = 0x3F;
                    if((p & (1 << 8)) != 0) low &= 0xFE;  // Z
                    if((p & (1 << 9)) != 0) low &= 0xFD;  // Y
                    if((p & (1 << 10)) != 0) low &= 0xFB; // X
                    if((p & (1 << 11)) != 0) low &= 0xF7; // MODE
                    if((p & (1 << 4)) != 0) low &= 0xEF;  // B
                    if((p & (1 << 5)) != 0) low &= 0xDF;  // C
                    result |= low;
                }
                else
                {
                    // Standard TH=1: bit5=C, bit4=B, bit3=Right, bit2=Left, bit1=Down, bit0=Up
                    byte low = 0x3F;
                    if((p & (1 << 0)) != 0) low &= 0xFE;
                    if((p & (1 << 1)) != 0) low &= 0xFD;
                    if((p & (1 << 2)) != 0) low &= 0xFB;
                    if((p & (1 << 3)) != 0) low &= 0xF7;
                    if((p & (1 << 4)) != 0) low &= 0xEF;
                    if((p & (1 << 5)) != 0) low &= 0xDF;
                    result |= low;
                }
            }
            else
            {
                byte low = 0x33;
                if((p & (1 << 6)) != 0) low &= 0xEF; // A
                if((p & (1 << 7)) != 0) low &= 0xDF; // START
                if(cyc == 2)
                {
                    // Cycle 2, TH=0: lower 4 bits are 0 (6-button ID signature)
                    low &= 0xF0;
                }
                else if(cyc == 3)
                {
                    // Cycle 3, TH=0: lower 4 bits are 1 (0x0F)
                    low |= 0x0F;
                }
                else
                {
                    if((p & (1 << 0)) != 0) low &= 0xFE; // UP
                    if((p & (1 << 1)) != 0) low &= 0xFD; // DOWN
                }
                result |= low;
            }
            return (byte)(result | (dataReg[port] & ctrlReg[port] & 0x80));
        }
    }
}
