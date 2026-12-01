using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals;
using Antmicro.Renode.Peripherals.SPI;
using Antmicro.Renode.Utilities;

namespace Antmicro.Renode.Peripherals.USB
{
    public class MAX3421E_USBHost : ISPIPeripheral, IGPIOReceiver, IPeripheral
    {
        public MAX3421E_USBHost(ReadFilePath imagePath = null)
        {
            IRQ = new GPIO();
            if(imagePath != null)
            {
                LoadImage(imagePath);
            }
            Reset();
        }

        public GPIO IRQ { get; }

        public void LoadImage(ReadFilePath path)
        {
            var resolved = path?.ToString();
            if(!string.IsNullOrEmpty(resolved) && File.Exists(resolved))
            {
                diskImage = File.ReadAllBytes(resolved);
                this.Log(LogLevel.Info, "MAX3421E loaded USB Mass Storage image '{0}' ({1} bytes)", resolved, diskImage.Length);
            }
            else
            {
                diskImage = new byte[16 * 1024 * 1024];
                this.Log(LogLevel.Warning, "MAX3421E image '{0}' not found; using blank 16MB disk", resolved);
            }
            deviceConnected = true;
            hirq |= HIRQ_CONDETIRQ;
            UpdateIrq();
        }

        public byte Transmit(byte data)
        {
            if(awaitingCommand)
            {
                awaitingCommand = false;
                activeReg = (data >> 3) & 0x1F;
                activeWrite = (data & 0x02) != 0;
                return hirq;
            }

            if(activeWrite)
            {
                WriteRegister(activeReg, data);
                return 0x00;
            }

            return ReadRegister(activeReg);
        }

        public void FinishTransmission()
        {
            awaitingCommand = true;
        }

        public void OnGPIO(int number, bool value)
        {
            // Pin 0 = CS# (active LOW). Rising edge ends SPI transaction.
            if(number == 0 && value)
            {
                FinishTransmission();
            }
        }

        public void Reset()
        {
            awaitingCommand = true;
            activeReg = 0;
            activeWrite = false;

            rcvFifo.Clear();
            sndFifo.Clear();
            sudFifo.Clear();
            ctrlInQueue.Clear();
            bulkInQueue.Clear();
            cswPending = false;
            pendingWriteLba = 0;
            pendingWriteRemaining = 0;

            rcvBc = 0;
            sndBc = 0;
            usbIrq = 0x01; // OSCOKIRQ = 1
            usbIen = 0;
            cpuCtl = 0;
            pinCtl = 0;
            hirq = (byte)(HIRQ_SNDBAVIRQ | (deviceConnected ? HIRQ_CONDETIRQ : 0));
            hien = 0;
            mode = 0;
            perAddr = 0;
            hctl = 0;
            hrsl = deviceConnected ? HRSL_JSTATUS : (byte)0;
            UpdateIrq();
        }

        private byte ReadRegister(int reg)
        {
            switch(reg)
            {
                case REG_RCVFIFO:
                    if(rcvFifo.Count > 0)
                    {
                        var b = rcvFifo.Dequeue();
                        if(rcvFifo.Count == 0)
                        {
                            hirq &= unchecked((byte)~HIRQ_RCVDAVIRQ);
                            UpdateIrq();
                        }
                        return b;
                    }
                    return 0x00;
                case REG_RCVBC:
                    return rcvBc;
                case REG_SNDBC:
                    return sndBc;
                case REG_USBIRQ:
                    return usbIrq;
                case REG_USBIEN:
                    return usbIen;
                case REG_CPUCTL:
                    return cpuCtl;
                case REG_PINCTL:
                    return pinCtl;
                case REG_REVISION:
                    return 0x13; // MAX3421E Rev 1.3
                case REG_HIRQ:
                    return hirq;
                case REG_HIEN:
                    return hien;
                case REG_MODE:
                    return mode;
                case REG_PERADDR:
                    return perAddr;
                case REG_HCTL:
                    return hctl;
                case REG_HRSL:
                    return hrsl;
                default:
                    return 0x00;
            }
        }

