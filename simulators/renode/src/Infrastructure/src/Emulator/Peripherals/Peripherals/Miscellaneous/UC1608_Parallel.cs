using System;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Threading;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class UC1608_Parallel : IGPIOReceiver, IPeripheral, IDisposable
    {
        public UC1608_Parallel(GTD_KeypadMatrix keypad = null, int tcpPort = 12390)
        {
            this.keypad = keypad;
            this.tcpPort = tcpPort;
            Reset();
            if(tcpPort > 0)
            {
                StartTcpServer(tcpPort);
            }
        }

        public void OnGPIO(int number, bool value)
        {
            if(number < 0 || number > 12)
            {
                return;
            }

            if(number <= 7)
            {
                if(value)
                {
                    dataBus |= (byte)(1 << number);
                }
                else
                {
                    dataBus &= (byte)~(1 << number);
                }
                return;
            }

            switch(number)
            {
                case PinCS:
                    cs = value;
                    break;
                case PinCD:
                    cd = value;
                    break;
                case PinWR:
                    // 8080 parallel bus: latch data/command on WR rising edge while CS is LOW
                    if(!wr && value && !cs && reset)
                    {
                        HandleWrite(cd, dataBus);
                    }
                    wr = value;
                    break;
                case PinRD:
                    rd = value;
                    break;
                case PinRESET:
                    if(reset && !value)
                    {
                        ResetDisplayState();
                    }
                    reset = value;
                    break;
            }
        }

        public void Reset()
        {
            dataBus = 0;
            cs = true;
            cd = true;
            wr = true;
            rd = true;
            reset = true;
            ResetDisplayState();
        }

        public byte[] GetFramebufferSnapshot()
        {
            var copy = new byte[VramSize];
            lock(vramLock)
            {
                Buffer.BlockCopy(vram, 0, copy, 0, VramSize);
            }
            return copy;
        }

        public void Dispose()
        {
            running = false;
            try
            {
                listener?.Stop();
            }
            catch
            {
                // Ignore shutdown errors
            }
        }

        private void ResetDisplayState()
        {
            lock(vramLock)
            {
                Array.Clear(vram, 0, vram.Length);
                colAddr = 0;
                pageAddr = 0;
                displayOn = false;
                inverseDisplay = false;
                allPixelsOn = false;
                autoWrap = true;
            }
        }

        private void HandleWrite(bool isData, byte val)
        {
            lock(vramLock)
            {
                if(isData)
                {
                    if(pageAddr < Pages && colAddr < Width)
                    {
                        vram[pageAddr * Width + colAddr] = val;
                    }
                    colAddr++;
                    if(colAddr >= Width)
                    {
                        colAddr = 0;
                        if(autoWrap)
                        {
                            pageAddr = (pageAddr + 1) % Pages;
                        }
                    }
                    return;
                }

                // UC1608 command decoding
                if(val <= 0x0F)
                {
                    // Set Column Address LSB
                    colAddr = (colAddr & 0xF0) | (val & 0x0F);
                }
                else if(val >= 0x10 && val <= 0x1F)
                {
                    // Set Column Address MSB
                    colAddr = (colAddr & 0x0F) | ((val & 0x0F) << 4);
                }
                else if(val >= 0xB0 && val <= 0xBF)
                {
                    // Set Page Address (0..15)
                    pageAddr = val & 0x0F;
                }
                else if(val == 0xE2)
                {
                    ResetDisplayState();
                }
                else if(val == 0xAE)
                {
                    displayOn = false;
                }
                else if(val == 0xAF)
                {
                    displayOn = true;
                }
                else if(val == 0xA6)
                {
                    inverseDisplay = false;
                }
                else if(val == 0xA7)
                {
                    inverseDisplay = true;
                }
                else if(val == 0xA4)
                {
                    allPixelsOn = false;
                }
                else if(val == 0xA5)
                {
                    allPixelsOn = true;
                }
                else if((val & 0xF8) == 0x88)
                {
                    autoWrap = (val & 0x01) != 0;
                }
            }
        }

        private void StartTcpServer(int port)
        {
            try
            {
                listener = new TcpListener(IPAddress.Loopback, port);
                listener.Server.SetSocketOption(SocketOptionLevel.Socket, SocketOptionName.ReuseAddress, true);
                listener.Start();
                running = true;

                var thread = new Thread(AcceptLoop)
                {
                    IsBackground = true,
                    Name = "UC1608_TCP_Bridge"
                };
                thread.Start();
                this.Log(LogLevel.Info, "UC1608 GTD TCP bridge listening on 127.0.0.1:{0}", port);
            }
            catch(Exception ex)
            {
                this.Log(LogLevel.Warning, "Failed to start UC1608 TCP bridge on port {0}: {1}", port, ex.Message);
            }
        }

        private void AcceptLoop()
        {
            while(running)
            {
                try
                {
                    var client = listener.AcceptTcpClient();
                    var clientThread = new Thread(() => HandleClient(client))
                    {
                        IsBackground = true,
                        Name = "UC1608_TCP_Client"
                    };
                    clientThread.Start();
                }
                catch
                {
                    if(!running)
                    {
                        break;
                    }
                    Thread.Sleep(50);
                }
            }
        }

        private void HandleClient(TcpClient client)
        {
            using(client)
            using(var stream = client.GetStream())
            using(var reader = new StreamReader(stream, Encoding.ASCII))
            {
                var packet = new byte[4 + VramSize];
                packet[0] = (byte)'F';
                packet[1] = (byte)'R';
                packet[2] = (byte)'M';

                while(running)
                {
                    var line = reader.ReadLine();
                    if(line == null)
                    {
                        break;
                    }

                    line = line.Trim();
                    if(line == "FRAME")
                    {
                        lock(vramLock)
                        {
                            byte flags = 0;
                            if(displayOn) flags |= 0x01;
                            if(inverseDisplay) flags |= 0x02;
                            if(allPixelsOn) flags |= 0x04;
                            packet[3] = flags;
                            Buffer.BlockCopy(vram, 0, packet, 4, VramSize);
                        }
                        stream.Write(packet, 0, packet.Length);
                        stream.Flush();
                    }
                    else if(line.StartsWith("KEY ") && keypad != null)
                    {
                        var parts = line.Split(' ');
                        if(parts.Length == 4 &&
                           int.TryParse(parts[1], out var col) &&
                           int.TryParse(parts[2], out var row) &&
                           int.TryParse(parts[3], out var state))
                        {
                            if(state != 0)
                            {
                                keypad.PressKey(col, row);
                            }
                            else
                            {
                                keypad.ReleaseKey(col, row);
                            }
                        }
                    }
                    else if(line == "RELEASE_ALL" && keypad != null)
                    {
                        keypad.ReleaseAll();
                    }
                }
            }
        }

        private readonly GTD_KeypadMatrix keypad;
        private readonly int tcpPort;
        private readonly object vramLock = new object();
        private readonly byte[] vram = new byte[VramSize];

        private TcpListener listener;
        private volatile bool running;

        private byte dataBus;
        private bool cs;
        private bool cd;
        private bool wr;
        private bool rd;
        private bool reset;

        private int colAddr;
        private int pageAddr;
        private bool displayOn;
        private bool inverseDisplay;
        private bool allPixelsOn;
        private bool autoWrap;

        private const int Width = 240;
        private const int Pages = 16;
        private const int VramSize = Width * Pages;

        private const int PinCS = 8;
        private const int PinCD = 9;
        private const int PinWR = 10;
        private const int PinRD = 11;
        private const int PinRESET = 12;
    }
}
