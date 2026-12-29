"""Standalone Commodore 64 VIC-II Video Renderer (NumPy-accelerated, Text/Charset/Bitmap/Raster Splits)."""

from pathlib import Path
import numpy as np
from PySide6.QtCore import QRect, Qt
from PySide6.QtGui import QColor, QImage, QPainter
from PySide6.QtWidgets import QWidget


# Authentic Pepto/Colodore 16-color Commodore 64 VIC-II palette
C64_PALETTE = [
    QColor(0x00, 0x00, 0x00),  # 0 Black
    QColor(0xFF, 0xFF, 0xFF),  # 1 White
    QColor(0x81, 0x33, 0x38),  # 2 Red
    QColor(0x75, 0xCE, 0xC8),  # 3 Cyan
    QColor(0x8E, 0x3C, 0x97),  # 4 Purple
    QColor(0x56, 0xAC, 0x4D),  # 5 Green
    QColor(0x2E, 0x2C, 0x9B),  # 6 Blue
    QColor(0xED, 0xF1, 0x71),  # 7 Yellow
    QColor(0x8E, 0x50, 0x29),  # 8 Orange
    QColor(0x55, 0x38, 0x00),  # 9 Brown
    QColor(0xC4, 0x6C, 0x71),  # 10 Light Red
    QColor(0x4A, 0x4A, 0x4A),  # 11 Dark Gray
    QColor(0x7B, 0x7B, 0x7B),  # 12 Medium Gray
    QColor(0xA9, 0xFF, 0x9F),  # 13 Light Green
    QColor(0x70, 0x6D, 0xEB),  # 14 Light Blue
    QColor(0xB2, 0xB2, 0xB2),  # 15 Light Gray
]
C64_RGB_U32 = np.array([c.rgb() for c in C64_PALETTE], dtype=np.uint32)

# Precomputed LUTs: 256 byte values -> 8 hires bits (bool) or 4x2 multicolor pairs (0..3)
_BYTES = np.arange(256, dtype=np.uint8)
_BIT_UNPACK = np.unpackbits(_BYTES[:, None], axis=1).astype(bool)
_MC_UNPACK = np.repeat(
    np.stack([(_BYTES >> 6) & 3, (_BYTES >> 4) & 3, (_BYTES >> 2) & 3, _BYTES & 3], axis=1),
    2,
    axis=1,
)
_COL_IDX = np.arange(40)[:, None, None]
_GLYPH_OFFS = np.arange(8, dtype=np.int32)[None, :]


