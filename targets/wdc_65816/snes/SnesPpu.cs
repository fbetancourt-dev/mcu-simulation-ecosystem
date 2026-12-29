using System;

namespace Antmicro.Renode.Peripherals.Video
{
    /// <summary>
    /// Super Nintendo (SNES) S-PPU1 / S-PPU2 Picture Processing Unit (256x224 NTSC).
    /// Implements 64 KB VRAM, 512-byte 15-bit BGR CGRAM, 544-byte OAM (128 sprites),
    /// Modes 0, 1, 2, 3, 4, 5, 6, and Mode 7 (affine 128x128 8bpp matrix transform),
    /// per-scanline rendering, 8x8/16x16 tiles, 32/64 tilemaps, H/V flip, and INIDISP brightness.
    /// </summary>
    public class SnesPpu
    {
        public const int Width = 256;
        public const int Height = 224;

        private readonly ushort[] vram = new ushort[32768]; // 64 KB
        private readonly ushort[] cgram = new ushort[256];  // 512 bytes (15-bit BGR)
        private readonly uint[] paletteArgb = new uint[256];
        private readonly byte[] oam = new byte[544];

        // Framebuffer (256x224 ARGB32)
        public readonly uint[] FrameBuffer = new uint[Width * Height];

        // PPU Registers
        private byte inidisp = 0x80; // Forced blank at reset
        private byte obsel;
        private ushort oamAddr;
        private byte oamLatch;
        private bool oamFlip;

        private byte bgMode;
        private byte mosaic;
        private readonly byte[] bgSc = new byte[4];
        private byte bg12Nba;
        private byte bg34Nba;

        private readonly ushort[] bgHofs = new ushort[4];
        private readonly ushort[] bgVofs = new ushort[4];
        private byte bgOfsLatch;
        private byte m7OfsLatch;

        private byte vmain;
        private ushort vmAdd;
        private ushort vramReadLatch;

        private byte cgAdd;
        private byte cgLatch;
        private bool cgFlip;

        // Mode 7 registers
        private byte m7Sel;
        private short m7A = 0x0100, m7B, m7C, m7D = 0x0100;
        private short m7X, m7Y;
        private short m7Hofs, m7Vofs;
        private byte m7Latch;
        private int mulResult;

        private byte tm = 0x1F; // Main screen designation
        private byte ts;
        private byte cgwSel;
        private byte cgadsub;
        private ushort coldColor;
        private byte stat77 = 0x01; // S-PPU1 status: bit 6=range over (32+ sprites), bit 7=time over (34+ tiles)

        // HV counters / latch
        private ushort hLatch, vLatch;
        private bool hLatchFlip, vLatchFlip;
        public int CurrentScanline { get; set; }
        public int CurrentHPos { get; set; }

        public byte BgMode => (byte)(bgMode & 0x07);
        public byte IniDisp => inidisp;
        public byte Tm => tm;

        public void Reset()
        {
            Array.Clear(vram, 0, vram.Length);
            Array.Clear(cgram, 0, cgram.Length);
            Array.Clear(oam, 0, oam.Length);
            Array.Clear(FrameBuffer, 0, FrameBuffer.Length);
            inidisp = 0x80;
            obsel = 0;
            oamAddr = 0;
            oamLatch = 0;
            oamFlip = false;
            bgMode = 0;
            mosaic = 0;
            Array.Clear(bgSc, 0, 4);
            bg12Nba = 0;
            bg34Nba = 0;
            Array.Clear(bgHofs, 0, 4);
            Array.Clear(bgVofs, 0, 4);
            bgOfsLatch = 0;
            m7OfsLatch = 0;
            vmain = 0;
            vmAdd = 0;
            vramReadLatch = 0;
            cgAdd = 0;
            cgLatch = 0;
            cgFlip = false;
            m7Sel = 0;
            m7A = 0x0100; m7B = 0; m7C = 0; m7D = 0x0100;
            m7X = 0; m7Y = 0;
            m7Hofs = 0; m7Vofs = 0;
            m7Latch = 0;
            mulResult = 0;
            tm = 0;
            ts = 0;
            cgwSel = 0;
            cgadsub = 0;
            coldColor = 0;
            stat77 = 0x01;
            RebuildPalette();
        }

