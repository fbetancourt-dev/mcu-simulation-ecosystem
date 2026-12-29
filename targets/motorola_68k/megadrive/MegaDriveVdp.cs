using System;

namespace Antmicro.Renode.Peripherals.Video
{
    /// <summary>
    /// Sega Mega Drive / Genesis VDP (YM7101).
    /// Supports 64 KB VRAM, 64-entry 9-bit CRAM, 40-entry VSRAM, Scroll Planes A/B,
    /// Window Plane, 80 Hardware Sprites, H/V Scroll modes, DMA (68K->VRAM, Fill, Copy),
    /// HBlank/VBlank IRQs, and 320x224 (H40) / 256x224 (H32) scanline rendering.
    /// </summary>
    public class MegaDriveVdp
    {
        public const int MaxWidth = 320;
        public const int MaxHeight = 224;

        private readonly byte[] vram = new byte[65536];
        private readonly ushort[] cram = new ushort[64];
        private readonly ushort[] vsram = new ushort[40];
        private readonly byte[] regs = new byte[24];
        private readonly uint[] frameBuffer = new uint[MaxWidth * MaxHeight];
        private readonly byte[] linePrio = new byte[MaxWidth];
        private readonly byte[] spriteDrawn = new byte[MaxWidth];

        // Control port state
        private bool cmdPending;
        private uint cmdWord;
        private byte codeReg;
        private ushort addrReg;
        private bool dmaFillPending;

        // Scanline / HV counters
        private int currentLine;
        private int hCounter;
        private int hIntCounter;
        private bool vBlankFlag;
        private bool hBlankFlag;
        private bool vIntPending;
        private bool hIntPending;
        private bool spriteOverflow;
        private bool spriteCollision;
        private bool oddFrame;
        private int pendingDmaStallCycles;
        private readonly byte[] lineIsShadow = new byte[MaxWidth];

        // External 68K memory reader callback for DMA 68k->VRAM
        public Func<uint, ushort> Read68kWord { get; set; }

        public MegaDriveVdp()
        {
            Reset();
        }

        public void Reset()
        {
            Array.Clear(vram, 0, vram.Length);
            Array.Clear(cram, 0, cram.Length);
            Array.Clear(vsram, 0, vsram.Length);
            Array.Clear(regs, 0, regs.Length);
            Array.Clear(frameBuffer, 0, frameBuffer.Length);
            regs[1] = 0x04;  // Mega Drive mode
            regs[12] = 0x81; // H40 (320px) default
            regs[15] = 0x02; // Auto-increment = 2
            cmdPending = false;
            cmdWord = 0;
            codeReg = 0;
            addrReg = 0;
            dmaFillPending = false;
            currentLine = 0;
            hCounter = 0;
            hIntCounter = 255;
            vBlankFlag = false;
            hBlankFlag = false;
            vIntPending = false;
            hIntPending = false;
            spriteOverflow = false;
            spriteCollision = false;
            oddFrame = false;
            pendingDmaStallCycles = 0;
        }

        public int ActiveWidth => (regs[12] & 0x01) != 0 ? 320 : 256;
        public int ActiveHeight => (regs[1] & 0x08) != 0 ? 240 : 224;
        public bool DisplayEnabled => (regs[1] & 0x40) != 0;
        public bool VBlankIrqEnabled => (regs[1] & 0x20) != 0;
        public bool HBlankIrqEnabled => (regs[0] & 0x10) != 0;
        public bool ConsumeVBlankIrq() { bool v = vIntPending && VBlankIrqEnabled; vIntPending = false; return v; }
        public bool ConsumeHBlankIrq() { bool h = hIntPending && HBlankIrqEnabled; hIntPending = false; return h; }
        public int ConsumeDmaStallCycles() { int c = pendingDmaStallCycles; pendingDmaStallCycles = 0; return c; }

        public ushort ReadControl16()
        {
            cmdPending = false;
            dmaFillPending = false;
            ushort st = 0x3600; // FIFO empty (bit 9) + fixed bits
            if(vBlankFlag) st |= 0x0008;
            if(hBlankFlag) st |= 0x0004;
            if((regs[12] & 0x06) != 0 && oddFrame) st |= 0x0010;
            if(spriteOverflow) { st |= 0x0040; spriteOverflow = false; }
            if(spriteCollision) { st |= 0x0020; spriteCollision = false; }
            if(vIntPending)
            {
                st |= 0x0080;
            }
            return st;
        }

