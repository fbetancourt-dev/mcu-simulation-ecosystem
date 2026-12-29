using System;
using System.IO;
using Antmicro.Migrant;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Storage
{
    /// <summary>
    /// Apple II Disk II Controller (Slot 6, $C0E0-$C0EF).
    /// Implements stepper phases (0-3), motor on/off, drive 1/2 select, Q6/Q7 latch modes,
    /// and 35-track / 16-sector (.dsk 143,360-byte) image loading.
    /// </summary>
    public class Apple2DiskII : IBytePeripheral, IKnownSize
    {
        public Apple2DiskII(IMachine machine)
        {
            diskImages = new byte[2][];
            Reset();
        }

        public long Size => 0x10;

        public bool MotorOn { get; private set; }
        public int ActiveDrive { get; private set; }
        public int CurrentHalfTrack { get; private set; }
        public int CurrentTrack => CurrentHalfTrack / 2;
        public bool WriteMode { get; private set; }
        public bool LoadLatch { get; private set; }

        public void Reset()
        {
            lock(syncLock)
            {
                MotorOn = false;
                ActiveDrive = 0;
                CurrentHalfTrack = 0;
                WriteMode = false;
                LoadLatch = false;
                phaseStates = 0;
                dataLatch = 0x00;
                byteCursor = 0;
            }
        }

        public void LoadDiskImage(int driveIndex, string path)
        {
            if(driveIndex < 0 || driveIndex > 1)
            {
                throw new ArgumentOutOfRangeException(nameof(driveIndex));
            }
            lock(syncLock)
            {
                diskImages[driveIndex] = File.ReadAllBytes(path);
                byteCursor = 0;
            }
            this.Log(LogLevel.Info, "Disk II Drive {0}: Loaded {1} ({2} bytes)", driveIndex + 1, path, diskImages[driveIndex].Length);
        }

        public byte ReadByte(long offset)
        {
            return Access(offset & 0x0F, isWrite: false, value: 0);
        }

        public void WriteByte(long offset, byte value)
        {
            _ = Access(offset & 0x0F, isWrite: true, value: value);
        }

        private byte Access(long sw, bool isWrite, byte value)
        {
            lock(syncLock)
            {
                switch(sw)
                {
                    case 0x0: case 0x1: case 0x2: case 0x3:
                    case 0x4: case 0x5: case 0x6: case 0x7:
                    {
                        int phase = (int)(sw >> 1);
                        bool on = (sw & 0x01) != 0;
                        if(on)
                        {
                            phaseStates |= (1 << phase);
                            int curPhase = CurrentHalfTrack & 0x03;
                            int diff = (phase - curPhase) & 0x03;
                            if(diff == 1 && CurrentHalfTrack < 69) CurrentHalfTrack++;
                            else if(diff == 3 && CurrentHalfTrack > 0) CurrentHalfTrack--;
                        }
                        else
                        {
                            phaseStates &= ~(1 << phase);
                        }
                        break;
                    }
                    case 0x8: MotorOn = false; break;
                    case 0x9: MotorOn = true; break;
                    case 0xA: ActiveDrive = 0; break;
                    case 0xB: ActiveDrive = 1; break;
                    case 0xC: LoadLatch = false; break;
                    case 0xD: LoadLatch = true; break;
                    case 0xE: WriteMode = false; break;
                    case 0xF: WriteMode = true; break;
                }

                if(isWrite && WriteMode && LoadLatch)
                {
                    dataLatch = value;
                }

                if(!WriteMode && !LoadLatch && (sw == 0xC || (sw & 0x01) == 0))
                {
                    byte[] img = diskImages[ActiveDrive];
                    if(img != null && img.Length > 0 && MotorOn)
                    {
                        int trackOffset = (CurrentTrack * 4096) % img.Length;
                        byte b = img[(trackOffset + byteCursor) % img.Length];
                        byteCursor = (byteCursor + 1) % 4096;
                        return (byte)(b | 0x80);
                    }
                }

                if(LoadLatch && !WriteMode)
                {
                    // Status bit 7 = Write Protect (0 = writable when image loaded)
                    return diskImages[ActiveDrive] != null ? (byte)0x00 : (byte)0x80;
                }

                return dataLatch;
            }
        }

        private readonly byte[][] diskImages;
        private readonly object syncLock = new object();
        private int phaseStates;
        private byte dataLatch;
        private int byteCursor;
    }
}