        private void WriteRegister(int reg, byte val)
        {
            switch(reg)
            {
                case REG_SNDFIFO:
                    sndFifo.Add(val);
                    break;
                case REG_SUDFIFO:
                    if(sudFifo.Count < 8)
                    {
                        sudFifo.Add(val);
                    }
                    break;
                case REG_SNDBC:
                    sndBc = val;
                    break;
                case REG_USBIRQ:
                    usbIrq &= (byte)~val;
                    UpdateIrq();
                    break;
                case REG_USBIEN:
                    usbIen = val;
                    UpdateIrq();
                    break;
                case REG_CPUCTL:
                    cpuCtl = val;
                    UpdateIrq();
                    break;
                case REG_PINCTL:
                    pinCtl = val;
                    break;
                case REG_HIRQ:
                    // Writing 1 clears interrupt bits (except SNDBAVIRQ)
                    hirq &= (byte)~(val & ~HIRQ_SNDBAVIRQ);
                    if((val & HIRQ_RCVDAVIRQ) != 0)
                    {
                        rcvFifo.Clear();
                        rcvBc = 0;
                    }
                    UpdateIrq();
                    break;
                case REG_HIEN:
                    hien = val;
                    UpdateIrq();
                    break;
                case REG_MODE:
                    mode = val;
                    break;
                case REG_PERADDR:
                    perAddr = val;
                    break;
                case REG_HCTL:
                    hctl = val;
                    if((val & 0x01) != 0) // BUSRST
                    {
                        hirq |= HIRQ_BUSEVENTIRQ;
                        hctl &= unchecked((byte)~0x01);
                        hrsl = deviceConnected ? HRSL_JSTATUS : (byte)0;
                        UpdateIrq();
                    }
                    if((val & 0x04) != 0) // SAMPLEBUS
                    {
                        hrsl = deviceConnected ? HRSL_JSTATUS : (byte)0;
                    }
                    break;
                case REG_HXFR:
                    ExecuteHostTransfer(val);
                    break;
            }
        }

        private void ExecuteHostTransfer(byte hxfr)
        {
            if(!deviceConnected || diskImage == null)
            {
                hrsl = (byte)(HRSL_NO_DEV | (deviceConnected ? HRSL_JSTATUS : 0));
                hirq |= HIRQ_HXFRDNIRQ;
                UpdateIrq();
                return;
            }

            var token = hxfr & 0xF0;
            var ep = hxfr & 0x0F;

            if(token == 0x10) // SETUP
            {
                HandleSetupPacket();
                sudFifo.Clear();
                hrsl = HRSL_JSTATUS; // hrSUCCESS (0x00)
                hirq |= HIRQ_HXFRDNIRQ;
            }
            else if(token == 0x00) // IN
            {
                if(ep == 0)
                {
                    LoadRcvFromQueue(ctrlInQueue, 64);
                }
                else
                {
                    if(bulkInQueue.Count == 0 && cswPending)
                    {
                        EnqueueCsw();
                    }
                    LoadRcvFromQueue(bulkInQueue, 64);
                }
                hrsl = HRSL_JSTATUS;
                hirq |= HIRQ_HXFRDNIRQ;
            }
            else if(token == 0x20) // OUT
            {
                if(ep != 0)
                {
                    HandleBulkOut();
                }
                sndFifo.Clear();
                sndBc = 0;
                hrsl = (byte)(HRSL_JSTATUS);
                hirq |= HIRQ_HXFRDNIRQ | HIRQ_SNDBAVIRQ;
            }
            else if(token == 0x80 || token == 0xA0) // HS_IN / HS_OUT
            {
                hrsl = HRSL_JSTATUS;
                hirq |= HIRQ_HXFRDNIRQ;
            }
            else
            {
                hrsl = HRSL_JSTATUS;
                hirq |= HIRQ_HXFRDNIRQ;
            }

            UpdateIrq();
        }