        private void RebuildPalette()
        {
            int bright = inidisp & 0x0F;
            if((inidisp & 0x80) != 0)
            {
                for(int i = 0; i < 256; i++) paletteArgb[i] = 0xFF000000u;
                return;
            }
            for(int i = 0; i < 256; i++)
            {
                paletteArgb[i] = ConvertBgr15(cgram[i], bright);
            }
        }

        private static uint ConvertBgr15(ushort bgr, int bright)
        {
            int r5 = bgr & 0x1F;
            int g5 = (bgr >> 5) & 0x1F;
            int b5 = (bgr >> 10) & 0x1F;
            int r = ((r5 * 255 / 31) * bright) / 15;
            int g = ((g5 * 255 / 31) * bright) / 15;
            int b = ((b5 * 255 / 31) * bright) / 15;
            return 0xFF000000u | ((uint)r << 16) | ((uint)g << 8) | (uint)b;
        }

        private void UpdatePaletteEntry(int idx)
        {
            if((inidisp & 0x80) != 0)
            {
                paletteArgb[idx] = 0xFF000000u;
            }
            else
            {
                paletteArgb[idx] = ConvertBgr15(cgram[idx], inidisp & 0x0F);
            }
        }

        private ushort TranslateVramAddr(ushort addr)
        {
            switch((vmain >> 2) & 3)
            {
                case 1: return (ushort)((addr & 0xFF00) | ((addr & 0x001F) << 3) | ((addr >> 5) & 7));
                case 2: return (ushort)((addr & 0xFE00) | ((addr & 0x003F) << 3) | ((addr >> 6) & 7));
                case 3: return (ushort)((addr & 0xFC00) | ((addr & 0x007F) << 3) | ((addr >> 7) & 7));
                default: return addr;
            }
        }

        private ushort GetVramInc()
        {
            switch(vmain & 3)
            {
                case 0: return 1;
                case 1: return 32;
                default: return 128;
            }
        }

