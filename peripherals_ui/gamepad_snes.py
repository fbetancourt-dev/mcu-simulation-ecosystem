"""Standalone Super Nintendo (SNES) 3D Control Pad UI + physical host keyboard mapper."""

from PySide6.QtCore import QPointF, QRectF, Qt, Signal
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
    QHBoxLayout,
    QLabel,
    QPushButton,
    QVBoxLayout,
    QWidget,
)


# SNES 16-bit Auto-Joypad bit masks ($4218-$4219)
SNES_BIT_B = 1 << 15
SNES_BIT_Y = 1 << 14
SNES_BIT_SELECT = 1 << 13
SNES_BIT_START = 1 << 12
SNES_BIT_UP = 1 << 11
SNES_BIT_DOWN = 1 << 10
SNES_BIT_LEFT = 1 << 9
SNES_BIT_RIGHT = 1 << 8
SNES_BIT_A = 1 << 7
SNES_BIT_X = 1 << 6
SNES_BIT_L = 1 << 5
SNES_BIT_R = 1 << 4


class _SnesActionButton(QPushButton):
    """Sculpted 3D SNES face button (X/Y concave dark purple, A/B convex lavender)."""

    def __init__(self, label: str, bit_mask: int, top_color: str, bot_color: str, concave: bool, parent=None):
        super().__init__(label, parent)
        self.label_text = label
        self.bit_mask = bit_mask
        self.top_color = top_color
        self.bot_color = bot_color
        self.concave = concave
        self._host_pressed = False
        self.setFocusPolicy(Qt.NoFocus)
        self.setCursor(Qt.PointingHandCursor)
        self.setFixedSize(40, 40)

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

        # Bezel shadow
        p.setPen(QPen(QColor("#2D3038"), 1.3))
        p.setBrush(QColor("#3E424D"))
        p.drawEllipse(QRectF(1.5, 1.5, w - 3, h - 3))

        cap = QRectF(3.0, 2.2 + dy, w - 6.0, h - 7.0 - dy * 0.3)
        grad = QLinearGradient(cap.topLeft(), cap.bottomLeft())
        if pressed:
            grad.setColorAt(0.0, QColor(self.bot_color).darker(130))
            grad.setColorAt(1.0, QColor(self.top_color).darker(120))
        elif self.concave:
            grad.setColorAt(0.0, QColor(self.bot_color))
            grad.setColorAt(1.0, QColor(self.top_color))
        else:
            grad.setColorAt(0.0, QColor(self.top_color))
            grad.setColorAt(1.0, QColor(self.bot_color))

        p.setPen(QPen(QColor("#E9D5FF" if pressed else "#2E1065"), 1.3 if pressed else 0.9))
        p.setBrush(QBrush(grad))
        p.drawEllipse(cap)

        p.setPen(QColor("#FFFFFF" if pressed else "#F3E8FF"))
        p.setFont(QFont("DejaVu Sans", 10, QFont.Bold))
        p.drawText(cap, Qt.AlignCenter, self.label_text)


class _SnesShoulderButton(QPushButton):
    """Sculpted 3D SNES L / R shoulder bumper."""

    def __init__(self, label: str, bit_mask: int, parent=None):
        super().__init__(label, parent)
        self.label_text = label
        self.bit_mask = bit_mask
        self._host_pressed = False
        self.setFocusPolicy(Qt.NoFocus)
        self.setCursor(Qt.PointingHandCursor)
        self.setFixedSize(76, 22)

    def setHostPressed(self, pressed: bool):
        if self._host_pressed != pressed:
            self._host_pressed = pressed
            self.update()

    def paintEvent(self, _event):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing, True)
        w, h = self.width(), self.height()
        pressed = self.isDown() or self._host_pressed
        dy = 2.0 if pressed else 0.0

        p.setPen(QPen(QColor("#475569"), 1.0))
        p.setBrush(QColor("#64748B"))
        p.drawRoundedRect(QRectF(1, 2, w - 2, h - 3), 8, 8)

        cap = QRectF(2.5, 1.5 + dy, w - 5, h - 4 - dy * 0.4)
        grad = QLinearGradient(cap.topLeft(), cap.bottomLeft())
        grad.setColorAt(0.0, QColor("#A8B0BC" if not pressed else "#64748B"))
        grad.setColorAt(1.0, QColor("#7E8694" if not pressed else "#475569"))
        p.setPen(QPen(QColor("#E2E8F0" if pressed else "#475569"), 1.0))
        p.setBrush(QBrush(grad))
        p.drawRoundedRect(cap, 6, 6)

        p.setPen(QColor("#FFFFFF" if pressed else "#1E293B"))
        p.setFont(QFont("DejaVu Sans", 8, QFont.Bold))
        p.drawText(cap, Qt.AlignCenter, self.label_text)


