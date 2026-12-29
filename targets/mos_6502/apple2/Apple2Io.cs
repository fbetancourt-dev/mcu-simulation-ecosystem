using System;
using System.Collections.Generic;
using Antmicro.Migrant;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.UART;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    /// <summary>
    /// Apple II Motherboard I/O Soft-Switches ($C000-$C07F):
    /// - $C000: Keyboard data + strobe (bit 7)
    /// - $C010: Clear keyboard strobe
    /// - $C030: 1-bit Speaker toggle
    /// - $C050-$C057: Video mode switches (TEXT, MIXED, PAGE2, HIRES)
    /// - $C060-$C07F: Pushbuttons / Paddles / Analog strobe
    /// </summary>
    public class Apple2Io : IBytePeripheral, IUART, IKnownSize
    {
        public Apple2Io(IMachine machine)
        {
            rxQueue = new Queue<byte>();
            Reset();
        }

        public long Size => 0x80;
        public uint BaudRate => 9600;
        public Bits StopBits => Bits.One;
        public Parity ParityBit => Parity.None;

        [field: Transient]
        public event Action<byte> CharReceived;

        [field: Transient]
        public event Action<bool> SpeakerToggled;

        public bool TextMode { get; private set; }
        public bool MixedMode { get; private set; }
        public bool Page2 { get; private set; }
        public bool HiResMode { get; private set; }
        public bool SpeakerState { get; private set; }
        public ulong SpeakerToggleCount { get; private set; }

        // Game I/O 16-pin DIP: 4 Analog Paddles/Joystick axes (0..255), 3 Pushbuttons, 4 Annunciators
        public byte Paddle0 { get; set; } = 128;
        public byte Paddle1 { get; set; } = 128;
        public byte Paddle2 { get; set; } = 128;
        public byte Paddle3 { get; set; } = 128;
        public bool Button0 { get; set; }
        public bool Button1 { get; set; }
        public bool Button2 { get; set; }
        public bool Annunciator0 { get; private set; }
        public bool Annunciator1 { get; private set; }
        public bool Annunciator2 { get; private set; }
        public bool Annunciator3 { get; private set; }

        public void Reset()
        {
            lock(syncLock)
            {
                rxQueue.Clear();
                lastKey = 0x00;
                keyStrobe = false;
                TextMode = true;
                MixedMode = false;
                Page2 = false;
                HiResMode = false;
                SpeakerState = false;
                SpeakerToggleCount = 0;
                Button0 = false;
                Button1 = false;
                Button2 = false;
                Annunciator0 = false;
                Annunciator1 = false;
                Annunciator2 = false;
                Annunciator3 = false;
                paddleTriggerTime = DateTime.MinValue;
            }
        }

        public void WriteChar(byte value)
        {
            if(value == '\n')
            {
                value = (byte)'\r';
            }
            if(value >= 'a' && value <= 'z')
            {
                value = (byte)(value - 'a' + 'A');
            }
            lock(syncLock)
            {
                rxQueue.Enqueue((byte)(value & 0x7F));
                if(!keyStrobe && rxQueue.Count > 0)
                {
                    lastKey = rxQueue.Dequeue();
                    keyStrobe = true;
                }
            }
        }

        public byte ReadByte(long offset)
        {
            return Access(offset, isWrite: false, value: 0);
        }

        public void WriteByte(long offset, byte value)
        {
            _ = Access(offset, isWrite: true, value: value);
        }

        private byte Access(long offset, bool isWrite, byte value)
        {
            if(offset < 0 || offset >= Size)
            {
                if(isWrite) this.LogUnhandledWrite(offset, value);
                else this.LogUnhandledRead(offset);
                return 0x00;
            }

            bool toggleSpeaker = false;
            byte ret = 0x00;

            lock(syncLock)
            {
                if(offset <= 0x0F && !isWrite)
                {
                    ret = (byte)(lastKey | (keyStrobe ? 0x80 : 0x00));
                }
                else if(offset >= 0x10 && offset <= 0x1F)
                {
                    if(rxQueue.Count > 0)
                    {
                        lastKey = rxQueue.Dequeue();
                        keyStrobe = true;
                    }
                    else
                    {
                        keyStrobe = false;
                    }
                    ret = lastKey;
                }
                else if(offset >= 0x30 && offset <= 0x3F)
                {
                    SpeakerState = !SpeakerState;
                    SpeakerToggleCount++;
                    toggleSpeaker = true;
                }
                else if(offset >= 0x50 && offset <= 0x57)
                {
                    switch(offset)
                    {
                        case 0x50: TextMode = false; break;  // TXTCLR
                        case 0x51: TextMode = true; break;   // TXTSET
                        case 0x52: MixedMode = false; break; // MIXCLR
                        case 0x53: MixedMode = true; break;  // MIXSET
                        case 0x54: Page2 = false; break;     // TXTPAGE1
                        case 0x55: Page2 = true; break;      // TXTPAGE2
                        case 0x56: HiResMode = false; break; // LORES
                        case 0x57: HiResMode = true; break;  // HIRES
                    }
                }
                else if(offset >= 0x58 && offset <= 0x5F)
                {
                    switch(offset)
                    {
                        case 0x58: Annunciator0 = false; break;
                        case 0x59: Annunciator0 = true; break;
                        case 0x5A: Annunciator1 = false; break;
                        case 0x5B: Annunciator1 = true; break;
                        case 0x5C: Annunciator2 = false; break;
                        case 0x5D: Annunciator2 = true; break;
                        case 0x5E: Annunciator3 = false; break;
                        case 0x5F: Annunciator3 = true; break;
                    }
                }
                else if(offset >= 0x60 && offset <= 0x67)
                {
                    double elapsedUs = (DateTime.UtcNow - paddleTriggerTime).TotalMilliseconds * 1000.0;
                    switch(offset)
                    {
                        case 0x61: ret = (byte)(Button0 ? 0x80 : 0x00); break;
                        case 0x62: ret = (byte)(Button1 ? 0x80 : 0x00); break;
                        case 0x63: ret = (byte)(Button2 ? 0x80 : 0x00); break;
                        case 0x64: ret = (byte)(elapsedUs < Paddle0 * 11.0 ? 0x80 : 0x00); break;
                        case 0x65: ret = (byte)(elapsedUs < Paddle1 * 11.0 ? 0x80 : 0x00); break;
                        case 0x66: ret = (byte)(elapsedUs < Paddle2 * 11.0 ? 0x80 : 0x00); break;
                        case 0x67: ret = (byte)(elapsedUs < Paddle3 * 11.0 ? 0x80 : 0x00); break;
                        default: ret = 0x00; break;
                    }
                }
                else if(offset >= 0x70 && offset <= 0x7F)
                {
                    paddleTriggerTime = DateTime.UtcNow;
                    ret = 0xFF; // PTRIG analog timer start
                }
            }

            if(toggleSpeaker)
            {
                SpeakerToggled?.Invoke(SpeakerState);
                CharReceived?.Invoke((byte)0x07);
            }
            return ret;
        }

        private readonly Queue<byte> rxQueue;
        private readonly object syncLock = new object();
        private byte lastKey;
        private bool keyStrobe;
        private DateTime paddleTriggerTime;
    }
}
