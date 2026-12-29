"""Standalone 40x24 Composite CRT Display module (CPU-agnostic)."""

from PySide6.QtCore import Qt, QTimer, Signal, Slot
from PySide6.QtGui import QColor, QFont, QPainter
from PySide6.QtWidgets import QFrame, QVBoxLayout, QWidget


class CompositeDisplay40x24(QWidget):
    """40-column x 24-row character display with auto-scroll and BEL detection."""

    bell_triggered = Signal()

    COLS = 40
    ROWS = 24

    def __init__(self, phosphor_color: str = "#33FF66", parent=None):
        super().__init__(parent)
        self.phosphor = QColor(phosphor_color)
        self.bg_color = QColor("#08120A")
        self.grid = [[" "] * self.COLS for _ in range(self.ROWS)]
        self.cursor_x = 0
        self.cursor_y = 0
        self.cursor_visible = True
        self.last_was_cr = False

        self.setMinimumSize(640, 420)
        self.setFocusPolicy(Qt.NoFocus)

        self._blink_timer = QTimer(self)
        self._blink_timer.timeout.connect(self._toggle_cursor)
        self._blink_timer.start(500)

    def _toggle_cursor(self):
        self.cursor_visible = not self.cursor_visible
        self.update()

    @Slot()
    def clear_screen(self):
        self.grid = [[" "] * self.COLS for _ in range(self.ROWS)]
        self.cursor_x = 0
        self.cursor_y = 0
        self.last_was_cr = False
        self.update()

    def _newline(self):
        self.cursor_x = 0
        self.cursor_y += 1
        if self.cursor_y >= self.ROWS:
            self.grid.pop(0)
            self.grid.append([" "] * self.COLS)
            self.cursor_y = self.ROWS - 1

    def _put_char(self, ch: int):
        ch &= 0x7F
        if ch == 0x07:  # BEL
            self.bell_triggered.emit()
            return
        if ch == 0x0C:  # Form Feed / Clear
            self.clear_screen()
            return
        if ch == 0x0D:  # CR
            self.last_was_cr = True
            self._newline()
            return
        if ch == 0x0A:  # LF
            if self.last_was_cr:
                self.last_was_cr = False
                return
            self._newline()
            return
        self.last_was_cr = False

        if ch == 0x08 or ch == 0x7F:
            if self.cursor_x > 0:
                self.cursor_x -= 1
                self.grid[self.cursor_y][self.cursor_x] = " "
            return

        if 0x20 <= ch < 0x7F:
            self.grid[self.cursor_y][self.cursor_x] = chr(ch)
            self.cursor_x += 1
            if self.cursor_x >= self.COLS:
                self._newline()

    @Slot(bytes)
    def feed_bytes(self, data: bytes):
        for b in data:
            self._put_char(b)
        self.update()

    def paintEvent(self, event):
        painter = QPainter(self)
        painter.fillRect(self.rect(), self.bg_color)

        margin_x = 18
        margin_y = 14
        usable_w = max(1, self.width() - 2 * margin_x)
        usable_h = max(1, self.height() - 2 * margin_y)
        cell_w = usable_w / self.COLS
        cell_h = usable_h / self.ROWS

        font_px = max(10, int(min(cell_h * 0.78, cell_w * 1.45)))
        font = QFont("DejaVu Sans Mono", font_px, QFont.Bold)
        font.setStyleHint(QFont.Monospace)
        painter.setFont(font)

        # Subtle CRT bezel border
        painter.setPen(QColor("#1B3B22"))
        painter.drawRect(2, 2, self.width() - 5, self.height() - 5)

        painter.setPen(self.phosphor)
        for row in range(self.ROWS):
            y = int(margin_y + (row + 0.80) * cell_h)
            line = "".join(self.grid[row])
            for col, ch in enumerate(line):
                if ch != " ":
                    x = int(margin_x + col * cell_w)
                    painter.drawText(x, y, ch)

        if self.cursor_visible:
            cx = int(margin_x + self.cursor_x * cell_w)
            cy = int(margin_y + self.cursor_y * cell_h + 2)
            painter.fillRect(cx, cy, max(6, int(cell_w - 2)), max(10, int(cell_h - 3)), self.phosphor)
            painter.setPen(self.bg_color)
            painter.drawText(cx, int(margin_y + (self.cursor_y + 0.80) * cell_h), "@")
