using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Threading;
using Antmicro.Renode.Peripherals.Sound;

namespace MegaDriveVgmEngine
{
    public static class Program
    {
        private static readonly MegaDriveYm2612 ym = new MegaDriveYm2612();
        private static readonly MegaDrivePsg psg = new MegaDrivePsg();

        private static byte[] vgmData = Array.Empty<byte>();
        private static byte[] pcmBank = Array.Empty<byte>();
        private static int pcmPos;
        private static int dataStart = 0x40;
        private static int loopStart = 0;
        private static uint totalSamples = 0;
        private static uint loopSamples = 0;
        private static uint currentSample = 0;
        private static int pc = 0x40;
        private static int waitSamples = 0;

        private static volatile bool running = true;
        private static volatile bool playing = false;
        private static volatile bool loopEnabled = true;
        private static volatile bool muted = false;
        private static readonly object stateLock = new object();

        // GD3 Metadata
        private static string metaTitle = "No Track Loaded";
        private static string metaGame = "Sega Mega Drive / Genesis";
        private static string metaAuthor = "YM2612 + SN76489";

        // Audio pipe (pw-cat) + DC blocker
        private static Process audioProc;
        private static Stream audioStream;
        private static double dcPrevInL, dcPrevOutL, dcPrevInR, dcPrevOutR;

        // Scope ring (64 stereo samples for 60 FPS UI oscilloscope)
        private static readonly sbyte[] scopeL = new sbyte[64];
        private static readonly sbyte[] scopeR = new sbyte[64];
        private static int scopeIdx = 0;

        // TCP Telemetry & Control
        private static TcpListener tcpServer;
        private static readonly List<TcpClient> clients = new List<TcpClient>();
        private static readonly object clientsLock = new object();

        public static void Main(string[] args)
        {
            int port = args.Length > 0 && int.TryParse(args[0], out int p) ? p : 19680;
            StartAudioPipe();

            tcpServer = new TcpListener(IPAddress.Loopback, port);
            tcpServer.Start();
            Console.WriteLine($"VGM_ENGINE_READY:{port}");
            Console.Out.Flush();

            var acceptThread = new Thread(AcceptLoop) { IsBackground = true };
            acceptThread.Start();

            var audioThread = new Thread(AudioRenderLoop) { IsBackground = true, Priority = ThreadPriority.AboveNormal };
            audioThread.Start();

            while(running)
            {
                Thread.Sleep(50);
            }
            try { audioStream?.Close(); } catch { }
            try { audioProc?.Kill(); } catch { }
        }

        private static void StartAudioPipe()
        {
            try
            {
                var psi = new ProcessStartInfo("pw-cat", "-p --rate 44100 --channels 2 --format s16 --latency 30ms -")
                {
                    UseShellExecute = false,
                    RedirectStandardInput = true,
                    RedirectStandardError = false,
                    CreateNoWindow = true,
                };
                audioProc = Process.Start(psi);
                audioStream = audioProc?.StandardInput.BaseStream;
            }
            catch
            {
                audioStream = null;
            }
        }

        private static void AcceptLoop()
        {
            while(running)
            {
                try
                {
                    var client = tcpServer.AcceptTcpClient();
                    client.NoDelay = true;
                    lock(clientsLock) clients.Add(client);
                    new Thread(() => ClientRxLoop(client)) { IsBackground = true }.Start();
                }
                catch { if(running) Thread.Sleep(50); }
            }
        }

        private static void ClientRxLoop(TcpClient client)
        {
            try
            {
                using(var reader = new StreamReader(client.GetStream(), Encoding.UTF8, false, 4096, true))
                {
                    while(running && client.Connected)
                    {
                        string line = reader.ReadLine();
                        if(line == null) break;
                        HandleCommand(line.Trim());
                    }
                }
            }
            catch { }
            finally
            {
                lock(clientsLock) clients.Remove(client);
                try { client.Close(); } catch { }
            }
        }