        public ushort ReadHvCounter16()
        {
            int vc = currentLine;
            bool pal = (regs[1] & 0x08) != 0;
            if(!pal && vc >= 0xEB) vc -= 6;
            else if(pal && vc >= 0x100) vc -= 57;
            if((regs[12] & 0x06) != 0)
                vc = (vc & 0xFE) | ((vc >> 8) & 1);
            byte v = (byte)(vc & 0xFF);
            byte h = (byte)(hCounter & 0xFF);
            return (ushort)((v << 8) | h);
        }

        public ushort ReadData16()
        {
            cmdPending = false;
            ushort val = 0;
            int target = codeReg & 0x0F;
            if(target == 0x00) // VRAM
            {
                int a = addrReg & 0xFFFE;
                val = (ushort)((vram[a] << 8) | vram[a + 1]);
            }
            else if(target == 0x08) // CRAM
            {
                val = cram[(addrReg >> 1) & 0x3F];
            }
            else if(target == 0x04) // VSRAM
            {
                int idx = (addrReg >> 1) & 0x3F;
                if(idx < 40) val = vsram[idx];
            }
            addrReg = (ushort)(addrReg + regs[15]);
            return val;
        }

        public void WriteControl16(ushort val)
        {
            if(!cmdPending)
            {
                if((val & 0xC000) == 0x8000) // Register write
                {
                    int r = (val >> 8) & 0x1F;
                    if(r < 24) regs[r] = (byte)(val & 0xFF);
                    return;
                }
                cmdWord = (uint)(val << 16);
                cmdPending = true;
                return;
            }
            cmdWord |= val;
            cmdPending = false;
            addrReg = (ushort)(((cmdWord >> 16) & 0x3FFF) | ((cmdWord & 0x0003) << 14));
            codeReg = (byte)(((cmdWord >> 30) & 0x03) | ((cmdWord >> 2) & 0x3C));

            if((codeReg & 0x20) != 0 && (regs[1] & 0x10) != 0) // DMA
            {
                int dmaMode = (regs[23] >> 6) & 3;
                if(dmaMode == 2)
                {
                    dmaFillPending = true;
                }
                else if(dmaMode == 3)
                {
                    ExecuteDmaCopy();
                }
                else
                {
                    ExecuteDma68kToVram();
                }
            }
        }

        public void WriteData16(ushort val)
        {
            cmdPending = false;
            if(dmaFillPending)
            {
                dmaFillPending = false;
                ExecuteDmaFill((byte)(val >> 8));
                return;
            }
            WriteDataNormal(val);
        }

        private void WriteDataNormal(ushort val)
        {

            int target = codeReg & 0x0F;
            if(target == 0x01) // VRAM write (respecting A0 byte-swap on odd addresses)
            {
                int a = addrReg & 0xFFFE;
                if((addrReg & 1) != 0)
                {
                    vram[a] = (byte)(val & 0xFF);
                    vram[a + 1] = (byte)(val >> 8);
                }
                else
                {
                    vram[a] = (byte)(val >> 8);
                    vram[a + 1] = (byte)(val & 0xFF);
                }
            }
            else if(target == 0x03) // CRAM write
            {
                cram[(addrReg >> 1) & 0x3F] = (ushort)(val & 0x0EEE);
            }
            else if(target == 0x05) // VSRAM write
            {
                int idx = (addrReg >> 1) & 0x3F;
                if(idx < 40) vsram[idx] = (ushort)(val & 0x07FF);
            }
            addrReg = (ushort)(addrReg + regs[15]);
        }

        private int GetDmaLength()
        {
            int len = regs[19] | (regs[20] << 8);
            return len == 0 ? 65536 : len;
        }

        private void ExecuteDmaFill(byte fillByte)
        {
            int len = GetDmaLength();
            int inc = regs[15];
            for(int i = 0; i < len; i++)
            {
                vram[(addrReg ^ 1) & 0xFFFF] = fillByte;
                addrReg = (ushort)(addrReg + inc);
            }
            regs[19] = 0;
            regs[20] = 0;
        }

