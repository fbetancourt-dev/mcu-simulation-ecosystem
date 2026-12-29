"""Standalone Sega Mega Drive / Genesis 3D Control Pad UI + physical host keyboard mapper."""

from PySide6.QtCore import QPointF, QRectF, QSize, Qt, Signal
from PySide6.QtGui import (
    QBrush,
    QColor,
    QFont,
    QKeyEvent,
    QLinearGradient,
    QPainter,
    QPainterPath,
    QPen,
)
from PySide6.QtWidgets import (
    QFrame,
    QGridLayout,
    QHBoxLayout,
    QLabel,
    QPushButton,
    QSizePolicy,
    QVBoxLayout,
    QWidget,
)


class _PadButton(QPushButton):
    """Sculpted 3D Sega Genesis / Mega Drive button with press-travel animation."""

    def __init__(self, label: str, bit_mask: int, accent: str = "#EF4444", small: bool = False, parent=None):
        super().__init__(label, parent)
        self.label_text = label
        self.bit_mask = bit_mask
        self.accent = accent
        self.small = small
        self._host_pressed = False
        self.setFocusPolicy(Qt.NoFocus)
        self.setCursor(Qt.PointingHandCursor)
        sz = 34 if small else 42
        self.setFixedSize(sz + (18 if label in ("START", "MODE") else 0), 26 if label in ("START", "MODE") else sz)

    def setHostPressed(self, pressed: bool):
        if self._host_pressed != pressed:
            self._host_pressed = pressed
            self.update()

    def paintEvent(self, _event):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing, True)
        w, h = self.width(), self.height()
        pressed = self.isDown() or self._host_pressed
        dy = 2.4 if pressed else 0.0

        is_pill = self.label_text in ("START", "MODE")
        if is_pill:
            base = QRectF(1, 2, w - 2, h - 4)
            p.setPen(QPen(QColor("#0A0B0D"), 1.2))
            p.setBrush(QColor("#111317"))
            p.drawRoundedRect(base, 8, 8)
            cap = QRectF(2.5, 2.5 + dy, w - 5, h - 7 - dy * 0.4)
            grad = QLinearGradient(cap.topLeft(), cap.bottomLeft())
            grad.setColorAt(0.0, QColor("#3A3F47" if not pressed else "#1E293B"))
            grad.setColorAt(1.0, QColor("#22262C" if not pressed else "#111827"))
            p.setPen(QPen(QColor("#60A5FA" if pressed else "#525866"), 1.0))
            p.setBrush(QBrush(grad))
            p.drawRoundedRect(cap, 6, 6)
            p.setPen(QColor("#F8FAFC" if pressed else "#CBD5E1"))
            p.setFont(QFont("DejaVu Sans", 7, QFont.Bold))
            p.drawText(cap, Qt.AlignCenter, self.label_text)
            return

        # Circular Genesis A/B/C/X/Y/Z button
        p.setPen(QPen(QColor("#090A0C"), 1.4))
        p.setBrush(QColor("#101216"))
        p.drawEllipse(QRectF(1.5, 1.5, w - 3, h - 3))

        cap = QRectF(3.0, 2.5 + dy, w - 6.0, h - 7.5 - dy * 0.3)
        grad = QLinearGradient(cap.topLeft(), cap.bottomLeft())
        if pressed:
            grad.setColorAt(0.0, QColor("#1E293B"))
            grad.setColorAt(1.0, QColor("#0F172A"))
        else:
            grad.setColorAt(0.0, QColor("#373C44" if not self.small else "#474D57"))
            grad.setColorAt(1.0, QColor("#1D2026" if not self.small else "#2B2F36"))
        p.setPen(QPen(QColor(self.accent if pressed else "#5B6270"), 1.4 if pressed else 0.9))
        p.setBrush(QBrush(grad))
        p.drawEllipse(cap)

        p.setPen(QColor("#FFFFFF" if pressed else self.accent))
        p.setFont(QFont("DejaVu Sans", 9 if self.small else 11, QFont.Bold))
        p.drawText(cap, Qt.AlignCenter, self.label_text)