        private static void HandleCommand(string cmd)
        {
            if(string.IsNullOrEmpty(cmd)) return;
            if(cmd.StartsWith("LOAD ", StringComparison.Ordinal))
            {
                string path = cmd.Substring(5).Trim();
                LoadVgmFile(path);
            }
            else if(cmd == "PLAY") { playing = true; }
            else if(cmd == "PAUSE") { playing = false; }
            else if(cmd == "STOP")
            {
                lock(stateLock)
                {
                    playing = false;
                    ResetPlayback();
                }
            }
            else if(cmd.StartsWith("MUTE ", StringComparison.Ordinal))
            {
                muted = cmd.EndsWith("1");
            }
            else if(cmd.StartsWith("LOOP ", StringComparison.Ordinal))
            {
                loopEnabled = cmd.EndsWith("1");
            }
            else if(cmd.StartsWith("SEEK ", StringComparison.Ordinal) && uint.TryParse(cmd.Substring(5), out uint targetSample))
            {
                SeekToSample(targetSample);
            }
            else if(cmd == "QUIT")
            {
                running = false;
            }
        }

        private static void LoadVgmFile(string path)
        {
            if(!File.Exists(path)) return;
            byte[] raw = File.ReadAllBytes(path);
            if(raw.Length >= 2 && raw[0] == 0x1F && raw[1] == 0x8B)
            {
                using(var ms = new MemoryStream(raw))
                using(var gz = new GZipStream(ms, CompressionMode.Decompress))
                using(var outMs = new MemoryStream())
                {
                    gz.CopyTo(outMs);
                    raw = outMs.ToArray();
                }
            }
            if(raw.Length < 0x40 || Encoding.ASCII.GetString(raw, 0, 4) != "Vgm ") return;

            lock(stateLock)
            {
                vgmData = raw;
                uint ver = BitConverter.ToUInt32(raw, 0x08);
                totalSamples = BitConverter.ToUInt32(raw, 0x18);
                uint loopRel = BitConverter.ToUInt32(raw, 0x1C);
                loopStart = loopRel != 0 ? (0x1C + (int)loopRel) : 0;
                loopSamples = BitConverter.ToUInt32(raw, 0x20);
                uint dataRel = ver >= 0x150 ? BitConverter.ToUInt32(raw, 0x34) : 0;
                dataStart = dataRel != 0 ? (0x34 + (int)dataRel) : 0x40;
                if(dataStart < 0x40 || dataStart >= raw.Length) dataStart = 0x40;

                ParseGd3(raw, Path.GetFileName(path));
                ResetPlayback();
                playing = true;
            }
            BroadcastMetadata();
        }

        private static void ParseGd3(byte[] raw, string fallbackName)
        {
            metaTitle = fallbackName;
            metaGame = "Sega Mega Drive / Genesis";
            metaAuthor = "YM2612 + SN76489";
            uint gd3Rel = BitConverter.ToUInt32(raw, 0x14);
            if(gd3Rel == 0) return;
            int off = 0x14 + (int)gd3Rel;
            if(off + 12 >= raw.Length || Encoding.ASCII.GetString(raw, off, 4) != "Gd3 ") return;
            int pos = off + 12;
            var fields = new List<string>();
            var sb = new StringBuilder();
            while(pos + 1 < raw.Length && fields.Count < 11)
            {
                ushort ch = (ushort)(raw[pos] | (raw[pos + 1] << 8));
                pos += 2;
                if(ch == 0)
                {
                    fields.Add(sb.ToString());
                    sb.Clear();
                }
                else
                {
                    sb.Append((char)ch);
                }
            }
            if(fields.Count > 0 && !string.IsNullOrWhiteSpace(fields[0])) metaTitle = fields[0];
            if(fields.Count > 2 && !string.IsNullOrWhiteSpace(fields[2])) metaGame = fields[2];
            if(fields.Count > 6 && !string.IsNullOrWhiteSpace(fields[6])) metaAuthor = fields[6];
        }

        private static void ResetPlayback()
        {
            ym.Reset();
            psg.Reset();
            pcmBank = Array.Empty<byte>();
            pcmPos = 0;
            pc = dataStart;
            waitSamples = 0;
            currentSample = 0;
            dcPrevInL = dcPrevOutL = dcPrevInR = dcPrevOutR = 0.0;
        }