        public void WriteRegister(ushort addr, byte val)
        {
            switch(addr)
            {
                case 0x2100: // INIDISP
                {
                    bool changed = inidisp != val;
                    inidisp = val;
                    if(changed) RebuildPalette();
                    break;
                }
                case 0x2101: obsel = val; break;
                case 0x2102: oamAddr = (ushort)((oamAddr & 0x0200) | (val << 1)); oamFlip = false; break;
                case 0x2103: oamAddr = (ushort)(((val & 1) << 9) | (oamAddr & 0x01FE)); oamFlip = false; break;
                case 0x2104: // OAMDATA
                {
                    int a = oamAddr & 0x3FF;
                    if(a < 512)
                    {
                        if((a & 1) == 0) oamLatch = val;
                        else
                        {
                            oam[a - 1] = oamLatch;
                            oam[a] = val;
                        }
                    }
                    else
                    {
                        int hi = 512 + (a & 0x1F);
                        if(hi < 544) oam[hi] = val;
                    }
                    oamAddr = (ushort)((oamAddr + 1) & 0x3FF);
                    break;
                }
                case 0x2105: bgMode = val; break;
                case 0x2106: mosaic = val; break;
                case 0x2107: bgSc[0] = val; break;
                case 0x2108: bgSc[1] = val; break;
                case 0x2109: bgSc[2] = val; break;
                case 0x210A: bgSc[3] = val; break;
                case 0x210B: bg12Nba = val; break;
                case 0x210C: bg34Nba = val; break;

                case 0x210D: // BG1HOFS / M7HOFS
                    bgHofs[0] = (ushort)((val << 8) | (bgOfsLatch & ~7) | ((bgHofs[0] >> 8) & 7));
                    bgOfsLatch = val;
                    m7Hofs = (short)((val << 8) | m7OfsLatch);
                    m7OfsLatch = val;
                    break;
                case 0x210E: // BG1VOFS / M7VOFS
                    bgVofs[0] = (ushort)((val << 8) | bgOfsLatch);
                    bgOfsLatch = val;
                    m7Vofs = (short)((val << 8) | m7OfsLatch);
                    m7OfsLatch = val;
                    break;
                case 0x210F: bgHofs[1] = (ushort)((val << 8) | (bgOfsLatch & ~7) | ((bgHofs[1] >> 8) & 7)); bgOfsLatch = val; break;
                case 0x2110: bgVofs[1] = (ushort)((val << 8) | bgOfsLatch); bgOfsLatch = val; break;
                case 0x2111: bgHofs[2] = (ushort)((val << 8) | (bgOfsLatch & ~7) | ((bgHofs[2] >> 8) & 7)); bgOfsLatch = val; break;
                case 0x2112: bgVofs[2] = (ushort)((val << 8) | bgOfsLatch); bgOfsLatch = val; break;
                case 0x2113: bgHofs[3] = (ushort)((val << 8) | (bgOfsLatch & ~7) | ((bgHofs[3] >> 8) & 7)); bgOfsLatch = val; break;
                case 0x2114: bgVofs[3] = (ushort)((val << 8) | bgOfsLatch); bgOfsLatch = val; break;

                case 0x2115: vmain = val; break;
                case 0x2116: vmAdd = (ushort)((vmAdd & 0xFF00) | val); vramReadLatch = vram[TranslateVramAddr(vmAdd) & 0x7FFF]; break;
                case 0x2117: vmAdd = (ushort)((vmAdd & 0x00FF) | (val << 8)); vramReadLatch = vram[TranslateVramAddr(vmAdd) & 0x7FFF]; break;
                case 0x2118: // VMDATAL
                {
                    int idx = TranslateVramAddr(vmAdd) & 0x7FFF;
                    vram[idx] = (ushort)((vram[idx] & 0xFF00) | val);
                    if((vmain & 0x80) == 0) vmAdd += GetVramInc();
                    break;
                }
                case 0x2119: // VMDATAH
                {
                    int idx = TranslateVramAddr(vmAdd) & 0x7FFF;
                    vram[idx] = (ushort)((vram[idx] & 0x00FF) | (val << 8));
                    if((vmain & 0x80) != 0) vmAdd += GetVramInc();
                    break;
                }

                case 0x211A: m7Sel = val; break;
                case 0x211B: m7A = (short)((val << 8) | m7Latch); m7Latch = val; mulResult = m7A * (m7B >> 8); break;
                case 0x211C: m7B = (short)((val << 8) | m7Latch); m7Latch = val; mulResult = m7A * (sbyte)val; break;
                case 0x211D: m7C = (short)((val << 8) | m7Latch); m7Latch = val; break;
                case 0x211E: m7D = (short)((val << 8) | m7Latch); m7Latch = val; break;
                case 0x211F: m7X = (short)((val << 8) | m7Latch); m7Latch = val; break;
                case 0x2120: m7Y = (short)((val << 8) | m7Latch); m7Latch = val; break;

                case 0x2121: cgAdd = val; cgFlip = false; break;
                case 0x2122: // CGDATA
                    if(!cgFlip) { cgLatch = val; cgFlip = true; }
                    else
                    {
                        cgram[cgAdd] = (ushort)(((val & 0x7F) << 8) | cgLatch);
                        UpdatePaletteEntry(cgAdd);
                        cgAdd++;
                        cgFlip = false;
                    }
                    break;

                case 0x212C: tm = val; break;
                case 0x212D: ts = val; break;
                case 0x2130: cgwSel = val; break;
                case 0x2131: cgadsub = val; break;
                case 0x2132:
                {
                    int intensity = val & 0x1F;
                    if((val & 0x20) != 0) coldColor = (ushort)((coldColor & ~0x001F) | intensity);
                    if((val & 0x40) != 0) coldColor = (ushort)((coldColor & ~0x03E0) | (intensity << 5));
                    if((val & 0x80) != 0) coldColor = (ushort)((coldColor & ~0x7C00) | (intensity << 10));
                    break;
                }
            }
        }

