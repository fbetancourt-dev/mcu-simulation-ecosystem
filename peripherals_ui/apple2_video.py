"""Standalone Apple II Video Renderer (Text 40x24, Lo-Res 40x48, Hi-Res 280x192)."""

from PySide6.QtCore import Qt
from PySide6.QtGui import QColor, QFont, QImage, QPainter
from PySide6.QtWidgets import QWidget


# Authentic 16-color Apple II Lo-Res palette
APPLE2_LORES_PALETTE = [
    QColor(0x00, 0x00, 0x00),  # 0 Black
    QColor(0xDD, 0x00, 0x33),  # 1 Magenta / Deep Red
    QColor(0x00, 0x00, 0x99),  # 2 Dark Blue
    QColor(0xDD, 0x22, 0xDD),  # 3 Purple
    QColor(0x00, 0x77, 0x22),  # 4 Dark Green
    QColor(0x55, 0x55, 0x55),  # 5 Dark Gray
    QColor(0x22, 0x22, 0xFF),  # 6 Medium Blue
    QColor(0x66, 0xAA, 0xFF),  # 7 Light Blue
    QColor(0x88, 0x55, 0x00),  # 8 Brown
    QColor(0xFF, 0x66, 0x00),  # 9 Orange
    QColor(0xAA, 0xAA, 0xAA),  # 10 Light Gray
    QColor(0xFF, 0x99, 0x88),  # 11 Pink
    QColor(0x11, 0xDD, 0x00),  # 12 Light Green
    QColor(0xFF, 0xFF, 0x00),  # 13 Yellow
    QColor(0x44, 0xFF, 0x99),  # 14 Aquamarine
    QColor(0xFF, 0xFF, 0xFF),  # 15 White
]


def apple2_text_row_offset(row: int) -> int:
    """Compute Apple II interleaved text/Lo-Res row offset inside a 1 KB page."""
    return ((row & 0x07) << 7) + ((row >> 3) * 40)


def apple2_hires_line_offset(y: int) -> int:
    """Compute Apple II interleaved Hi-Res scanline offset (0..191) inside an 8 KB page."""
    section = y // 64
    row_in_sec = (y % 64) // 8
    sub_line = y % 8
    return (sub_line << 10) + (row_in_sec << 7) + (section * 40)


class Apple2VideoModule(QWidget):
    """Renders Apple II Text, Lo-Res, Mixed, and Hi-Res pages from a 64 KB RAM view."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self._ram = bytes(65536)
        self.text_mode = True
        self.mixed_mode = False
        self.page2 = False
        self.hires_mode = False
        self.setMinimumSize(560, 384)
        self.setFocusPolicy(Qt.NoFocus)

    def update_state(
        self,
        ram: bytes,
        text_mode: bool = True,
        mixed_mode: bool = False,
        page2: bool = False,
        hires_mode: bool = False,
    ):
        self._ram = ram
        self.text_mode = text_mode
        self.mixed_mode = mixed_mode
        self.page2 = page2
        self.hires_mode = hires_mode
        self.update()

    def _draw_text_rows(self, painter: QPainter, start_row: int, end_row: int):
        base = 0x0800 if self.page2 else 0x0400
        cell_w = self.width() / 40.0
        cell_h = self.height() / 24.0
        font = QFont("DejaVu Sans Mono", max(9, int(cell_h * 0.78)), QFont.Bold)
        painter.setFont(font)

        for row in range(start_row, end_row):
            row_off = base + apple2_text_row_offset(row)
            y_top = int(row * cell_h)
            y_txt = int((row + 0.80) * cell_h)
            for col in range(40):
                b = self._ram[row_off + col]
                ch_code = b & 0x3F
                if ch_code < 0x20:
                    ch_code += 0x40
                ch = chr(ch_code)
                inverse = (b & 0xC0) == 0x00
                x = int(col * cell_w)
                if inverse:
                    painter.fillRect(x, y_top, int(cell_w) + 1, int(cell_h) + 1, QColor("#33FF66"))
                    painter.setPen(QColor("#08120A"))
                else:
                    painter.setPen(QColor("#33FF66"))
                painter.drawText(x, y_txt, ch)

    def _draw_lores(self, painter: QPainter, end_row: int):
        base = 0x0800 if self.page2 else 0x0400
        cell_w = self.width() / 40.0
        half_h = self.height() / 48.0
        for row in range(end_row):
            row_off = base + apple2_text_row_offset(row)
            for col in range(40):
                b = self._ram[row_off + col]
                top_c = APPLE2_LORES_PALETTE[b & 0x0F]
                bot_c = APPLE2_LORES_PALETTE[(b >> 4) & 0x0F]
                x = int(col * cell_w)
                w = int(cell_w) + 1
                painter.fillRect(x, int((row * 2) * half_h), w, int(half_h) + 1, top_c)
                painter.fillRect(x, int((row * 2 + 1) * half_h), w, int(half_h) + 1, bot_c)

    def _draw_hires(self, painter: QPainter, max_y: int):
        base = 0x4000 if self.page2 else 0x2000
        img = QImage(280, 192, QImage.Format_RGB32)
        img.fill(QColor(0, 0, 0))
        fg = QColor("#33FF66").rgb()
        for y in range(max_y):
            off = base + apple2_hires_line_offset(y)
            for byte_idx in range(40):
                val = self._ram[off + byte_idx]
                x0 = byte_idx * 7
                for bit in range(7):
                    if (val >> bit) & 1:
                        img.setPixel(x0 + bit, y, fg)
        painter.drawImage(self.rect(), img)

    def paintEvent(self, event):
        painter = QPainter(self)
        painter.fillRect(self.rect(), QColor("#050806"))
        if self.text_mode:
            self._draw_text_rows(painter, 0, 24)
        elif self.hires_mode:
            self._draw_hires(painter, 160 if self.mixed_mode else 192)
            if self.mixed_mode:
                self._draw_text_rows(painter, 20, 24)
        else:
            self._draw_lores(painter, 20 if self.mixed_mode else 24)
            if self.mixed_mode:
                self._draw_text_rows(painter, 20, 24)