class _DPadWidget(QWidget):
    """Sculpted 8-way Sega Mega Drive D-Pad with live directional press highlighting."""

    dir_changed = Signal(int, bool)  # bit_idx (0=UP,1=DOWN,2=LEFT,3=RIGHT), pressed

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFixedSize(108, 108)
        self.setCursor(Qt.PointingHandCursor)
        self._active_bits = 0

    def setActiveBits(self, mask: int):
        new_bits = mask & 0x0F
        if new_bits != self._active_bits:
            self._active_bits = new_bits
            self.update()

    def _hit_dir(self, pos: QPointF) -> int:
        cx, cy = self.width() / 2.0, self.height() / 2.0
        dx, dy = pos.x() - cx, pos.y() - cy
        if abs(dx) < 12 and abs(dy) < 12:
            return -1
        if abs(dy) >= abs(dx):
            return 0 if dy < 0 else 1  # UP=0, DOWN=1
        return 2 if dx < 0 else 3      # LEFT=2, RIGHT=3

    def mousePressEvent(self, event):
        b = self._hit_dir(event.position())
        if b >= 0:
            self._active_bits |= (1 << b)
            self.dir_changed.emit(b, True)
            self.update()

    def mouseReleaseEvent(self, event):
        for b in range(4):
            if self._active_bits & (1 << b):
                self.dir_changed.emit(b, False)
        self._active_bits = 0
        self.update()

    def paintEvent(self, _event):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing, True)
        w, h = self.width(), self.height()
        cx, cy = w / 2.0, h / 2.0

        # Circular D-pad recess dish
        p.setPen(QPen(QColor("#0B0C0E"), 1.5))
        p.setBrush(QColor("#14161A"))
        p.drawEllipse(QRectF(4, 4, w - 8, h - 8))

        # Cross body
        arm = 28.0
        half_t = 14.5
        cross = QPainterPath()
        cross.addRoundedRect(QRectF(cx - half_t, cy - half_t - arm, half_t * 2, (half_t + arm) * 2), 5, 5)
        cross.addRoundedRect(QRectF(cx - half_t - arm, cy - half_t, (half_t + arm) * 2, half_t * 2), 5, 5)
        cross = cross.simplified()

        grad = QLinearGradient(0, 8, 0, h - 8)
        grad.setColorAt(0.0, QColor("#3B4048"))
        grad.setColorAt(1.0, QColor("#20242A"))
        p.setPen(QPen(QColor("#525866"), 1.0))
        p.setBrush(QBrush(grad))
        p.drawPath(cross)

        # Highlight active directions (UP=0, DOWN=1, LEFT=2, RIGHT=3)
        dir_rects = {
            0: QRectF(cx - 10, cy - half_t - arm + 4, 20, 20),
            1: QRectF(cx - 10, cy + half_t + arm - 24, 20, 20),
            2: QRectF(cx - half_t - arm + 4, cy - 10, 20, 20),
            3: QRectF(cx + half_t + arm - 24, cy - 10, 20, 20),
        }
        arrows = {0: "▲", 1: "▼", 2: "◀", 3: "▶"}
        p.setFont(QFont("DejaVu Sans", 9, QFont.Bold))
        for b, r in dir_rects.items():
            on = (self._active_bits & (1 << b)) != 0
            if on:
                p.setPen(Qt.NoPen)
                p.setBrush(QColor(56, 189, 248, 85))
                p.drawRoundedRect(r, 4, 4)
            p.setPen(QColor("#38BDF8" if on else "#7C8494"))
            p.drawText(r, Qt.AlignCenter, arrows[b])

        # Center pivot dimple
        p.setPen(QPen(QColor("#111317"), 1.0))
        p.setBrush(QColor("#23272E"))
        p.drawEllipse(QRectF(cx - 8, cy - 8, 16, 16))