class _SnesPillButton(QPushButton):
    """Tilted rubber SELECT / START button."""

    def __init__(self, label: str, bit_mask: int, parent=None):
        super().__init__(label, parent)
        self.label_text = label
        self.bit_mask = bit_mask
        self._host_pressed = False
        self.setFocusPolicy(Qt.NoFocus)
        self.setCursor(Qt.PointingHandCursor)
        self.setFixedSize(46, 26)

    def setHostPressed(self, pressed: bool):
        if self._host_pressed != pressed:
            self._host_pressed = pressed
            self.update()

    def paintEvent(self, _event):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing, True)
        w, h = self.width(), self.height()
        pressed = self.isDown() or self._host_pressed
        dy = 1.6 if pressed else 0.0

        p.save()
        p.translate(w / 2.0, h / 2.0 + dy * 0.5)
        p.rotate(-24.0)
        cap = QRectF(-17, -5.5, 34, 11)
        p.setPen(QPen(QColor("#60A5FA" if pressed else "#1E293B"), 1.2))
        p.setBrush(QColor("#1E293B" if pressed else "#333942"))
        p.drawRoundedRect(cap, 5.5, 5.5)
        p.restore()

        p.setPen(QColor("#F8FAFC" if pressed else "#D1D5DB"))
        p.setFont(QFont("DejaVu Sans", 6, QFont.Bold))
        p.drawText(QRectF(0, h - 10, w, 10), Qt.AlignCenter, self.label_text)


class _SnesDPadWidget(QWidget):
    """Sculpted 8-way SNES cross D-Pad with live directional press highlighting."""

    dir_changed = Signal(int, bool)  # bit_mask, pressed

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFixedSize(104, 104)
        self._dirs = 0
        self._mouse_mask = 0

    def set_direction_mask(self, mask: int):
        if self._dirs != mask:
            self._dirs = mask
            self.update()

    def _hit_mask(self, pt: QPointF) -> int:
        cx, cy = self.width() / 2.0, self.height() / 2.0
        dx, dy = pt.x() - cx, pt.y() - cy
        m = 0
        if dy < -12:
            m |= SNES_BIT_UP
        elif dy > 12:
            m |= SNES_BIT_DOWN
        if dx < -12:
            m |= SNES_BIT_LEFT
        elif dx > 12:
            m |= SNES_BIT_RIGHT
        return m

    def mousePressEvent(self, ev):
        m = self._hit_mask(ev.position())
        self._apply_mouse_mask(m)

    def mouseMoveEvent(self, ev):
        if ev.buttons() & Qt.LeftButton:
            self._apply_mouse_mask(self._hit_mask(ev.position()))

    def mouseReleaseEvent(self, _ev):
        self._apply_mouse_mask(0)

    def _apply_mouse_mask(self, new_m: int):
        for bit in (SNES_BIT_UP, SNES_BIT_DOWN, SNES_BIT_LEFT, SNES_BIT_RIGHT):
            was = (self._mouse_mask & bit) != 0
            now = (new_m & bit) != 0
            if was != now:
                self.dir_changed.emit(bit, now)
        self._mouse_mask = new_m

    def paintEvent(self, _event):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing, True)
        w, h = self.width(), self.height()
        cx, cy = w / 2.0, h / 2.0

        # Circular dark recess
        p.setPen(QPen(QColor("#525866"), 1.2))
        p.setBrush(QColor("#6E737D"))
        p.drawEllipse(QRectF(4, 4, w - 8, h - 8))

        arm = 27.0
        half_w = 13.0
        path = QPainterPath()
        path.moveTo(cx - half_w, cy - half_w - arm)
        path.lineTo(cx + half_w, cy - half_w - arm)
        path.lineTo(cx + half_w, cy - half_w)
        path.lineTo(cx + half_w + arm, cy - half_w)
        path.lineTo(cx + half_w + arm, cy + half_w)
        path.lineTo(cx + half_w, cy + half_w)
        path.lineTo(cx + half_w, cy + half_w + arm)
        path.lineTo(cx - half_w, cy + half_w + arm)
        path.lineTo(cx - half_w, cy + half_w)
        path.lineTo(cx - half_w - arm, cy + half_w)
        path.lineTo(cx - half_w - arm, cy - half_w)
        path.lineTo(cx - half_w, cy - half_w)
        path.closeSubpath()

        grad = QLinearGradient(0, 8, 0, h - 8)
        grad.setColorAt(0.0, QColor("#363B44"))
        grad.setColorAt(1.0, QColor("#1B1E24"))
        p.setPen(QPen(QColor("#0F1117"), 1.5))
        p.setBrush(QBrush(grad))
        p.drawPath(path)

        # Center pivot dimple
        p.setPen(Qt.NoPen)
        p.setBrush(QColor("#14171C"))
        p.drawEllipse(QRectF(cx - 8, cy - 8, 16, 16))

        arrows = [
            (SNES_BIT_UP, QRectF(cx - 9, cy - 35, 18, 16), "▲"),
            (SNES_BIT_DOWN, QRectF(cx - 9, cy + 19, 18, 16), "▼"),
            (SNES_BIT_LEFT, QRectF(cx - 35, cy - 9, 16, 18), "◀"),
            (SNES_BIT_RIGHT, QRectF(cx + 19, cy - 9, 16, 18), "▶"),
        ]
        p.setFont(QFont("DejaVu Sans", 9, QFont.Bold))
        for bit, rect, glyph in arrows:
            active = (self._dirs & bit) != 0
            p.setPen(QColor("#A855F7" if active else "#64748B"))
            p.drawText(rect, Qt.AlignCenter, glyph)