        private void ExecuteDmaCopy()
        {
            if((codeReg & 0x10) == 0) return;
            int len = GetDmaLength();
            ushort src = (ushort)(regs[21] | (regs[22] << 8));
            int inc = regs[15];
            for(int i = 0; i < len; i++)
            {
                vram[(addrReg ^ 1) & 0xFFFF] = vram[(src ^ 1) & 0xFFFF];
                src++;
                addrReg = (ushort)(addrReg + inc);
            }
            regs[19] = 0;
            regs[20] = 0;
            regs[21] = (byte)(src & 0xFF);
            regs[22] = (byte)(src >> 8);
        }

        private void ExecuteDma68kToVram()
        {
            if(Read68kWord == null) return;
            int len = GetDmaLength();
            uint baseHi = (uint)((regs[23] & 0x7F) << 17);
            uint srcLow = (uint)((regs[21] << 1) | (regs[22] << 9));
            int inc = regs[15];
            int target = codeReg & 0x0F;
            for(int i = 0; i < len; i++)
            {
                ushort w = Read68kWord(baseHi | (srcLow & 0x1FFFFu));
                if(target == 0x01)
                {
                    int a = addrReg & 0xFFFE;
                    if((addrReg & 1) != 0) { vram[a] = (byte)(w & 0xFF); vram[a + 1] = (byte)(w >> 8); }
                    else { vram[a] = (byte)(w >> 8); vram[a + 1] = (byte)(w & 0xFF); }
                }
                else if(target == 0x03)
                {
                    cram[(addrReg >> 1) & 0x3F] = (ushort)(w & 0x0EEE);
                }
                else if(target == 0x05)
                {
                    int idx = (addrReg >> 1) & 0x3F;
                    if(idx < 40) vsram[idx] = (ushort)(w & 0x07FF);
                }
                srcLow = (srcLow + 2) & 0x1FFFFu;
                addrReg = (ushort)(addrReg + inc);
            }
            regs[19] = 0;
            regs[20] = 0;
            regs[21] = (byte)((srcLow >> 1) & 0xFF);
            regs[22] = (byte)((srcLow >> 9) & 0xFF);
            pendingDmaStallCycles += len * 2;
        }

        private static uint CramToArgb(ushort c)
        {
            // Mega Drive CRAM: 0000 BBB0 GGG0 RRR0 (3 bits each -> 8-bit)
            int r = ((c >> 1) & 7) * 36;
            int g = ((c >> 5) & 7) * 36;
            int b = ((c >> 9) & 7) * 36;
            return 0xFF000000u | ((uint)r << 16) | ((uint)g << 8) | (uint)b;
        }

        /// <summary>Advance one scanline (returns true on VBlank frame completion).</summary>
        public bool StepScanline()
        {
            int totalLines = (regs[1] & 0x08) != 0 ? 313 : 262;
            if(currentLine < ActiveHeight)
            {
                vBlankFlag = false;
                if(currentLine < MaxHeight) RenderScanline(currentLine);
                if(--hIntCounter < 0)
                {
                    hIntCounter = regs[10];
                    hIntPending = true;
                }
            }
            else
            {
                hIntCounter = regs[10];
            }

            currentLine++;
            hCounter = (hCounter + 171) & 0xFF;
            if(currentLine == ActiveHeight)
            {
                vBlankFlag = true;
                vIntPending = true;
                return true;
            }
            if(currentLine >= totalLines)
            {
                currentLine = 0;
                oddFrame = !oddFrame;
                vBlankFlag = false;
            }
            return false;
        }