class MegaDrivePadModule(QWidget):
    """Authentic Sega Mega Drive / Genesis 6-Button Control Pad + host keyboard mapper."""

    pad_state_changed = Signal(int, int)  # (port 0..1, 12-bit mask)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFocusPolicy(Qt.StrongFocus)
        self._mask = 0
        self._btn_map: dict[int, _PadButton] = {}
        self._host_map = {
            Qt.Key_Up: 0,
            Qt.Key_Down: 1,
            Qt.Key_Left: 2,
            Qt.Key_Right: 3,
            Qt.Key_X: 4,      # B
            Qt.Key_C: 5,      # C
            Qt.Key_Z: 6,      # A
            Qt.Key_Return: 7, # START
            Qt.Key_Enter: 7,
            Qt.Key_D: 8,      # Z
            Qt.Key_S: 9,      # Y
            Qt.Key_A: 10,     # X
            Qt.Key_Tab: 11,   # MODE
        }

        outer = QVBoxLayout(self)
        outer.setContentsMargins(2, 2, 2, 2)

        shell = QFrame()
        shell.setObjectName("mdPadShell")
        shell.setStyleSheet(
            "QFrame#mdPadShell {"
            "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #2B2F38, stop:0.5 #1E2128, stop:1 #14161B);"
            "  border: 2px solid #475569;"
            "  border-radius: 26px;"
            "}"
        )
        shell_lay = QVBoxLayout(shell)
        shell_lay.setContentsMargins(18, 10, 18, 10)
        shell_lay.setSpacing(6)

        # Top SEGA 16-BIT header strip
        top_bar = QHBoxLayout()
        sega_lbl = QLabel("SEGA  16-BIT CONTROL PAD")
        sega_lbl.setStyleSheet("color: #E2E8F0; font-weight: bold; font-size: 11px; letter-spacing: 1px;")
        self.pin_lbl = QLabel("DE-9 ($A10003): 0x000")
        self.pin_lbl.setStyleSheet("color: #38BDF8; font-family: 'DejaVu Sans Mono'; font-size: 10px; font-weight: bold;")
        top_bar.addWidget(sega_lbl)
        top_bar.addStretch()
        top_bar.addWidget(self.pin_lbl)
        shell_lay.addLayout(top_bar)

        body = QHBoxLayout()
        body.setSpacing(14)

        # Left: 8-way D-Pad
        self.dpad = _DPadWidget()
        self.dpad.dir_changed.connect(self._set_bit)
        body.addWidget(self.dpad, 0, Qt.AlignVCenter)

        # Center: START & MODE
        mid = QVBoxLayout()
        mid.setSpacing(8)
        mid.addStretch()
        for lbl, bit_idx in (("MODE", 11), ("START", 7)):
            b = _PadButton(lbl, 1 << bit_idx, accent="#94A3B8", small=True)
            b.pressed.connect(lambda bi=bit_idx: self._set_bit(bi, True))
            b.released.connect(lambda bi=bit_idx: self._set_bit(bi, False))
            self._btn_map[bit_idx] = b
            mid.addWidget(b, 0, Qt.AlignHCenter)
        mid.addStretch()
        body.addLayout(mid)

        # Right: 6-button cluster (X, Y, Z top row; A, B, C bottom row)
        btns_grid = QGridLayout()
        btns_grid.setSpacing(6)
        top_row = [("X", 10, "#94A3B8"), ("Y", 9, "#94A3B8"), ("Z", 8, "#94A3B8")]
        bot_row = [("A", 6, "#F87171"), ("B", 4, "#F87171"), ("C", 5, "#F87171")]
        for col, (lbl, bit_idx, col_hex) in enumerate(top_row):
            b = _PadButton(lbl, 1 << bit_idx, accent=col_hex, small=True)
            b.pressed.connect(lambda bi=bit_idx: self._set_bit(bi, True))
            b.released.connect(lambda bi=bit_idx: self._set_bit(bi, False))
            self._btn_map[bit_idx] = b
            btns_grid.addWidget(b, 0, col, Qt.AlignCenter)
        for col, (lbl, bit_idx, col_hex) in enumerate(bot_row):
            b = _PadButton(lbl, 1 << bit_idx, accent=col_hex, small=False)
            b.pressed.connect(lambda bi=bit_idx: self._set_bit(bi, True))
            b.released.connect(lambda bi=bit_idx: self._set_bit(bi, False))
            self._btn_map[bit_idx] = b
            btns_grid.addWidget(b, 1, col, Qt.AlignCenter)
        body.addLayout(btns_grid)

        shell_lay.addLayout(body)

        hint = QLabel("Host Keys: Arrows=D-Pad | Z/X/C=A/B/C | A/S/D=X/Y/Z | Enter=Start | Tab=Mode")
        hint.setStyleSheet("color: #94A3B8; font-size: 10px;")
        hint.setAlignment(Qt.AlignCenter)
        shell_lay.addWidget(hint)

        outer.addWidget(shell)

    def _set_bit(self, bit_idx: int, pressed: bool):
        old = self._mask
        if pressed:
            self._mask |= (1 << bit_idx)
        else:
            self._mask &= ~(1 << bit_idx)
        if self._mask != old:
            self.dpad.setActiveBits(self._mask)
            if bit_idx in self._btn_map:
                self._btn_map[bit_idx].setHostPressed(pressed)
            self.pin_lbl.setText(f"DE-9 ($A10003): 0x{self._mask:03X}")
            self.pad_state_changed.emit(0, self._mask)

    def handle_host_key(self, event: QKeyEvent, pressed: bool = True) -> bool:
        k = event.key()
        if k in self._host_map and not event.isAutoRepeat():
            self._set_bit(self._host_map[k], pressed)
            return True
        return False

    def clear_all(self):
        if self._mask != 0:
            self._mask = 0
            self.dpad.setActiveBits(0)
            for b in self._btn_map.values():
                b.setHostPressed(False)
            self.pin_lbl.setText("DE-9 ($A10003): 0x000")
            self.pad_state_changed.emit(0, 0)