        private static void SeekToSample(uint target)
        {
            lock(stateLock)
            {
                if(vgmData.Length < 0x40) return;
                ResetPlayback();
                while(currentSample < target && pc < vgmData.Length)
                {
                    if(waitSamples > 0)
                    {
                        uint step = Math.Min((uint)waitSamples, target - currentSample);
                        waitSamples -= (int)step;
                        currentSample += step;
                        continue;
                    }
                    if(!StepVgmCommand(fastSeek: true)) break;
                }
            }
        }

        private static bool StepVgmCommand(bool fastSeek = false)
        {
            if(pc >= vgmData.Length) return false;
            byte op = vgmData[pc++];
            if(op == 0x50 && pc < vgmData.Length) // PSG
            {
                psg.Write(vgmData[pc++]);
            }
            else if((op == 0x52 || op == 0x53) && pc + 1 < vgmData.Length) // YM2612 Port 0/1
            {
                byte reg = vgmData[pc++];
                byte val = vgmData[pc++];
                int basePort = (op == 0x52) ? 0 : 2;
                ym.Write(basePort, reg);
                ym.Write(basePort + 1, val);
            }
            else if(op == 0x4F && pc < vgmData.Length)
            {
                pc++; // Game Gear PSG stereo
            }
            else if(op == 0x61 && pc + 1 < vgmData.Length)
            {
                waitSamples = vgmData[pc] | (vgmData[pc + 1] << 8);
                pc += 2;
            }
            else if(op == 0x62)
            {
                waitSamples = 735;
            }
            else if(op == 0x63)
            {
                waitSamples = 882;
            }
            else if(op == 0x66) // End of sound data
            {
                if(loopEnabled && loopStart > 0 && loopStart < vgmData.Length && !fastSeek)
                {
                    pc = loopStart;
                    if(totalSamples >= loopSamples) currentSample = totalSamples - loopSamples;
                }
                else
                {
                    playing = false;
                    return false;
                }
            }
            else if(op == 0x67 && pc + 5 < vgmData.Length) // Data Block
            {
                pc++; // 0x66
                byte blockType = vgmData[pc++];
                int size = BitConverter.ToInt32(vgmData, pc);
                pc += 4;
                if(size > 0 && pc + size <= vgmData.Length)
                {
                    if(blockType == 0x00)
                    {
                        pcmBank = new byte[size];
                        Buffer.BlockCopy(vgmData, pc, pcmBank, 0, size);
                        pcmPos = 0;
                    }
                    pc += size;
                }
            }
            else if(op >= 0x70 && op <= 0x7F)
            {
                waitSamples = (op & 0x0F) + 1;
            }
            else if(op >= 0x80 && op <= 0x8F)
            {
                if(pcmPos < pcmBank.Length)
                {
                    ym.Write(0, 0x2A);
                    ym.Write(1, pcmBank[pcmPos++]);
                }
                waitSamples = op & 0x0F;
            }
            else if(op == 0xE0 && pc + 3 < vgmData.Length)
            {
                pcmPos = BitConverter.ToInt32(vgmData, pc);
                pc += 4;
            }
            else if(op >= 0x30 && op <= 0x3F) pc += 1;
            else if(op >= 0x40 && op <= 0x4E) pc += 2;
            else if(op >= 0x51 && op <= 0x5F) pc += 2;
            else if(op >= 0xA0 && op <= 0xBF) pc += 2;
            else if(op >= 0xC0 && op <= 0xDF) pc += 3;
            else if(op >= 0xE1 && op <= 0xFF) pc += 4;
            else if(op == 0x90 || op == 0x91 || op == 0x95) pc += 4;
            else if(op == 0x92) pc += 5;
            else if(op == 0x93) pc += 10;
            else if(op == 0x94) pc += 1;
            return true;
        }