        private void RenderScanline(int y)
        {
            int w = ActiveWidth;
            int rowBase = y * MaxWidth;
            uint bgCol = CramToArgb(cram[regs[7] & 0x3F]);

            if(!DisplayEnabled)
            {
                for(int x = 0; x < MaxWidth; x++) frameBuffer[rowBase + x] = bgCol;
                return;
            }

            for(int x = 0; x < MaxWidth; x++) frameBuffer[rowBase + x] = bgCol;

            int planeCols = new[] { 32, 64, 32, 128 }[regs[16] & 3];
            int planeRows = new[] { 32, 64, 32, 128 }[(regs[16] >> 4) & 3];

            ushort planeABase = (ushort)((regs[2] & 0x38) << 10);
            ushort planeBBase = (ushort)((regs[4] & 0x07) << 13);
            ushort hScrollBase = (ushort)((regs[13] & 0x3F) << 10);

            int hMode = regs[11] & 3;
            int hOff = hMode == 0 ? 0 : (hMode == 1 ? (y & 7) * 4 : (hMode == 2 ? (y & ~7) * 4 : y * 4));
            int hScrollA = (short)((vram[(hScrollBase + hOff) & 0xFFFF] << 8) | vram[(hScrollBase + hOff + 1) & 0xFFFF]);
            int hScrollB = (short)((vram[(hScrollBase + hOff + 2) & 0xFFFF] << 8) | vram[(hScrollBase + hOff + 3) & 0xFFFF]);
            int vScrollA = vsram[0] & 0x3FF;
            int vScrollB = vsram[1] & 0x3FF;

            // Single-pass Plane B + Plane A + Window with per-pixel priority buffer, then SAT-ordered Sprites
            Array.Clear(linePrio, 0, w);
            Array.Clear(lineIsShadow, 0, w);
            bool shEnabled = (regs[12] & 0x08) != 0;
            bool vCellScroll = (regs[11] & 0x04) != 0;
            DrawPlaneLineCombined(y, w, rowBase, planeBBase, planeCols, planeRows, hScrollB, vScrollB, isPlaneA: false, vCellScroll: vCellScroll, shEnabled: shEnabled);
            DrawPlaneLineCombined(y, w, rowBase, planeABase, planeCols, planeRows, hScrollA, vScrollA, isPlaneA: true, vCellScroll: vCellScroll, shEnabled: shEnabled);
            DrawWindowLine(y, w, rowBase, shEnabled);
            DrawSpritesLineOrdered(y, w, rowBase, shEnabled);

            // Left-column 8px blanking (regs[0] bit 5)
            if((regs[0] & 0x20) != 0)
            {
                for(int x = 0; x < 8; x++) frameBuffer[rowBase + x] = bgCol;
            }
        }

        private static uint ScaleBrightness(uint argb, bool highlight)
        {
            int r = (int)((argb >> 16) & 0xFF);
            int g = (int)((argb >> 8) & 0xFF);
            int b = (int)(argb & 0xFF);
            if(highlight)
            {
                r = Math.Min(255, r + (r >> 1) + 40);
                g = Math.Min(255, g + (g >> 1) + 40);
                b = Math.Min(255, b + (b >> 1) + 40);
            }
            else
            {
                r >>= 1; g >>= 1; b >>= 1;
            }
            return 0xFF000000u | ((uint)r << 16) | ((uint)g << 8) | (uint)b;
        }

        private bool IsWindowLineAndPixelCheck(int y, out bool yInWin, out int splitX, out bool winRight)
        {
            int winH = regs[17] & 0x1F;
            winRight = (regs[17] & 0x80) != 0;
            int winV = regs[18] & 0x1F;
            bool winDown = (regs[18] & 0x80) != 0;
            int splitY = winV * 8;
            yInWin = winDown ? (y >= splitY) : (y < splitY);
            splitX = winH * 16;
            return yInWin || winRight || winH > 0;
        }

        private void DrawWindowLine(int y, int w, int rowBase, bool shEnabled)
        {
            if(!IsWindowLineAndPixelCheck(y, out bool yInWin, out int splitX, out bool winRight)) return;

            bool h40 = (w == 320);
            ushort winBase = (ushort)((regs[3] & (h40 ? 0x3C : 0x3E)) << 10);
            int cols = h40 ? 64 : 32;
            int tileRow = y >> 3;
            int py = y & 7;

            for(int x = 0; x < w; x++)
            {
                bool xInWin = winRight ? (x >= splitX) : (x < splitX);
                if(!yInWin && !xInWin) continue;

                int tileCol = x >> 3;
                int px = x & 7;
                int entryAddr = (winBase + (tileRow * cols + tileCol) * 2) & 0xFFFF;
                ushort entry = (ushort)((vram[entryAddr] << 8) | vram[entryAddr + 1]);
                bool high = (entry & 0x8000) != 0;
                if(!high && linePrio[x] != 0) continue;
                int pal = (entry >> 13) & 3;
                bool vFlip = (entry & 0x1000) != 0;
                bool hFlip = (entry & 0x0800) != 0;
                int tileIdx = entry & 0x07FF;

                int ty = vFlip ? (7 - py) : py;
                int tx = hFlip ? (7 - px) : px;
                int byteAddr = ((tileIdx * 32) + ty * 4 + (tx >> 1)) & 0xFFFF;
                byte b = vram[byteAddr];
                int cIdx = (tx & 1) == 0 ? (b >> 4) : (b & 0x0F);
                if(cIdx == 0) continue;

                uint argb = CramToArgb(cram[(pal << 4) | cIdx]);
                if(shEnabled && !high) argb = ScaleBrightness(argb, highlight: false);
                frameBuffer[rowBase + x] = argb;
                if(high) linePrio[x] = 1;
            }
        }