        public byte ReadRegister(ushort addr)
        {
            switch(addr)
            {
                case 0x2134: return (byte)(mulResult & 0xFF);
                case 0x2135: return (byte)((mulResult >> 8) & 0xFF);
                case 0x2136: return (byte)((mulResult >> 16) & 0xFF);
                case 0x2137: hLatch = (ushort)CurrentHPos; vLatch = (ushort)CurrentScanline; hLatchFlip = false; vLatchFlip = false; return 0;
                case 0x2138:
                {
                    int a = oamAddr & 0x3FF;
                    byte val = a < 544 ? oam[a] : oam[512 + (a & 0x1F)];
                    oamAddr = (ushort)((oamAddr + 1) & 0x3FF);
                    return val;
                }
                case 0x2139:
                {
                    byte val = (byte)(vramReadLatch & 0xFF);
                    if((vmain & 0x80) == 0)
                    {
                        vramReadLatch = vram[TranslateVramAddr(vmAdd) & 0x7FFF];
                        vmAdd += GetVramInc();
                    }
                    return val;
                }
                case 0x213A:
                {
                    byte val = (byte)((vramReadLatch >> 8) & 0xFF);
                    if((vmain & 0x80) != 0)
                    {
                        vramReadLatch = vram[TranslateVramAddr(vmAdd) & 0x7FFF];
                        vmAdd += GetVramInc();
                    }
                    return val;
                }
                case 0x213B:
                {
                    byte val;
                    if(!cgFlip) { val = (byte)(cgram[cgAdd] & 0xFF); cgFlip = true; }
                    else { val = (byte)((cgram[cgAdd] >> 8) & 0x7F); cgAdd++; cgFlip = false; }
                    return val;
                }
                case 0x213C:
                {
                    byte val = !hLatchFlip ? (byte)(hLatch & 0xFF) : (byte)((hLatch >> 8) & 1);
                    hLatchFlip = !hLatchFlip;
                    return val;
                }
                case 0x213D:
                {
                    byte val = !vLatchFlip ? (byte)(vLatch & 0xFF) : (byte)((vLatch >> 8) & 1);
                    vLatchFlip = !vLatchFlip;
                    return val;
                }
                case 0x213E: return stat77; // PPU1 status (version 1 + range/time over)
                case 0x213F: hLatchFlip = false; vLatchFlip = false; return 0x01; // PPU2 status (NTSC)
                default: return 0;
            }
        }

        // Scratch line buffers to avoid per-scanline allocations
        private readonly byte[] linePrio = new byte[Width];
        private readonly byte[] lineColorIdx = new byte[Width];
        private readonly byte[] lineLayer = new byte[Width]; // 0=BG1,1=BG2,2=BG3,3=BG4,4=OBJ,5=Backdrop
        private readonly byte[] tileRowPx = new byte[8];