        private void LoadRcvFromQueue(Queue<byte> source, int maxPacket)
        {
            rcvFifo.Clear();
            var count = Math.Min(maxPacket, source.Count);
            for(var i = 0; i < count; i++)
            {
                rcvFifo.Enqueue(source.Dequeue());
            }
            rcvBc = (byte)count;
            if(count > 0)
            {
                hirq |= HIRQ_RCVDAVIRQ;
            }
        }

        private void HandleSetupPacket()
        {
            if(sudFifo.Count < 8)
            {
                return;
            }
            ctrlInQueue.Clear();
            var bmReqType = sudFifo[0];
            var bRequest = sudFifo[1];
            var wValue = (ushort)(sudFifo[2] | (sudFifo[3] << 8));
            var wLength = (ushort)(sudFifo[6] | (sudFifo[7] << 8));

            if(bmReqType == 0x80 && bRequest == 0x06) // GET_DESCRIPTOR
            {
                var descType = (wValue >> 8) & 0xFF;
                var descIdx = wValue & 0xFF;
                byte[] desc = null;
                if(descType == 0x01)
                {
                    desc = DeviceDescriptor;
                }
                else if(descType == 0x02)
                {
                    desc = ConfigDescriptor;
                }
                else if(descType == 0x03)
                {
                    if(descIdx == 0) desc = StringLangId;
                    else if(descIdx == 1) desc = MakeStringDesc("GTD");
                    else desc = MakeStringDesc("Virtual USB Drive");
                }
                if(desc != null)
                {
                    var len = Math.Min((int)wLength, desc.Length);
                    for(var i = 0; i < len; i++)
                    {
                        ctrlInQueue.Enqueue(desc[i]);
                    }
                }
            }
            else if(bmReqType == 0xA1 && bRequest == 0xFE) // GET_MAX_LUN
            {
                ctrlInQueue.Enqueue(0x00);
            }
            else if(bmReqType == 0x21 && bRequest == 0xFF) // BOT_RESET
            {
                bulkInQueue.Clear();
                cswPending = false;
                pendingWriteRemaining = 0;
            }
        }