        private void DrawPlaneLineCombined(int y, int w, int rowBase, ushort nameBase, int cols, int rows, int hScroll, int vScroll, bool isPlaneA, bool vCellScroll, bool shEnabled)
        {
            int colMask = cols - 1;
            int rowMask = (rows * 8) - 1;
            bool yInWin = false, winRight = false;
            int splitX = 0;
            bool checkWin = isPlaneA && IsWindowLineAndPixelCheck(y, out yInWin, out splitX, out winRight);

            for(int x = 0; x < w; x++)
            {
                if(checkWin && (yInWin || (winRight ? (x >= splitX) : (x < splitX)))) continue;
                int vs = vScroll;
                if(vCellScroll)
                {
                    int col = (x - (hScroll & 15)) >> 4;
                    if(col < 0)
                    {
                        vs = (w == 320) ? ((vsram[38] & vsram[39]) & 0x3FF) : 0;
                    }
                    else
                    {
                        int vsIdx = (col * 2) + (isPlaneA ? 0 : 1);
                        if(vsIdx < 40) vs = vsram[vsIdx] & 0x3FF;
                    }
                }
                int sy = (y + vs) & rowMask;
                int tileRow = sy >> 3;
                int py = sy & 7;

                int sx = (x - hScroll) & ((cols * 8) - 1);
                int tileCol = (sx >> 3) & colMask;
                int px = sx & 7;

                int entryAddr = (nameBase + (tileRow * cols + tileCol) * 2) & 0xFFFF;
                ushort entry = (ushort)((vram[entryAddr] << 8) | vram[entryAddr + 1]);
                bool high = (entry & 0x8000) != 0;
                if(isPlaneA && !high && linePrio[x] != 0) continue;

                int pal = (entry >> 13) & 3;
                bool vFlip = (entry & 0x1000) != 0;
                bool hFlip = (entry & 0x0800) != 0;
                int tileIdx = entry & 0x07FF;

                int ty = vFlip ? (7 - py) : py;
                int tx = hFlip ? (7 - px) : px;
                int byteAddr = ((tileIdx * 32) + ty * 4 + (tx >> 1)) & 0xFFFF;
                byte b = vram[byteAddr];
                int cIdx = (tx & 1) == 0 ? (b >> 4) : (b & 0x0F);
                if(cIdx == 0) continue;

                uint argb = CramToArgb(cram[(pal << 4) | cIdx]);
                if(shEnabled && !high) argb = ScaleBrightness(argb, highlight: false);
                frameBuffer[rowBase + x] = argb;
                if(high) linePrio[x] = 1;
            }
        }