        public void RenderScanline(int y)
        {
            if((uint)y >= Height) return;
            if(y == 0) stat77 = 0x01;
            int rowBase = y * Width;

            if((inidisp & 0x80) != 0)
            {
                for(int x = 0; x < Width; x++) FrameBuffer[rowBase + x] = 0xFF000000u;
                return;
            }

            Array.Clear(linePrio, 0, Width);
            Array.Clear(lineColorIdx, 0, Width);
            for(int x = 0; x < Width; x++) lineLayer[x] = 5;

            int mode = bgMode & 0x07;
            if(mode == 7)
            {
                if((tm & 0x01) != 0) RenderMode7Scanline(y);
            }
            else
            {
                // Layer draw order (lowest priority to highest)
                // Mode 0: BG4(2bpp), BG3(2bpp), BG2(2bpp), BG1(2bpp)
                // Mode 1: BG3(2bpp), BG2(4bpp), BG1(4bpp)
                // Mode 3: BG2(4bpp), BG1(8bpp)
                if(mode == 0)
                {
                    if((tm & 0x08) != 0) RenderBgScanline(3, y, 2, 1, 2);
                    if((tm & 0x04) != 0) RenderBgScanline(2, y, 2, 1, 2);
                    if((tm & 0x02) != 0) RenderBgScanline(1, y, 2, 4, 5);
                    if((tm & 0x01) != 0) RenderBgScanline(0, y, 2, 4, 5);
                }
                else if(mode == 1)
                {
                    bool bg3High = (bgMode & 0x08) != 0;
                    if((tm & 0x04) != 0) RenderBgScanline(2, y, 2, 1, bg3High ? 9 : 3);
                    if((tm & 0x02) != 0) RenderBgScanline(1, y, 4, 4, 6);
                    if((tm & 0x01) != 0) RenderBgScanline(0, y, 4, 5, 7);
                }
                else if(mode == 3)
                {
                    if((tm & 0x02) != 0) RenderBgScanline(1, y, 4, 2, 4);
                    if((tm & 0x01) != 0) RenderBgScanline(0, y, 8, 3, 6);
                }
                else
                {
                    if((tm & 0x02) != 0) RenderBgScanline(1, y, 4, 2, 4);
                    if((tm & 0x01) != 0) RenderBgScanline(0, y, 4, 3, 6);
                }
            }

            if((tm & 0x10) != 0) RenderSpritesScanline(y);

            // Apply fixed-color math ($2130/$2131/$2132) when enabled on main screen layer
            if(cgadsub != 0 && (cgwSel & 0x03) == 0x00)
            {
                bool sub = (cgadsub & 0x80) != 0;
                bool half = (cgadsub & 0x40) != 0;
                int bright = inidisp & 0x0F;
                uint coldArgb = ConvertBgr15(coldColor, bright);
                int cr = (int)((coldArgb >> 16) & 0xFF);
                int cg = (int)((coldArgb >> 8) & 0xFF);
                int cb = (int)(coldArgb & 0xFF);

                for(int x = 0; x < Width; x++)
                {
                    uint main = paletteArgb[lineColorIdx[x]];
                    if((cgadsub & (1 << lineLayer[x])) != 0)
                    {
                        int mr = (int)((main >> 16) & 0xFF);
                        int mg = (int)((main >> 8) & 0xFF);
                        int mb = (int)(main & 0xFF);
                        int rr = sub ? (mr - cr) : (mr + cr);
                        int rg = sub ? (mg - cg) : (mg + cg);
                        int rb = sub ? (mb - cb) : (mb + cb);
                        if(half) { rr >>= 1; rg >>= 1; rb >>= 1; }
                        rr = rr < 0 ? 0 : (rr > 255 ? 255 : rr);
                        rg = rg < 0 ? 0 : (rg > 255 ? 255 : rg);
                        rb = rb < 0 ? 0 : (rb > 255 ? 255 : rb);
                        FrameBuffer[rowBase + x] = 0xFF000000u | ((uint)rr << 16) | ((uint)rg << 8) | (uint)rb;
                    }
                    else
                    {
                        FrameBuffer[rowBase + x] = main;
                    }
                }
            }
            else
            {
                for(int x = 0; x < Width; x++)
                {
                    FrameBuffer[rowBase + x] = paletteArgb[lineColorIdx[x]];
                }
            }
        }