class SnesPadModule(QFrame):
    """Authentic 3D Super Nintendo Control Pad module with host keyboard mapping."""

    state_changed = Signal(int)  # 16-bit SNES joypad mask ($4218)

    KEY_MAP = {
        Qt.Key_Up: SNES_BIT_UP,
        Qt.Key_W: SNES_BIT_UP,
        Qt.Key_Down: SNES_BIT_DOWN,
        Qt.Key_S: SNES_BIT_DOWN,
        Qt.Key_Left: SNES_BIT_LEFT,
        Qt.Key_A: SNES_BIT_LEFT,
        Qt.Key_Right: SNES_BIT_RIGHT,
        Qt.Key_D: SNES_BIT_RIGHT,
        Qt.Key_Z: SNES_BIT_B,
        Qt.Key_J: SNES_BIT_B,
        Qt.Key_X: SNES_BIT_A,
        Qt.Key_K: SNES_BIT_A,
        Qt.Key_C: SNES_BIT_Y,
        Qt.Key_U: SNES_BIT_Y,
        Qt.Key_V: SNES_BIT_X,
        Qt.Key_I: SNES_BIT_X,
        Qt.Key_Q: SNES_BIT_L,
        Qt.Key_E: SNES_BIT_R,
        Qt.Key_Shift: SNES_BIT_SELECT,
        Qt.Key_Return: SNES_BIT_START,
        Qt.Key_Enter: SNES_BIT_START,
        Qt.Key_Space: SNES_BIT_START,
    }

    def __init__(self, parent=None):
        super().__init__(parent)
        self._mask = 0
        self._buttons = {}
        self.setObjectName("snesPadShell")
        self.setStyleSheet(
            "#snesPadShell { background: qlineargradient(x1:0,y1:0,x2:0,y2:1, "
            "stop:0 #C9CDD4, stop:1 #A5AAB4); border: 2px solid #7C828E; border-radius: 34px; }"
        )
        self.setFixedHeight(178)

        root = QVBoxLayout(self)
        root.setContentsMargins(20, 6, 20, 8)
        root.setSpacing(2)

        # Shoulder L / R + Console Badge
        top = QHBoxLayout()
        btn_l = _SnesShoulderButton("L", SNES_BIT_L)
        btn_r = _SnesShoulderButton("R", SNES_BIT_R)
        self._wire_btn(btn_l)
        self._wire_btn(btn_r)
        badge = QLabel("SUPER NINTENDO  CONTROL PAD")
        badge.setStyleSheet("color: #4C1D95; font-size: 9px; font-weight: bold; letter-spacing: 1px; background: transparent;")
        top.addWidget(btn_l)
        top.addStretch(1)
        top.addWidget(badge)
        top.addStretch(1)
        top.addWidget(btn_r)
        root.addLayout(top)

        # Main face: D-Pad + Center Select/Start + 4-Button Diamond
        body = QHBoxLayout()
        body.setSpacing(14)

        self.dpad = _SnesDPadWidget()
        self.dpad.dir_changed.connect(self._set_bit)
        body.addWidget(self.dpad)

        center = QVBoxLayout()
        center.addStretch(1)
        pills = QHBoxLayout()
        pills.setSpacing(6)
        btn_sel = _SnesPillButton("SELECT", SNES_BIT_SELECT)
        btn_sta = _SnesPillButton("START", SNES_BIT_START)
        self._wire_btn(btn_sel)
        self._wire_btn(btn_sta)
        pills.addWidget(btn_sel)
        pills.addWidget(btn_sta)
        center.addLayout(pills)
        center.addStretch(1)
        body.addLayout(center)

        # Dark oval face-button tray
        tray = QFrame()
        tray.setStyleSheet("background: #6E737D; border: 1px solid #525866; border-radius: 52px;")
        tray.setFixedSize(128, 114)
        # Position X (top), Y (left), A (right), B (bottom) in diamond
        btn_x = _SnesActionButton("X", SNES_BIT_X, "#6D28D9", "#4C1D95", concave=True, parent=tray)
        btn_y = _SnesActionButton("Y", SNES_BIT_Y, "#6D28D9", "#4C1D95", concave=True, parent=tray)
        btn_a = _SnesActionButton("A", SNES_BIT_A, "#A78BFA", "#7C3AED", concave=False, parent=tray)
        btn_b = _SnesActionButton("B", SNES_BIT_B, "#A78BFA", "#7C3AED", concave=False, parent=tray)
        btn_x.move(44, 6)
        btn_y.move(10, 37)
        btn_a.move(78, 37)
        btn_b.move(44, 68)
        for b in (btn_x, btn_y, btn_a, btn_b):
            self._wire_btn(b)
        body.addWidget(tray)

        root.addLayout(body)

        hint = QLabel("Keys: Arrows/WASD = D-Pad  |  Z/J = B  X/K = A  C/U = Y  V/I = X  |  Q/E = L/R  |  Shift = Select  Enter = Start")
        hint.setAlignment(Qt.AlignCenter)
        hint.setStyleSheet("color: #334155; font-size: 9px; font-weight: bold; background: transparent;")
        root.addWidget(hint)

    def _wire_btn(self, btn):
        self._buttons[btn.bit_mask] = btn
        btn.pressed.connect(lambda m=btn.bit_mask: self._set_bit(m, True))
        btn.released.connect(lambda m=btn.bit_mask: self._set_bit(m, False))

    def _set_bit(self, mask: int, pressed: bool):
        new_m = (self._mask | mask) if pressed else (self._mask & ~mask)
        if new_m != self._mask:
            self._mask = new_m
            self.dpad.set_direction_mask(self._mask)
            if mask in self._buttons:
                self._buttons[mask].setHostPressed(pressed)
            self.state_changed.emit(self._mask)

    def handle_host_key(self, event: QKeyEvent, pressed: bool) -> bool:
        if event.isAutoRepeat():
            return event.key() in self.KEY_MAP
        bit = self.KEY_MAP.get(event.key())
        if bit is None:
            return False
        self._set_bit(bit, pressed)
        return True

    def clear_all(self):
        if self._mask != 0:
            self._mask = 0
            self.dpad.set_direction_mask(0)
            for b in self._buttons.values():
                b.setHostPressed(False)
            self.state_changed.emit(0)