        private void DrawSpritesLineOrdered(int y, int w, int rowBase, bool shEnabled)
        {
            Array.Clear(spriteDrawn, 0, w);
            ushort satBase = (ushort)((regs[5] & (w == 320 ? 0x7E : 0x7F)) << 9);
            int maxSat = (w == 320) ? 80 : 64;
            int maxSpritesLine = (w == 320) ? 20 : 16;
            int lineSprites = 0;
            bool seenNonZeroSprite = false;
            int idx = 0;
            for(int count = 0; count < maxSat; count++)
            {
                int a = (satBase + idx * 8) & 0xFFFF;
                int sy = ((vram[a] << 8) | vram[a + 1]) & 0x3FF;
                sy -= 128;
                byte sizeByte = vram[a + 2];
                int hTiles = (sizeByte & 3) + 1;
                int wTiles = ((sizeByte >> 2) & 3) + 1;
                int link = vram[a + 3] & 0x7F;
                ushort attr = (ushort)((vram[a + 4] << 8) | vram[a + 5]);
                int rawX = ((vram[a + 6] << 8) | vram[a + 7]) & 0x3FF;
                int sx = rawX - 128;

                int sprH = hTiles * 8;
                if(y >= sy && y < sy + sprH)
                {
                    if(++lineSprites > maxSpritesLine)
                    {
                        spriteOverflow = true;
                        break;
                    }
                    if(rawX == 0 && seenNonZeroSprite) break;
                    if(rawX != 0) seenNonZeroSprite = true;
                    bool highPrio = (attr & 0x8000) != 0;
                    int pal = (attr >> 13) & 3;
                    bool vFlip = (attr & 0x1000) != 0;
                    bool hFlip = (attr & 0x0800) != 0;
                    int baseTile = attr & 0x07FF;

                    int py = vFlip ? (sprH - 1 - (y - sy)) : (y - sy);
                    int tileY = py >> 3;
                    int rowInTile = py & 7;
                    int sprW = wTiles * 8;

                    for(int dx = 0; dx < sprW; dx++)
                    {
                        int screenX = sx + dx;
                        if(screenX < 0 || screenX >= w) continue;
                        int px = hFlip ? (sprW - 1 - dx) : dx;
                        int tileX = px >> 3;
                        int colInTile = px & 7;
                        int tileIdx = baseTile + tileX * hTiles + tileY;
                        int byteAddr = ((tileIdx * 32) + rowInTile * 4 + (colInTile >> 1)) & 0xFFFF;
                        byte b = vram[byteAddr];
                        int cIdx = (colInTile & 1) == 0 ? (b >> 4) : (b & 0x0F);
                        if(cIdx == 0) continue;
                        if(spriteDrawn[screenX] != 0)
                        {
                            spriteCollision = true;
                            continue;
                        }
                        spriteDrawn[screenX] = 1;
                        if(shEnabled && pal == 3 && cIdx >= 14)
                        {
                            frameBuffer[rowBase + screenX] = ScaleBrightness(frameBuffer[rowBase + screenX], highlight: (cIdx == 14));
                        }
                        else if(highPrio || linePrio[screenX] == 0)
                        {
                            uint argb = CramToArgb(cram[(pal << 4) | cIdx]);
                            if(shEnabled && !highPrio) argb = ScaleBrightness(argb, highlight: false);
                            frameBuffer[rowBase + screenX] = argb;
                        }
                    }
                }
                if(link == 0) break;
                idx = link;
            }
        }

        public void WriteTelemetryFramePacket(byte[] pkt, byte[] ymTelem, byte[] psgTelem, ushort pad1, ushort pad2)
        {
            // Packet: [4B magic "MD60"] [2B w] [2B h] [14B YM2612] [8B PSG] [2B pad1] [2B pad2] [320*224*4B ARGB]
            int pixBytes = MaxWidth * MaxHeight * 4;
            pkt[0] = (byte)'M'; pkt[1] = (byte)'D'; pkt[2] = (byte)'6'; pkt[3] = (byte)'0';
            pkt[4] = (byte)(ActiveWidth & 0xFF); pkt[5] = (byte)(ActiveWidth >> 8);
            pkt[6] = (byte)(ActiveHeight & 0xFF); pkt[7] = (byte)(ActiveHeight >> 8);
            if(ymTelem != null) Array.Copy(ymTelem, 0, pkt, 8, Math.Min(14, ymTelem.Length));
            if(psgTelem != null) Array.Copy(psgTelem, 0, pkt, 22, Math.Min(8, psgTelem.Length));
            pkt[30] = (byte)(pad1 & 0xFF); pkt[31] = (byte)(pad1 >> 8);
            pkt[32] = (byte)(pad2 & 0xFF); pkt[33] = (byte)(pad2 >> 8);
            Buffer.BlockCopy(frameBuffer, 0, pkt, 34, pixBytes);
        }

        public byte[] BuildTelemetryFramePacket(byte[] ymTelem, byte[] psgTelem, ushort pad1, ushort pad2)
        {
            int pixBytes = MaxWidth * MaxHeight * 4;
            var pkt = new byte[34 + pixBytes];
            WriteTelemetryFramePacket(pkt, ymTelem, psgTelem, pad1, pad2);
            return pkt;
        }
    }
}