        private void HandleBulkOut()
        {
            var len = Math.Min((int)sndBc, sndFifo.Count);
            if(len == 0)
            {
                return;
            }

            if(pendingWriteRemaining > 0)
            {
                var toWrite = Math.Min(len, pendingWriteRemaining);
                var offset = (int)(pendingWriteLba * SectorSize) + (int)(pendingWriteTotal - pendingWriteRemaining);
                if(offset >= 0 && offset + toWrite <= diskImage.Length)
                {
                    for(var i = 0; i < toWrite; i++)
                    {
                        diskImage[offset + i] = sndFifo[i];
                    }
                }
                pendingWriteRemaining -= toWrite;
                if(pendingWriteRemaining == 0)
                {
                    cswPending = true;
                }
                return;
            }

            // Check CBW signature "USBC" (0x43425355 LE)
            if(len >= 31 && sndFifo[0] == 0x55 && sndFifo[1] == 0x53 && sndFifo[2] == 0x42 && sndFifo[3] == 0x43)
            {
                activeCbwTag = (uint)(sndFifo[4] | (sndFifo[5] << 8) | (sndFifo[6] << 16) | (sndFifo[7] << 24));
                var dataLen = (uint)(sndFifo[8] | (sndFifo[9] << 8) | (sndFifo[10] << 16) | (sndFifo[11] << 24));
                var opcode = sndFifo[15];
                cswStatus = 0x00;
                cswResidue = 0;
                bulkInQueue.Clear();

                switch(opcode)
                {
                    case 0x00: // TEST UNIT READY
                        cswPending = true;
                        break;

                    case 0x03: // REQUEST SENSE
                        for(var i = 0; i < 18; i++) bulkInQueue.Enqueue(i == 0 ? (byte)0x70 : (byte)0x00);
                        cswPending = true;
                        break;

                    case 0x12: // INQUIRY
                        EnqueueBytes(ScsiInquiryResponse, Math.Min((int)dataLen, ScsiInquiryResponse.Length));
                        cswPending = true;
                        break;

                    case 0x1A: // MODE SENSE(6)
                        EnqueueBytes(new byte[] { 0x03, 0x00, 0x00, 0x00 }, 4);
                        cswPending = true;
                        break;

                    case 0x25: // READ CAPACITY(10)
                    {
                        var totalSectors = (uint)(diskImage.Length / SectorSize);
                        var lastLba = totalSectors > 0 ? totalSectors - 1 : 0;
                        var cap = new byte[]
                        {
                            (byte)((lastLba >> 24) & 0xFF), (byte)((lastLba >> 16) & 0xFF),
                            (byte)((lastLba >> 8) & 0xFF),  (byte)(lastLba & 0xFF),
                            0x00, 0x00, 0x02, 0x00 // 512 bytes/sector
                        };
                        EnqueueBytes(cap, 8);
                        cswPending = true;
                        break;
                    }

                    case 0x28: // READ(10)
                    {
                        var lba = (uint)((sndFifo[17] << 24) | (sndFifo[18] << 16) | (sndFifo[19] << 8) | sndFifo[20]);
                        var blocks = (ushort)((sndFifo[22] << 8) | sndFifo[23]);
                        var byteOffset = (int)(lba * SectorSize);
                        var byteCount = blocks * SectorSize;
                        for(var i = 0; i < byteCount; i++)
                        {
                            var idx = byteOffset + i;
                            bulkInQueue.Enqueue(idx < diskImage.Length ? diskImage[idx] : (byte)0x00);
                        }
                        cswPending = true;
                        break;
                    }

                    case 0x2A: // WRITE(10)
                    {
                        pendingWriteLba = (uint)((sndFifo[17] << 24) | (sndFifo[18] << 16) | (sndFifo[19] << 8) | sndFifo[20]);
                        var blocks = (ushort)((sndFifo[22] << 8) | sndFifo[23]);
                        pendingWriteTotal = blocks * SectorSize;
                        pendingWriteRemaining = pendingWriteTotal;
                        cswPending = pendingWriteRemaining == 0;
                        break;
                    }

                    default:
                        cswStatus = 0x01; // Command Failed
                        cswResidue = dataLen;
                        cswPending = true;
                        break;
                }
            }
        }

        private void EnqueueCsw()
        {
            cswPending = false;
            bulkInQueue.Enqueue(0x55); // 'U'
            bulkInQueue.Enqueue(0x53); // 'S'
            bulkInQueue.Enqueue(0x42); // 'B'
            bulkInQueue.Enqueue(0x53); // 'S'
            bulkInQueue.Enqueue((byte)(activeCbwTag & 0xFF));
            bulkInQueue.Enqueue((byte)((activeCbwTag >> 8) & 0xFF));
            bulkInQueue.Enqueue((byte)((activeCbwTag >> 16) & 0xFF));
            bulkInQueue.Enqueue((byte)((activeCbwTag >> 24) & 0xFF));
            bulkInQueue.Enqueue((byte)(cswResidue & 0xFF));
            bulkInQueue.Enqueue((byte)((cswResidue >> 8) & 0xFF));
            bulkInQueue.Enqueue((byte)((cswResidue >> 16) & 0xFF));
            bulkInQueue.Enqueue((byte)((cswResidue >> 24) & 0xFF));
            bulkInQueue.Enqueue(cswStatus);
        }

        private void EnqueueBytes(byte[] bytes, int count)
        {
            for(var i = 0; i < count; i++)
            {
                bulkInQueue.Enqueue(bytes[i]);
            }
        }

        private static byte[] MakeStringDesc(string text)
        {
            var raw = Encoding.Unicode.GetBytes(text);
            var desc = new byte[2 + raw.Length];
            desc[0] = (byte)desc.Length;
            desc[1] = 0x03;
            Buffer.BlockCopy(raw, 0, desc, 2, raw.Length);
            return desc;
        }

        private void UpdateIrq()
        {
            var hostPending = (hirq & hien) != 0;
            var usbPending = (usbIrq & usbIen) != 0;
            var globalEn = (cpuCtl & 0x01) != 0;
            IRQ.Set(globalEn && (hostPending || usbPending));
        }