        private void DecodeTileRow8(int chrBaseWords, int tileNum, int py, int bpp)
        {
            if(bpp == 2)
            {
                ushort w = vram[(chrBaseWords + tileNum * 8 + py) & 0x7FFF];
                for(int px = 0; px < 8; px++)
                {
                    int sh = 7 - px;
                    tileRowPx[px] = (byte)(((w >> sh) & 1) | (((w >> (sh + 8)) & 1) << 1));
                }
            }
            else if(bpp == 4)
            {
                int a0 = (chrBaseWords + tileNum * 16 + py) & 0x7FFF;
                ushort w0 = vram[a0];
                ushort w1 = vram[(a0 + 8) & 0x7FFF];
                for(int px = 0; px < 8; px++)
                {
                    int sh = 7 - px;
                    tileRowPx[px] = (byte)(((w0 >> sh) & 1)
                                         | (((w0 >> (sh + 8)) & 1) << 1)
                                         | (((w1 >> sh) & 1) << 2)
                                         | (((w1 >> (sh + 8)) & 1) << 3));
                }
            }
            else
            {
                int a0 = (chrBaseWords + tileNum * 32 + py) & 0x7FFF;
                ushort w0 = vram[a0];
                ushort w1 = vram[(a0 + 8) & 0x7FFF];
                ushort w2 = vram[(a0 + 16) & 0x7FFF];
                ushort w3 = vram[(a0 + 24) & 0x7FFF];
                for(int px = 0; px < 8; px++)
                {
                    int sh = 7 - px;
                    tileRowPx[px] = (byte)(((w0 >> sh) & 1)
                                         | (((w0 >> (sh + 8)) & 1) << 1)
                                         | (((w1 >> sh) & 1) << 2)
                                         | (((w1 >> (sh + 8)) & 1) << 3)
                                         | (((w2 >> sh) & 1) << 4)
                                         | (((w2 >> (sh + 8)) & 1) << 5)
                                         | (((w3 >> sh) & 1) << 6)
                                         | (((w3 >> (sh + 8)) & 1) << 7));
                }
            }
        }

        private void RenderBgScanline(int bg, int y, int bpp, int prio0, int prio1)
        {
            int mode = bgMode & 0x07;
            bool tile16 = (bgMode & (0x10 << bg)) != 0;
            int tileSize = tile16 ? 16 : 8;

            int sc = bgSc[bg];
            int mapBaseWords = (sc & 0xFC) << 8; // * 1024 words
            int sizeMode = sc & 3;
            int mapW = (sizeMode & 1) != 0 ? 64 : 32;
            int mapH = (sizeMode & 2) != 0 ? 64 : 32;

            int chrNib = bg == 0 ? (bg12Nba & 0x0F) :
                         bg == 1 ? ((bg12Nba >> 4) & 0x0F) :
                         bg == 2 ? (bg34Nba & 0x0F) : ((bg34Nba >> 4) & 0x0F);
            int chrBaseWords = chrNib << 12; // * 4096 words

            int mosSize = ((mosaic & (1 << bg)) != 0) ? ((mosaic >> 4) + 1) : 1;
            int effY = mosSize > 1 ? (y - (y % mosSize)) : y;

            int hScroll = bgHofs[bg] & 0x3FF;
            int vScroll = bgVofs[bg] & 0x3FF;
            int sy = (effY + vScroll) & (mapH * tileSize - 1);
            int ty = sy / tileSize;
            int fineY = sy & (tileSize - 1);
            int mapMaskX = mapW * tileSize - 1;
            int yMapOff = (ty >= 32 ? (sizeMode == 3 ? 2048 : 1024) : 0) + ((ty & 31) << 5);

            int x = 0;
            while(x < Width)
            {
                int sx = (x + hScroll) & mapMaskX;
                int tx = sx / tileSize;
                int fineXStart = sx & (tileSize - 1);
                int run = Math.Min(Width - x, tileSize - fineXStart);

                int screenOffset = (tx >= 32 ? 1024 : 0) + yMapOff;
                int mapAddr = (mapBaseWords + screenOffset + (tx & 31)) & 0x7FFF;
                ushort entry = vram[mapAddr];

                int tileNum = entry & 0x3FF;
                int palNum = (entry >> 10) & 7;
                int prio = ((entry & 0x2000) != 0) ? prio1 : prio0;
                bool flipX = (entry & 0x4000) != 0;
                bool flipY = (entry & 0x8000) != 0;
                int py = flipY ? (tileSize - 1 - fineY) : fineY;
                int palBase = bpp == 8 ? 0 : (bpp == 4 ? (palNum << 4) : ((mode == 0 ? (bg << 5) : 0) + (palNum << 2)));

                if(!tile16)
                {
                    DecodeTileRow8(chrBaseWords, tileNum, py & 7, bpp);
                    for(int k = 0; k < run; k++, x++)
                    {
                        if(prio <= linePrio[x]) continue;
                        int fineX = fineXStart + k;
                        if(mosSize > 1) fineX -= (x % mosSize) < fineX ? (x % mosSize) : 0;
                        int px = flipX ? (7 - fineX) : fineX;
                        byte colorIdx = tileRowPx[px & 7];
                        if(colorIdx == 0) continue;
                        lineColorIdx[x] = (byte)((palBase + colorIdx) & 0xFF);
                        linePrio[x] = (byte)prio;
                        lineLayer[x] = (byte)bg;
                    }
                }
                else
                {
                    for(int k = 0; k < run; k++, x++)
                    {
                        if(prio <= linePrio[x]) continue;
                        int fineX = fineXStart + k;
                        int px = flipX ? (tileSize - 1 - fineX) : fineX;
                        int curPy = py;
                        int actualTile = tileNum;
                        if(px >= 8) { actualTile += 1; px &= 7; }
                        if(curPy >= 8) { actualTile += 16; curPy &= 7; }
                        int colorIdx = SampleTilePixel(chrBaseWords, actualTile, px, curPy & 7, bpp);
                        if(colorIdx == 0) continue;
                        lineColorIdx[x] = (byte)((palBase + colorIdx) & 0xFF);
                        linePrio[x] = (byte)prio;
                        lineLayer[x] = (byte)bg;
                    }
                }
            }
        }