        private static void AudioRenderLoop()
        {
            const int chunkSamples = 735; // 60 FPS chunks (16.66 ms)
            var pcmBuf = new byte[chunkSamples * 4];
            var telemPkt = new byte[4 + 4 + 4 + 1 + 14 + 8 + 128]; // 163 bytes
            var sw = Stopwatch.StartNew();
            double nextChunkMs = 0.0;

            while(running)
            {
                for(int i = 0; i < chunkSamples; i++)
                {
                    double l = 0.0, r = 0.0;
                    if(playing)
                    {
                        lock(stateLock)
                        {
                            while(waitSamples <= 0 && playing)
                            {
                                if(!StepVgmCommand()) break;
                            }
                            if(waitSamples > 0) waitSamples--;
                            currentSample++;
                            ym.Tick68kCycles(174); // ~7,670,454 / 44,100
                            if(!muted)
                            {
                                ym.NextStereoSample(out double ymL, out double ymR);
                                double p = psg.NextSample();
                                double rawL = ymL + p;
                                double rawR = ymR + p;
                                double fltL = rawL - dcPrevInL + 0.995 * dcPrevOutL;
                                dcPrevInL = rawL; dcPrevOutL = fltL;
                                double fltR = rawR - dcPrevInR + 0.995 * dcPrevOutR;
                                dcPrevInR = rawR; dcPrevOutR = fltR;
                                l = Math.Max(-1.0, Math.Min(1.0, fltL));
                                r = Math.Max(-1.0, Math.Min(1.0, fltR));
                            }
                        }
                    }

                    short sL = (short)(l * 24000.0);
                    short sR = (short)(r * 24000.0);
                    int bOff = i * 4;
                    pcmBuf[bOff] = (byte)(sL & 0xFF);
                    pcmBuf[bOff + 1] = (byte)(sL >> 8);
                    pcmBuf[bOff + 2] = (byte)(sR & 0xFF);
                    pcmBuf[bOff + 3] = (byte)(sR >> 8);

                    if((i % 11) == 0 && scopeIdx < 64)
                    {
                        scopeL[scopeIdx] = (sbyte)(l * 120.0);
                        scopeR[scopeIdx] = (sbyte)(r * 120.0);
                        scopeIdx++;
                    }
                }
                scopeIdx = 0;

                if(audioStream != null)
                {
                    try { audioStream.Write(pcmBuf, 0, pcmBuf.Length); }
                    catch { audioStream = null; }
                }
                else
                {
                    nextChunkMs += 16.6667;
                    int sleepMs = (int)(nextChunkMs - sw.Elapsed.TotalMilliseconds);
                    if(sleepMs > 0) Thread.Sleep(sleepMs);
                }

                SendTelemetry(telemPkt);
            }
        }

        private static void SendTelemetry(byte[] pkt)
        {
            pkt[0] = (byte)'V'; pkt[1] = (byte)'G'; pkt[2] = (byte)'6'; pkt[3] = (byte)'0';
            BitConverter.GetBytes(currentSample).CopyTo(pkt, 4);
            BitConverter.GetBytes(totalSamples).CopyTo(pkt, 8);
            pkt[12] = (byte)(playing ? 1 : 0);
            byte[] ymT = ym.GetTelemetry();
            byte[] psgT = psg.GetTelemetry();
            Buffer.BlockCopy(ymT, 0, pkt, 13, 14);
            Buffer.BlockCopy(psgT, 0, pkt, 27, 8);
            Buffer.BlockCopy(scopeL, 0, pkt, 35, 64);
            Buffer.BlockCopy(scopeR, 0, pkt, 99, 64);
            BroadcastBytes(pkt);
        }

        private static void BroadcastMetadata()
        {
            string json = $"META|{metaTitle.Replace("|", " ")}|{metaGame.Replace("|", " ")}|{metaAuthor.Replace("|", " ")}\n";
            byte[] msg = Encoding.UTF8.GetBytes(json);
            byte[] pkt = new byte[4 + 2 + msg.Length];
            pkt[0] = (byte)'M'; pkt[1] = (byte)'E'; pkt[2] = (byte)'T'; pkt[3] = (byte)'A';
            pkt[4] = (byte)(msg.Length & 0xFF);
            pkt[5] = (byte)(msg.Length >> 8);
            Buffer.BlockCopy(msg, 0, pkt, 6, msg.Length);
            BroadcastBytes(pkt);
        }

        private static void BroadcastBytes(byte[] data)
        {
            lock(clientsLock)
            {
                for(int i = clients.Count - 1; i >= 0; i--)
                {
                    try { clients[i].GetStream().Write(data, 0, data.Length); }
                    catch { clients.RemoveAt(i); }
                }
            }
        }
    }
}