        private byte[] diskImage;
        private bool deviceConnected;
        private bool awaitingCommand;
        private int activeReg;
        private bool activeWrite;

        private readonly Queue<byte> rcvFifo = new Queue<byte>();
        private readonly List<byte> sndFifo = new List<byte>();
        private readonly List<byte> sudFifo = new List<byte>();
        private readonly Queue<byte> ctrlInQueue = new Queue<byte>();
        private readonly Queue<byte> bulkInQueue = new Queue<byte>();

        private uint activeCbwTag;
        private uint cswResidue;
        private byte cswStatus;
        private bool cswPending;
        private uint pendingWriteLba;
        private int pendingWriteTotal;
        private int pendingWriteRemaining;

        private byte rcvBc;
        private byte sndBc;
        private byte usbIrq;
        private byte usbIen;
        private byte cpuCtl;
        private byte pinCtl;
        private byte hirq;
        private byte hien;
        private byte mode;
        private byte perAddr;
        private byte hctl;
        private byte hrsl;

        private const int SectorSize = 512;

        private const int REG_RCVFIFO = 1;
        private const int REG_SNDFIFO = 2;
        private const int REG_SUDFIFO = 4;
        private const int REG_RCVBC   = 6;
        private const int REG_SNDBC   = 7;
        private const int REG_USBIRQ  = 13;
        private const int REG_USBIEN  = 14;
        private const int REG_CPUCTL  = 17;
        private const int REG_PINCTL  = 18;
        private const int REG_REVISION = 20;
        private const int REG_HIRQ    = 25;
        private const int REG_HIEN    = 26;
        private const int REG_MODE    = 27;
        private const int REG_PERADDR = 28;
        private const int REG_HCTL    = 29;
        private const int REG_HXFR    = 30;
        private const int REG_HRSL    = 31;

        private const byte HIRQ_BUSEVENTIRQ = 0x01;
        private const byte HIRQ_RCVDAVIRQ   = 0x04;
        private const byte HIRQ_SNDBAVIRQ   = 0x08;
        private const byte HIRQ_CONDETIRQ   = 0x20;
        private const byte HIRQ_HXFRDNIRQ   = 0x80;

        private const byte HRSL_JSTATUS     = 0x80;
        private const byte HRSL_NO_DEV      = 0x06;

        private static readonly byte[] DeviceDescriptor = new byte[]
        {
            18, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 64,
            0x34, 0x12, 0x78, 0x56, 0x00, 0x01, 0x01, 0x02, 0x00, 0x01
        };

        private static readonly byte[] ConfigDescriptor = new byte[]
        {
            // Configuration Descriptor (9)
            9, 0x02, 32, 0x00, 1, 1, 0, 0x80, 50,
            // Interface Descriptor (9): Mass Storage, SCSI, BOT
            9, 0x04, 0, 0, 2, 0x08, 0x06, 0x50, 0,
            // Endpoint 1 IN Bulk (7)
            7, 0x05, 0x81, 0x02, 64, 0x00, 0,
            // Endpoint 2 OUT Bulk (7)
            7, 0x05, 0x02, 0x02, 64, 0x00, 0
        };

        private static readonly byte[] StringLangId = new byte[] { 4, 0x03, 0x09, 0x04 };

        private static readonly byte[] ScsiInquiryResponse = new byte[]
        {
            0x00, 0x80, 0x02, 0x02, 31, 0, 0, 0,
            (byte)'G', (byte)'T', (byte)'D', (byte)' ', (byte)' ', (byte)' ', (byte)' ', (byte)' ',
            (byte)'V', (byte)'i', (byte)'r', (byte)'t', (byte)'u', (byte)'a', (byte)'l', (byte)' ',
            (byte)'U', (byte)'S', (byte)'B', (byte)' ', (byte)'D', (byte)'r', (byte)'i', (byte)'v',
            (byte)'1', (byte)'.', (byte)'0', (byte)' '
        };
    }
}