        private int SampleTilePixel(int chrBaseWords, int tileNum, int px, int py, int bpp)
        {
            int shift = 7 - px;
            if(bpp == 2)
            {
                int addr = (chrBaseWords + tileNum * 8 + py) & 0x7FFF;
                ushort w = vram[addr];
                return ((w >> shift) & 1) | (((w >> (shift + 8)) & 1) << 1);
            }
            else if(bpp == 4)
            {
                int addr0 = (chrBaseWords + tileNum * 16 + py) & 0x7FFF;
                int addr1 = (addr0 + 8) & 0x7FFF;
                ushort w0 = vram[addr0];
                ushort w1 = vram[addr1];
                return ((w0 >> shift) & 1)
                     | (((w0 >> (shift + 8)) & 1) << 1)
                     | (((w1 >> shift) & 1) << 2)
                     | (((w1 >> (shift + 8)) & 1) << 3);
            }
            else // 8bpp
            {
                int addr0 = (chrBaseWords + tileNum * 32 + py) & 0x7FFF;
                int addr1 = (addr0 + 8) & 0x7FFF;
                int addr2 = (addr0 + 16) & 0x7FFF;
                int addr3 = (addr0 + 24) & 0x7FFF;
                ushort w0 = vram[addr0];
                ushort w1 = vram[addr1];
                ushort w2 = vram[addr2];
                ushort w3 = vram[addr3];
                return ((w0 >> shift) & 1)
                     | (((w0 >> (shift + 8)) & 1) << 1)
                     | (((w1 >> shift) & 1) << 2)
                     | (((w1 >> (shift + 8)) & 1) << 3)
                     | (((w2 >> shift) & 1) << 4)
                     | (((w2 >> (shift + 8)) & 1) << 5)
                     | (((w3 >> shift) & 1) << 6)
                     | (((w3 >> (shift + 8)) & 1) << 7);
            }
        }