class C64VideoModule(QWidget):
    """Renders 320x200 VIC-II screen + border supporting Text, Custom Charset, Bitmap, and Raster Splits."""

    def __init__(self, chargen_path: str | Path, parent=None):
        super().__init__(parent)
        self._chargen = Path(chargen_path).read_bytes()
        self._chargen_np = np.frombuffer(self._chargen, dtype=np.uint8)
        self._screen = bytes([0x20] * 1000)
        self._color = bytes([14] * 1000)
        self._gfx = self._chargen[:8000]
        self._border = 14
        self._bg = 6
        self._bg1 = 0
        self._bg2 = 0
        self._vic_bank = 0
        self._d011 = 0x1B
        self._d016 = 0xC8
        self._d018 = 0x14
        self._row_modes = b""
        self._sprites = b""
        self._fb = np.zeros((200, 320), dtype=np.uint32)
        self._dirty = True
        self.setMinimumSize(640, 440)
        self.setFocusPolicy(Qt.NoFocus)

    def update_state(
        self,
        screen_ram: bytes,
        color_ram: bytes,
        border_color: int,
        bg_color: int,
        d018: int = 0x14,
        d011: int = 0x1B,
        d016: int = 0xC8,
        gfx_ram: bytes = b"",
        bg1: int = 0,
        bg2_bank: int = 0,
        row_modes: bytes = b"",
        sprites: bytes = b"",
    ):
        scr = screen_ram[:1000] if len(screen_ram) >= 1000 else self._screen
        col = color_ram[:1000] if len(color_ram) >= 1000 else self._color
        bdr = border_color & 0x0F
        bg = bg_color & 0x0F
        bg1 = bg1 & 0x0F
        bg2 = bg2_bank & 0x0F
        vbank = (bg2_bank >> 4) & 0x03
        gfx = gfx_ram[:8000] if len(gfx_ram) >= 8000 else self._gfx
        rmodes = row_modes[:800] if len(row_modes) >= 800 else b""
        spr = sprites[:544] if len(sprites) >= 544 else b""

        if (
            scr == self._screen
            and col == self._color
            and bdr == self._border
            and bg == self._bg
            and bg1 == self._bg1
            and bg2 == self._bg2
            and vbank == self._vic_bank
            and d011 == self._d011
            and d016 == self._d016
            and d018 == self._d018
            and gfx == self._gfx
            and rmodes == self._row_modes
            and spr == self._sprites
        ):
            return
        self._screen = scr
        self._color = col
        self._border = bdr
        self._bg = bg
        self._bg1 = bg1
        self._bg2 = bg2
        self._vic_bank = vbank
        self._d011 = d011
        self._d016 = d016
        self._d018 = d018
        self._gfx = gfx
        self._row_modes = rmodes
        self._sprites = spr
        self._dirty = True
        self.update()

    def _rebuild_framebuffer(self):
        scr_arr = np.frombuffer(self._screen, dtype=np.uint8).reshape(25, 40)
        col_arr = (np.frombuffer(self._color, dtype=np.uint8) & 0x0F).reshape(25, 40)
        gfx_arr = np.frombuffer(self._gfx, dtype=np.uint8)
        rm = self._row_modes
        has_lines = len(rm) >= 800
        bg1_rgb = C64_RGB_U32[self._bg1]
        bg2_rgb = C64_RGB_U32[self._bg2]
        fb = self._fb

        for y in range(200):
            row = y >> 3
            py = y & 7
            r_d011 = rm[y] if has_lines else self._d011
            r_d016 = rm[200 + y] if has_lines else self._d016
            r_d018 = rm[400 + y] if has_lines else self._d018
            r_bg = (rm[600 + y] & 0x0F) if has_lines else self._bg
            bg_rgb = C64_RGB_U32[r_bg]

            bitmap_mode = (r_d011 & 0x20) != 0
            den = (r_d011 & 0x10) != 0
            if not den:
                fb[y, :] = C64_RGB_U32[self._border]
                continue
            mcm = (r_d016 & 0x10) != 0
            ch_sel = (r_d018 >> 1) & 0x07
            use_rom = (not bitmap_mode) and (self._vic_bank in (0, 2)) and (ch_sel in (2, 3))
            rom_off = 0 if ch_sel == 2 else 2048

            scr_row = scr_arr[row]
            col_row = col_arr[row]

            if bitmap_mode and len(gfx_arr) >= 8000:
                cells = gfx_arr[row * 320 + py : (row + 1) * 320 : 8]  # 40 bytes for this scanline
                if mcm:
                    pal = np.empty((40, 4), dtype=np.uint32)
                    pal[:, 0] = bg_rgb
                    pal[:, 1] = C64_RGB_U32[(scr_row >> 4) & 0x0F]
                    pal[:, 2] = C64_RGB_U32[scr_row & 0x0F]
                    pal[:, 3] = C64_RGB_U32[col_row]
                    line_px = pal[np.arange(40)[:, None], _MC_UNPACK[cells]].reshape(320)
                else:
                    fg = C64_RGB_U32[(scr_row >> 4) & 0x0F][:, None]
                    cbg = C64_RGB_U32[scr_row & 0x0F][:, None]
                    line_px = np.where(_BIT_UNPACK[cells], fg, cbg).reshape(320)
            else:
                src = self._chargen_np[rom_off:] if use_rom else gfx_arr
                idx = np.clip(scr_row.astype(np.int32) * 8 + py, 0, max(0, len(src) - 1))
                glyphs = src[idx]
                if mcm and np.any(col_row & 0x08):
                    pal = np.empty((40, 4), dtype=np.uint32)
                    pal[:, 0] = bg_rgb
                    pal[:, 1] = bg1_rgb
                    pal[:, 2] = bg2_rgb
                    pal[:, 3] = C64_RGB_U32[col_row & 0x07]
                    mc_line = pal[np.arange(40)[:, None], _MC_UNPACK[glyphs]]
                    hi_line = np.where(_BIT_UNPACK[glyphs], C64_RGB_U32[col_row][:, None], bg_rgb)
                    line_px = np.where((col_row & 0x08)[:, None] != 0, mc_line, hi_line).reshape(320)
                else:
                    line_px = np.where(_BIT_UNPACK[glyphs], C64_RGB_U32[col_row][:, None], bg_rgb).reshape(320)

            fb[y, :] = line_px

        # Render 8 VIC-II hardware sprites (sprite 0 has highest priority over sprite 7)
        if len(self._sprites) >= 544 and self._sprites[17] != 0:
            sp = self._sprites
            en = sp[17]
            y_exp = sp[18]
            mc_reg = sp[20]
            x_exp = sp[21]
            mc0 = C64_RGB_U32[sp[22] & 0x0F]
            mc1 = C64_RGB_U32[sp[23] & 0x0F]
            x_msb = sp[16]
            for s in range(7, -1, -1):
                if not (en & (1 << s)):
                    continue
                sx = (sp[s * 2] | (((x_msb >> s) & 1) << 8)) - 24
                sy = sp[s * 2 + 1] - 50
                scol = C64_RGB_U32[sp[24 + s] & 0x0F]
                sdata = np.frombuffer(sp, dtype=np.uint8, count=63, offset=32 + s * 64).reshape(21, 3)
                if mc_reg & (1 << s):
                    bits = _MC_UNPACK[sdata].reshape(21, 24)
                    pal = np.array([0, mc0, scol, mc1], dtype=np.uint32)
                    spr_img = pal[bits]
                    mask = bits != 0
                else:
                    mask = _BIT_UNPACK[sdata].reshape(21, 24)
                    spr_img = np.full((21, 24), scol, dtype=np.uint32)
                if x_exp & (1 << s):
                    spr_img = np.repeat(spr_img, 2, axis=1)
                    mask = np.repeat(mask, 2, axis=1)
                if y_exp & (1 << s):
                    spr_img = np.repeat(spr_img, 2, axis=0)
                    mask = np.repeat(mask, 2, axis=0)
                sh, sw = spr_img.shape
                dx0, dx1 = max(0, sx), min(320, sx + sw)
                dy0, dy1 = max(0, sy), min(200, sy + sh)
                if dx0 < dx1 and dy0 < dy1:
                    sub_m = mask[dy0 - sy : dy1 - sy, dx0 - sx : dx1 - sx]
                    sub_i = spr_img[dy0 - sy : dy1 - sy, dx0 - sx : dx1 - sx]
                    fb_slice = fb[dy0:dy1, dx0:dx1]
                    fb_slice[sub_m] = sub_i[sub_m]

        self._dirty = False

    def paintEvent(self, event):
        if self._dirty:
            self._rebuild_framebuffer()
        painter = QPainter(self)
        painter.setRenderHint(QPainter.SmoothPixmapTransform, False)
        painter.fillRect(self.rect(), C64_PALETTE[self._border])

        img = QImage(self._fb.data, 320, 200, 320 * 4, QImage.Format_RGB32)
        margin = max(16, int(min(self.width(), self.height()) * 0.06))
        avail_w = max(320, self.width() - 2 * margin)
        avail_h = max(200, self.height() - 2 * margin)
        if avail_w / avail_h > 4.0 / 3.0:
            draw_h = avail_h
            draw_w = int(draw_h * 4.0 / 3.0)
        else:
            draw_w = avail_w
            draw_h = int(draw_w * 3.0 / 4.0)
        x0 = (self.width() - draw_w) // 2
        y0 = (self.height() - draw_h) // 2
        painter.drawImage(QRect(x0, y0, draw_w, draw_h), img)
