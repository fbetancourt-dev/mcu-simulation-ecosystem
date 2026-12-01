using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class GTD_KeypadMatrix : IGPIOReceiver, INumberedGPIOOutput, IPeripheral
    {
        public GTD_KeypadMatrix()
        {
            var connections = new Dictionary<int, IGPIO>();
            for(var i = 0; i < RowCount; i++)
            {
                connections[i] = new GPIO();
            }
            Connections = connections;
            Reset();
        }

        public IReadOnlyDictionary<int, IGPIO> Connections { get; }

        public void OnGPIO(int number, bool value)
        {
            if(number < 0 || number >= ColCount)
            {
                return;
            }

            lock(stateLock)
            {
                // Columns are active LOW (true = HIGH idle, false = LOW scanning)
                var isLow = !value;
                if(colLow[number] != isLow)
                {
                    colLow[number] = isLow;
                    UpdateRowsLocked();
                }
            }
        }

        public void PressKey(int col, int row)
        {
            if(col < 0 || col >= ColCount || row < 0 || row >= RowCount)
            {
                return;
            }
            lock(stateLock)
            {
                if(!pressed[col, row])
                {
                    pressed[col, row] = true;
                    UpdateRowsLocked();
                }
            }
        }

        public void ReleaseKey(int col, int row)
        {
            if(col < 0 || col >= ColCount || row < 0 || row >= RowCount)
            {
                return;
            }
            lock(stateLock)
            {
                if(pressed[col, row])
                {
                    pressed[col, row] = false;
                    UpdateRowsLocked();
                }
            }
        }

        public void ReleaseAll()
        {
            lock(stateLock)
            {
                Array.Clear(pressed, 0, pressed.Length);
                UpdateRowsLocked();
            }
        }

        public void Reset()
        {
            lock(stateLock)
            {
                Array.Clear(colLow, 0, colLow.Length);
                Array.Clear(pressed, 0, pressed.Length);
                for(var r = 0; r < RowCount; r++)
                {
                    // Pull-up idle state = HIGH (true)
                    Connections[r].Set(true);
                }
            }
        }

        private void UpdateRowsLocked()
        {
            for(var r = 0; r < RowCount; r++)
            {
                var rowPulledLow = false;
                for(var c = 0; c < ColCount; c++)
                {
                    if(colLow[c] && pressed[c, r])
                    {
                        rowPulledLow = true;
                        break;
                    }
                }
                Connections[r].Set(!rowPulledLow);
            }
        }

        private readonly object stateLock = new object();
        private readonly bool[] colLow = new bool[ColCount];
        private readonly bool[,] pressed = new bool[ColCount, RowCount];

        private const int ColCount = 3;
        private const int RowCount = 4;
    }
}