        private void RenderMode7Scanline(int y)
        {
            int sy = (m7Sel & 0x02) != 0 ? (255 - y) : y;
            int orgX = m7Hofs - m7X;
            int orgY = m7Vofs - m7Y;
            // Sign extend 13-bit offsets
            if((orgX & 0x1000) != 0) orgX |= ~0x1FFF; else orgX &= 0x1FFF;
            if((orgY & 0x1000) != 0) orgY |= ~0x1FFF; else orgY &= 0x1FFF;

            int baseX = ((m7A * orgX) & ~63) + ((m7B * orgY) & ~63) + ((m7B * sy) & ~63) + (m7X << 8);
            int baseY = ((m7C * orgX) & ~63) + ((m7D * orgY) & ~63) + ((m7D * sy) & ~63) + (m7Y << 8);

            for(int x = 0; x < Width; x++)
            {
                int sx = (m7Sel & 0x01) != 0 ? (255 - x) : x;
                int vramX = (baseX + m7A * sx) >> 8;
                int vramY = (baseY + m7C * sx) >> 8;

                if((m7Sel & 0x80) != 0 && ((uint)vramX >= 1024 || (uint)vramY >= 1024))
                {
                    if((m7Sel & 0x40) != 0)
                    {
                        byte c = (byte)(vram[((vramY & 7) << 3) + (vramX & 7)] >> 8);
                        if(c != 0) { lineColorIdx[x] = c; linePrio[x] = 3; }
                    }
                    continue;
                }

                vramX &= 1023;
                vramY &= 1023;
                int tileIdx = vram[((vramY >> 3) << 7) + (vramX >> 3)] & 0xFF;
                byte px = (byte)(vram[(tileIdx << 6) + ((vramY & 7) << 3) + (vramX & 7)] >> 8);
                if(px != 0)
                {
                    lineColorIdx[x] = px;
                    linePrio[x] = 3;
                }
            }
        }

        private void RenderSpritesScanline(int y)
        {
            int sizeSelect = (obsel >> 5) & 7;
            int smallW, largeW;
            switch(sizeSelect)
            {
                case 0: smallW = 8; largeW = 16; break;
                case 1: smallW = 8; largeW = 32; break;
                case 2: smallW = 8; largeW = 64; break;
                case 3: smallW = 16; largeW = 32; break;
                case 4: smallW = 16; largeW = 64; break;
                case 5: smallW = 32; largeW = 64; break;
                default: smallW = 16; largeW = 32; break;
            }
            int nameBaseWords = (obsel & 7) << 13;
            int nameSel = ((obsel >> 3) & 3) << 12;

            int sprCount = 0;
            int tileCount = 0;
            for(int i = 127; i >= 0; i--)
            {
                int o = i * 4;
                byte hiBits = (byte)((oam[512 + (i >> 2)] >> ((i & 3) * 2)) & 3);
                bool large = (hiBits & 2) != 0;
                int sz = large ? largeW : smallW;

                int sprY = oam[o + 1];
                int dy = (y - sprY) & 0xFF;
                if(dy >= sz) continue;

                int sprX = oam[o] | ((hiBits & 1) << 8);
                if((sprX & 0x100) != 0) sprX -= 512;
                if(sprX >= Width || sprX + sz <= 0) continue;

                if(++sprCount > 32) { stat77 |= 0x40; break; }
                tileCount += sz >> 3;
                if(tileCount > 34) { stat77 |= 0x80; break; }

                byte attr = oam[o + 3];
                int tile = oam[o + 2] | ((attr & 1) << 8);
                int pal = 8 + ((attr >> 1) & 7);
                int prio = 2 + 2 * ((attr >> 4) & 3);
                bool flipX = (attr & 0x40) != 0;
                bool flipY = (attr & 0x80) != 0;

                int py = flipY ? (sz - 1 - dy) : dy;
                int baseTable = (tile >= 256) ? (nameBaseWords + 0x1000 + nameSel) : nameBaseWords;

                for(int dx = 0; dx < sz; dx++)
                {
                    int sx = sprX + dx;
                    if((uint)sx >= Width) continue;
                    if(prio <= linePrio[sx]) continue;

                    int px = flipX ? (sz - 1 - dx) : dx;
                    int tx = (tile & 0x0F) + (px >> 3);
                    int ty = ((tile >> 4) & 0x0F) + (py >> 3);
                    int subTile = ((ty & 0x0F) << 4) | (tx & 0x0F);

                    int colorIdx = SampleTilePixel(baseTable, subTile, px & 7, py & 7, 4);
                    if(colorIdx != 0)
                    {
                        lineColorIdx[sx] = (byte)((pal << 4) | colorIdx);
                        linePrio[sx] = (byte)prio;
                        lineLayer[sx] = 4;
                    }
                }
            }
        }
    }
}
