"""Standalone Commodore 64 PETSCII Keyboard module (drawn C64 layout + host keyboard mapping)."""

from pathlib import Path
from PySide6.QtCore import QPointF, QRectF, QSize, Qt, Signal
from PySide6.QtGui import (
    QBrush,
    QColor,
    QFont,
    QImage,
    QKeyEvent,
    QLinearGradient,
    QPainter,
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


_CHARGEN_CACHE: bytes | None = None
_GLYPH_CACHE: dict[tuple[int, str], QImage] = {}


def _load_chargen() -> bytes:
    global _CHARGEN_CACHE
    if _CHARGEN_CACHE is None:
        rom_path = (
            Path(__file__).resolve().parent.parent
            / "demos"
            / "c64_mos6510_demo"
            / "roms"
            / "chargen.rom"
        )
        try:
            _CHARGEN_CACHE = rom_path.read_bytes()
        except OSError:
            _CHARGEN_CACHE = b""
    return _CHARGEN_CACHE


def _get_petscii_glyph(screencode: int, color_hex: str = "#D9D2C7") -> QImage | None:
    key = (screencode, color_hex)
    if key in _GLYPH_CACHE:
        return _GLYPH_CACHE[key]
    rom = _load_chargen()
    off = screencode * 8
    if off + 8 > len(rom):
        return None
    img = QImage(8, 8, QImage.Format_ARGB32)
    img.fill(Qt.transparent)
    fg = QColor(color_hex).rgba()
    for y in range(8):
        row_b = rom[off + y]
        for x in range(8):
            if row_b & (1 << (7 - x)):
                img.setPixel(x, y, fg)
    _GLYPH_CACHE[key] = img
    return img


class _BreadbinTopBar(QWidget):
    """Top ribbed bezel of the Commodore 64 Breadbin with rainbow badge and POWER LED."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFixedHeight(34)
        self.setSizePolicy(QSizePolicy.Expanding, QSizePolicy.Fixed)

    def paintEvent(self, _event):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing, True)
        w, h = self.width(), self.height()

        # Subtle horizontal Breadbin cooling/styling grooves
        for y in (7, 13, 19, 25):
            p.setPen(QPen(QColor("#9E937E"), 1))
            p.drawLine(8, y, w - 8, y)
            p.setPen(QPen(QColor("#DED5C3"), 1))
            p.drawLine(8, y + 1, w - 8, y + 1)

        # Left badge: dark metallic plate with "C= commodore [rainbow] 64"
        badge_rect = QRectF(18, 4, 232, 24)
        p.setPen(QPen(QColor("#5C5449"), 1.2))
        p.setBrush(QColor("#23201D"))
        p.drawRoundedRect(badge_rect, 4, 4)

        # Inner silver-gray trim
        inner = badge_rect.adjusted(2, 2, -2, -2)
        p.setPen(QPen(QColor("#8E867A"), 0.8))
        p.setBrush(QColor("#2B2724"))
        p.drawRoundedRect(inner, 3, 3)

        # Mini C= emblem inside badge
        p.setPen(Qt.NoPen)
        p.setBrush(QColor("#E5DFD5"))
        p.drawEllipse(QRectF(27, 9.5, 13, 13))
        p.setBrush(QColor("#2B2724"))
        p.drawEllipse(QRectF(30.5, 13, 6, 6))
        p.fillRect(QRectF(35, 14, 6, 4), QColor("#2B2724"))
        # Two small C= flags (blue & red)
        p.fillRect(QRectF(36, 11.5, 5, 2.2), QColor("#3B82F6"))
        p.fillRect(QRectF(36, 17.5, 5, 2.2), QColor("#EF4444"))

        # "commodore" text
        p.setPen(QColor("#F3EFE8"))
        p.setFont(QFont("DejaVu Sans", 10, QFont.Bold))
        p.drawText(QRectF(45, 5, 92, 22), Qt.AlignVCenter | Qt.AlignLeft, "commodore")

        # 5-stripe rainbow bar
        stripes = ["#E11D48", "#F97316", "#FACC15", "#22C55E", "#3B82F6"]
        sx = 138.0
        for idx, col in enumerate(stripes):
            p.fillRect(QRectF(sx, 8.5 + idx * 3.0, 56, 2.6), QColor(col))

        # "64" text
        p.setPen(QColor("#F5F2EB"))
        p.setFont(QFont("DejaVu Sans", 11, QFont.Bold))
        p.drawText(QRectF(200, 5, 36, 22), Qt.AlignVCenter | Qt.AlignLeft, "64")

        # Right badge: "POWER" + glowing red LED
        pwr_rect = QRectF(w - 102, 5, 84, 22)
        p.setPen(QPen(QColor("#5C5449"), 1.1))
        p.setBrush(QColor("#23201D"))
        p.drawRoundedRect(pwr_rect, 10, 10)

        p.setPen(QColor("#EDE7DC"))
        p.setFont(QFont("DejaVu Sans", 7, QFont.Bold))
        p.drawText(QRectF(w - 94, 5, 50, 22), Qt.AlignVCenter | Qt.AlignLeft, "POWER")

        # Red LED glow
        led_cx = w - 32
        led_cy = 16
        p.setPen(Qt.NoPen)
        p.setBrush(QColor(239, 68, 68, 75))
        p.drawEllipse(QRectF(led_cx - 7, led_cy - 7, 14, 14))
        p.setBrush(QColor("#DC2626"))
        p.setPen(QPen(QColor("#450A0A"), 0.8))
        p.drawEllipse(QRectF(led_cx - 4.2, led_cy - 4.2, 8.4, 8.4))
        p.setPen(Qt.NoPen)
        p.setBrush(QColor("#FCA5A5"))
        p.drawEllipse(QRectF(led_cx - 2.0, led_cy - 2.5, 2.6, 2.2))


class _BreadbinKey(QPushButton):
    """Sculpted 3D Commodore 64 Breadbin keycap with press travel and mode highlighting."""

    def __init__(
        self,
        top_text: str,
        front_text: str = "",
        front_color: str = "#D6CFC4",
        front_sc_left: int | None = None,
        front_sc_right: int | None = None,
        has_shift_fn: bool = False,
        has_cbm_fn: bool = False,
        has_ctrl_fn: bool = False,
        mode_fn=None,
        is_fn: bool = False,
        is_commodore: bool = False,
        parent=None,
    ):
        super().__init__(top_text, parent)
        self.top_text = top_text
        self.front_text = front_text
        self.front_color = front_color
        self.front_sc_left = front_sc_left
        self.front_sc_right = front_sc_right
        self.has_shift_fn = has_shift_fn
        self.has_cbm_fn = has_cbm_fn
        self.has_ctrl_fn = has_ctrl_fn
        self._mode_fn = mode_fn
        self.is_fn = is_fn
        self.is_commodore = is_commodore
        self._host_pressed = False
        self.setFocusPolicy(Qt.NoFocus)
        self.setCursor(Qt.PointingHandCursor)
        self.setMinimumHeight(44)
        self.setSizePolicy(QSizePolicy.Expanding, QSizePolicy.Fixed)

    def setHostPressed(self, pressed: bool):
        if self._host_pressed != pressed:
            self._host_pressed = pressed
            self.update()

    def sizeHint(self) -> QSize:
        return QSize(36, 46)

    def paintEvent(self, _event):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing, True)
        w, h = self.width(), self.height()

        pressed = self.isDown() or self._host_pressed
        checked = self.isChecked()
        hovered = self.underMouse()
        mode = self._mode_fn() if self._mode_fn else "normal"

        # Determine if this key has an active function in the current modifier mode
        is_mod_key = self.top_text in ("SHIFT", "SHIFT\nLOCK", "CTRL", "C=")
        mode_active_key = (
            mode == "normal"
            or is_mod_key
            or (mode == "shift" and self.has_shift_fn)
            or (mode == "cbm" and self.has_cbm_fn)
            or (mode == "ctrl" and self.has_ctrl_fn)
        )
        dimmed = (mode != "normal") and (not mode_active_key)

        # Keycap palette (dark brown Breadbin keys vs taupe F1..F7 keys)
        if self.is_fn:
            base_dark = QColor("#3E3A35")
            face_top = QColor("#8A837B" if hovered else "#7A746C")
            face_bot = QColor("#6C665E" if hovered else "#605A53")
            border_col = QColor("#2D2925")
            legend_col = QColor("#F8F6F2")
        else:
            base_dark = QColor("#171310")
            face_top = QColor("#564A42" if hovered else "#473D36")
            face_bot = QColor("#3B322C" if hovered else "#302823")
            border_col = QColor("#0F0C0A")
            legend_col = QColor("#F5EFE6")

        if dimmed:
            face_top = face_top.darker(145)
            face_bot = face_bot.darker(145)
            legend_col = QColor(150, 142, 134, 95)

        if pressed or checked:
            if checked:
                face_top = QColor("#2B527A")
                face_bot = QColor("#1D3957")
                border_col = QColor("#60A5FA")
            else:
                face_top = QColor("#29221E")
                face_bot = QColor("#1E1815")
                border_col = QColor("#93C5FD")

        # Mode highlight border on keys that have a secondary function in the active mode
        hl_col = None
        if mode == "shift" and self.has_shift_fn:
            hl_col = QColor("#FACC15")
        elif mode == "cbm" and self.has_cbm_fn:
            hl_col = QColor("#38BDF8")
        elif mode == "ctrl" and self.has_ctrl_fn:
            hl_col = QColor("#4ADE80")

        dy = 2.6 if pressed else 0.0

        # 1) Outer key skirt / beveled base
        outer = QRectF(0.5, 0.5, w - 1.0, h - 1.0)
        p.setPen(QPen(hl_col if (hl_col and not pressed) else border_col, 1.2 if hl_col else 1.0))
        p.setBrush(base_dark)
        p.drawRoundedRect(outer, 4.5, 4.5)

        # 2) Sculpted trapezoidal Breadbin keycap face (narrower on top, bevels to base)
        has_front = bool(self.front_text) or (self.front_sc_left is not None) or (self.front_sc_right is not None)
        skirt_h = 11.5 if has_front else 7.0
        inset_x = 3.2 if w >= 32 else 2.0
        face = QRectF(inset_x, 1.8 + dy, w - 2.0 * inset_x, h - skirt_h - dy - 0.8)

        # Subtle 3D side bevel lines from outer corners to keycap face corners
        if not pressed:
            p.setPen(QPen(QColor(255, 255, 255, 24), 0.8))
            p.drawLine(QPointF(2.5, 2.5), face.topLeft())
            p.drawLine(QPointF(w - 2.5, 2.5), face.topRight())
            p.setPen(QPen(QColor(0, 0, 0, 110), 0.9))
            p.drawLine(QPointF(2.5, h - 2.5), face.bottomLeft())
            p.drawLine(QPointF(w - 2.5, h - 2.5), face.bottomRight())

        grad = QLinearGradient(face.topLeft(), face.bottomLeft())
        grad.setColorAt(0.0, face_top)
        grad.setColorAt(1.0, face_bot)
        top_edge_alpha = 18 if pressed else (65 if hl_col else 45)
        p.setPen(QPen(QColor(255, 255, 255, top_edge_alpha), 0.9))
        p.setBrush(QBrush(grad))
        p.drawRoundedRect(face, 3.5, 3.5)

        # Subtle concave dish highlight on top face
        if not pressed and not dimmed:
            p.setPen(Qt.NoPen)
            p.setBrush(QColor(255, 255, 255, 14))
            p.drawRoundedRect(face.adjusted(2, 1.5, -2, -face.height() * 0.45), 2.5, 2.5)

        # 3) Top legend with per-mode highlighting / dimming
        if self.is_commodore:
            cx = face.center().x()
            cy = face.center().y()
            p.setPen(Qt.NoPen)
            p.setBrush(legend_col)
            p.drawEllipse(QRectF(cx - 8, cy - 6.5, 13, 13))
            p.setBrush(face_bot)
            p.drawEllipse(QRectF(cx - 4.5, cy - 3.0, 6, 6))
            p.fillRect(QRectF(cx + 0.5, cy - 2.0, 6, 4), face_bot)
            p.setBrush(legend_col)
            p.fillRect(QRectF(cx + 1.5, cy - 4.5, 6.5, 2.2), legend_col)
            p.fillRect(QRectF(cx + 1.5, cy + 2.3, 6.5, 2.2), legend_col)
        elif "\n" in self.top_text:
            lines = self.top_text.split("\n")
            if len(lines) == 2:
                is_word = len(lines[0]) > 2 or len(lines[1]) > 2
                f_size = 7 if is_word else 9
                p.setFont(QFont("DejaVu Sans", f_size, QFont.Bold))
                top_r = QRectF(face.left() + 1, face.top() + 1, face.width() - 2, face.height() * 0.48)
                bot_r = QRectF(face.left() + 1, face.top() + face.height() * 0.44, face.width() - 2, face.height() * 0.52)

                # Highlight upper vs lower legend depending on active mode
                is_dual_shift_key = (not is_word) or self.top_text in ("CLR\nHOME", "INST\nDEL", "RUN\nSTOP")
                if mode == "shift" and is_dual_shift_key and self.has_shift_fn:
                    top_col = QColor("#FACC15")
                    bot_col = QColor(160, 152, 144, 95)
                elif mode == "cbm" and self.has_cbm_fn:
                    top_col = QColor(160, 152, 144, 95)
                    bot_col = QColor("#38BDF8")
                elif mode == "ctrl" and self.has_ctrl_fn:
                    top_col = QColor(160, 152, 144, 95)
                    bot_col = QColor("#4ADE80")
                elif mode == "normal" and not is_word:
                    top_col = QColor("#BFB6AA")
                    bot_col = legend_col
                else:
                    top_col = legend_col
                    bot_col = legend_col

                p.setPen(top_col)
                p.drawText(top_r, Qt.AlignCenter, lines[0])
                p.setPen(bot_col)
                p.drawText(bot_r, Qt.AlignCenter, lines[1])
            else:
                p.setPen(legend_col)
                p.setFont(QFont("DejaVu Sans", 6, QFont.Bold))
                p.drawText(face.adjusted(1, 1, -1, -1), Qt.AlignCenter, self.top_text)
        else:
            # Single-line key (A..Z, +, -, etc.): dim top letter when SHIFT/CBM shows front graphic instead
            if mode == "shift" and (self.front_sc_right is not None or self.front_text == "π"):
                txt_col = QColor(160, 152, 144, 100)
            elif mode == "cbm" and self.front_sc_left is not None:
                txt_col = QColor(160, 152, 144, 100)
            elif mode == "shift" and self.is_fn:
                txt_col = QColor(160, 152, 144, 100)
            else:
                txt_col = legend_col
            p.setPen(txt_col)
            f_size = 6.5 if len(self.top_text) >= 7 else (7.5 if len(self.top_text) >= 4 else 10)
            p.setFont(QFont("DejaVu Sans", f_size, QFont.Bold))
            p.drawText(face.adjusted(2, 0, -2, 0), Qt.AlignCenter, self.top_text)

        # 4) Front bevel micro-legend (BLK..YEL, RVS ON/OFF, pi, f2..f8)
        front_y = h - skirt_h + (0.8 if pressed else 0.0)
        if self.front_text:
            is_ctrl_label = self.front_text in (
                "BLK", "WHT", "RED", "CYN", "PUR", "GRN", "BLU", "YEL", "RVS ON", "RVS OFF"
            )
            is_shift_front = self.front_text == "π" or self.is_fn
            if mode == "ctrl" and is_ctrl_label:
                f_col = QColor(self.front_color)
            elif mode == "shift" and is_shift_front:
                f_col = QColor("#FACC15")
            elif mode != "normal" and not (
                (mode == "ctrl" and is_ctrl_label) or (mode == "shift" and is_shift_front)
            ):
                f_col = QColor(150, 142, 134, 70)
            else:
                f_col = QColor(self.front_color)
            p.setPen(f_col)
            front_size = 5 if len(self.front_text) >= 6 else 6
            p.setFont(QFont("DejaVu Sans", front_size, QFont.Bold))
            front_r = QRectF(1.0, front_y - 1.0, w - 2.0, skirt_h)
            p.drawText(front_r, Qt.AlignCenter, self.front_text)

        # 5) Front PETSCII 8x8 graphics (left = C=, right = SHIFT)
        if self.front_sc_left is not None or self.front_sc_right is not None:
            p.setRenderHint(QPainter.SmoothPixmapTransform, False)
            gy = front_y + 1.0
            gs = 8.0
            if self.front_sc_left is not None:
                l_active = mode == "cbm"
                l_dim = mode in ("shift", "ctrl")
                box_l = QRectF(4.0, gy - 0.5, gs + 2.0, gs + 2.0)
                p.setPen(QPen(QColor("#38BDF8") if l_active else QColor(120, 112, 102, 70 if l_dim else 200), 1.0 if l_active else 0.8))
                p.setBrush(QColor("#0F2433") if l_active else QColor("#14110F"))
                p.drawRect(box_l)
                g_col_l = "#38BDF8" if l_active else ("#5C5650" if l_dim else "#ECE6DC")
                img_l = _get_petscii_glyph(self.front_sc_left, g_col_l)
                if img_l is not None:
                    p.drawImage(QRectF(5.0, gy + 0.5, gs, gs), img_l)
            if self.front_sc_right is not None:
                r_active = mode == "shift"
                r_dim = mode in ("cbm", "ctrl")
                box_r = QRectF(w - 6.0 - gs, gy - 0.5, gs + 2.0, gs + 2.0)
                p.setPen(QPen(QColor("#FACC15") if r_active else QColor(120, 112, 102, 70 if r_dim else 200), 1.0 if r_active else 0.8))
                p.setBrush(QColor("#2E260A") if r_active else QColor("#14110F"))
                p.drawRect(box_r)
                g_col_r = "#FACC15" if r_active else ("#5C5650" if r_dim else "#ECE6DC")
                img_r = _get_petscii_glyph(self.front_sc_right, g_col_r)
                if img_r is not None:
                    p.drawImage(QRectF(w - 5.0 - gs, gy + 0.5, gs, gs), img_r)

        # Active lock indicator dot for SHIFT / SHIFT LOCK / CTRL / C=
        if checked:
            p.setPen(Qt.NoPen)
            p.setBrush(QColor("#FACC15"))
            p.drawEllipse(QRectF(face.right() - 6, face.top() + 3, 3.5, 3.5))


class C64KeyboardModule(QWidget):
    """Virtual Commodore 64 breadbin keyboard + physical host keyboard PETSCII mapper."""

    key_bytes = Signal(bytes)
    matrix_key = Signal(int, int, bool)  # (row 0..7, col 0..7, pressed)
    reset_requested = Signal()

    # Standard Commodore 64 CIA1 8x8 Keyboard Matrix (row, col)
    _MATRIX_MAP = {
        Qt.Key_Backspace: (0, 0), Qt.Key_Delete: (0, 0), Qt.Key_Return: (0, 1), Qt.Key_Enter: (0, 1),
        Qt.Key_Right: (0, 2), Qt.Key_F7: (0, 3), Qt.Key_F1: (0, 4), Qt.Key_F3: (0, 5),
        Qt.Key_F5: (0, 6), Qt.Key_Down: (0, 7),
        Qt.Key_3: (1, 0), Qt.Key_W: (1, 1), Qt.Key_A: (1, 2), Qt.Key_4: (1, 3),
        Qt.Key_Z: (1, 4), Qt.Key_S: (1, 5), Qt.Key_E: (1, 6), Qt.Key_Shift: (1, 7),
        Qt.Key_5: (2, 0), Qt.Key_R: (2, 1), Qt.Key_D: (2, 2), Qt.Key_6: (2, 3),
        Qt.Key_C: (2, 4), Qt.Key_F: (2, 5), Qt.Key_T: (2, 6), Qt.Key_X: (2, 7),
        Qt.Key_7: (3, 0), Qt.Key_Y: (3, 1), Qt.Key_G: (3, 2), Qt.Key_8: (3, 3),
        Qt.Key_B: (3, 4), Qt.Key_H: (3, 5), Qt.Key_U: (3, 6), Qt.Key_V: (3, 7),
        Qt.Key_9: (4, 0), Qt.Key_I: (4, 1), Qt.Key_J: (4, 2), Qt.Key_0: (4, 3),
        Qt.Key_M: (4, 4), Qt.Key_K: (4, 5), Qt.Key_O: (4, 6), Qt.Key_N: (4, 7),
        Qt.Key_Plus: (5, 0), Qt.Key_P: (5, 1), Qt.Key_L: (5, 2), Qt.Key_Minus: (5, 3),
        Qt.Key_Period: (5, 4), Qt.Key_Colon: (5, 5), Qt.Key_At: (5, 6), Qt.Key_Comma: (5, 7),
        Qt.Key_Asterisk: (6, 1), Qt.Key_Semicolon: (6, 2), Qt.Key_Home: (6, 3),
        Qt.Key_Equal: (6, 5), Qt.Key_Slash: (6, 7),
        Qt.Key_1: (7, 0), Qt.Key_Control: (7, 2), Qt.Key_2: (7, 3),
        Qt.Key_Space: (7, 4), Qt.Key_Q: (7, 6), Qt.Key_Escape: (7, 7),
    }

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFocusPolicy(Qt.StrongFocus)
        self._shift_lock = False
        self._shift_persistent = False
        self._ctrl_lock = False
        self._cbm_lock = False

        outer = QVBoxLayout(self)
        outer.setContentsMargins(2, 2, 2, 2)
        outer.setSpacing(0)

        # Outer Commodore 64 Breadbin beige enclosure
        case = QFrame()
        case.setObjectName("c64BreadbinCase")
        case.setStyleSheet(
            "QFrame#c64BreadbinCase {"
            "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #CEC4B0, stop:0.12 #C3B8A2, stop:1 #B2A68F);"
            "  border: 2px solid #7E7462;"
            "  border-radius: 10px;"
            "}"
        )
        case_lay = QVBoxLayout(case)
        case_lay.setContentsMargins(10, 4, 10, 6)
        case_lay.setSpacing(5)

        case_lay.addWidget(_BreadbinTopBar())

        # Dark recessed keyboard well inside the Breadbin bezel
        well = QFrame()
        well.setObjectName("c64KeyWell")
        well.setStyleSheet(
            "QFrame#c64KeyWell {"
            "  background-color: #1B1815;"
            "  border: 2px solid #7C7260;"
            "  border-radius: 5px;"
            "}"
        )
        well_lay = QHBoxLayout(well)
        well_lay.setContentsMargins(5, 5, 5, 5)
        well_lay.setSpacing(12)

        # Main 32-unit keyboard grid (1 standard key = 2 units; supports 1.5x and 2x keys cleanly)
        # Tuple: (top_text, front_text, front_color, sc_left_cbm, sc_right_shift, norm, shft, cbm, ctrl, span, kind)
        rows = [
            [
                ("←", "", "", None, None, b"\x5f", b"\x5f", None, None, 2, "key"),
                ("!\n1", "BLK", "#D6CFC4", None, None, b"1", b"!", b"\x81", b"\x90", 2, "key"),
                ("\"\n2", "WHT", "#F8FAFC", None, None, b"2", b"\"", b"\x95", b"\x05", 2, "key"),
                ("#\n3", "RED", "#FCA5A5", None, None, b"3", b"#", b"\x96", b"\x1c", 2, "key"),
                ("$\n4", "CYN", "#67E8F9", None, None, b"4", b"$", b"\x97", b"\x9f", 2, "key"),
                ("%\n5", "PUR", "#D8B4FE", None, None, b"5", b"%", b"\x98", b"\x9c", 2, "key"),
                ("&\n6", "GRN", "#86EFAC", None, None, b"6", b"&", b"\x99", b"\x1e", 2, "key"),
                ("'\n7", "BLU", "#93C5FD", None, None, b"7", b"'", b"\x9a", b"\x1f", 2, "key"),
                ("(\n8", "YEL", "#FDE047", None, None, b"8", b"(", b"\x9b", b"\x9e", 2, "key"),
                (")\n9", "RVS ON", "#D6CFC4", None, None, b"9", b")", None, b"\x12", 2, "key"),
                ("0", "RVS OFF", "#D6CFC4", None, None, b"0", b"0", None, b"\x92", 2, "key"),
                ("+", "", "", 0x66, 0x5B, b"+", b"\xdb", b"\xa6", None, 2, "key"),
                ("-", "", "", 0x5C, 0x5D, b"-", b"\xdd", b"\xdc", None, 2, "key"),
                ("£", "", "", 0x68, 0x69, b"\\", b"\xa9", b"\xa8", None, 2, "key"),
                ("CLR\nHOME", "", "", None, None, b"\x13", b"\x93", None, None, 2, "key"),
                ("INST\nDEL", "", "", None, None, b"\x14", b"\x94", None, None, 2, "key"),
            ],
            [
                ("CTRL", "", "", None, None, None, None, None, None, 3, "ctrl"),
                ("Q", "", "", 0x6B, 0x51, b"Q", b"\xd1", b"\xab", None, 2, "key"),
                ("W", "", "", 0x73, 0x57, b"W", b"\xd7", b"\xb3", None, 2, "key"),
                ("E", "", "", 0x71, 0x45, b"E", b"\xc5", b"\xb1", None, 2, "key"),
                ("R", "", "", 0x72, 0x52, b"R", b"\xd2", b"\xb2", None, 2, "key"),
                ("T", "", "", 0x63, 0x54, b"T", b"\xd4", b"\xa3", None, 2, "key"),
                ("Y", "", "", 0x77, 0x59, b"Y", b"\xd9", b"\xb7", None, 2, "key"),
                ("U", "", "", 0x78, 0x55, b"U", b"\xd5", b"\xb8", None, 2, "key"),
                ("I", "", "", 0x62, 0x49, b"I", b"\xc9", b"\xa2", None, 2, "key"),
                ("O", "", "", 0x79, 0x4F, b"O", b"\xcf", b"\xb9", None, 2, "key"),
                ("P", "", "", 0x6F, 0x50, b"P", b"\xd0", b"\xaf", None, 2, "key"),
                ("@", "", "", 0x64, 0x7A, b"@", b"\xba", b"\xa4", None, 2, "key"),
                ("*", "", "", 0x5F, 0x40, b"*", b"\xc0", b"\xdf", None, 2, "key"),
                ("↑", "π", "#D6CFC4", None, None, b"^", b"\xff", None, None, 2, "key"),
                ("RESTORE", "", "", None, None, b"RESTORE", b"RESTORE", None, None, 3, "restore"),
            ],
            [
                ("RUN\nSTOP", "", "", None, None, b"\x03", b"\x83", None, None, 2, "key"),
                ("SHIFT\nLOCK", "", "", None, None, b"SHIFT_LOCK", b"SHIFT_LOCK", None, None, 2, "shift_lock"),
                ("A", "", "", 0x70, 0x41, b"A", b"\xc1", b"\xb0", None, 2, "key"),
                ("S", "", "", 0x6E, 0x53, b"S", b"\xd3", b"\xae", None, 2, "key"),
                ("D", "", "", 0x6C, 0x44, b"D", b"\xc4", b"\xac", None, 2, "key"),
                ("F", "", "", 0x7B, 0x46, b"F", b"\xc6", b"\xbb", None, 2, "key"),
                ("G", "", "", 0x65, 0x47, b"G", b"\xc7", b"\xa5", None, 2, "key"),
                ("H", "", "", 0x74, 0x48, b"H", b"\xc8", b"\xb4", None, 2, "key"),
                ("J", "", "", 0x75, 0x4A, b"J", b"\xca", b"\xb5", None, 2, "key"),
                ("K", "", "", 0x61, 0x4B, b"K", b"\xcb", b"\xa1", None, 2, "key"),
                ("L", "", "", 0x76, 0x4C, b"L", b"\xcc", b"\xb6", None, 2, "key"),
                ("[\n:", "", "", None, None, b":", b"[", None, None, 2, "key"),
                ("]\n;", "", "", None, None, b";", b"]", None, None, 2, "key"),
                ("=", "", "", None, None, b"=", b"=", None, None, 2, "key"),
                ("RETURN", "", "", None, None, b"\r", b"\r", None, None, 4, "key"),
            ],
            [
                ("C=", "", "", None, None, b"\x0e", b"\x8e", None, None, 2, "commodore"),
                ("SHIFT", "", "", None, None, b"SHIFT", b"SHIFT", None, None, 3, "shift"),
                ("Z", "", "", 0x6D, 0x5A, b"Z", b"\xda", b"\xad", None, 2, "key"),
                ("X", "", "", 0x7D, 0x58, b"X", b"\xd8", b"\xbd", None, 2, "key"),
                ("C", "", "", 0x7C, 0x43, b"C", b"\xc3", b"\xbc", None, 2, "key"),
                ("V", "", "", 0x7E, 0x56, b"V", b"\xd6", b"\xbe", None, 2, "key"),
                ("B", "", "", 0x7F, 0x42, b"B", b"\xc2", b"\xbf", None, 2, "key"),
                ("N", "", "", 0x6A, 0x4E, b"N", b"\xce", b"\xaa", None, 2, "key"),
                ("M", "", "", 0x67, 0x4D, b"M", b"\xcd", b"\xa7", None, 2, "key"),
                ("<\n,", "", "", None, None, b",", b"<", None, None, 2, "key"),
                (">\n.", "", "", None, None, b".", b">", None, None, 2, "key"),
                ("?\n/", "", "", None, None, b"/", b"?", None, None, 2, "key"),
                ("SHIFT", "", "", None, None, b"SHIFT", b"SHIFT", None, None, 3, "shift"),
                ("↑\nCRSR\n↓", "", "", None, None, b"\x11", b"\x91", None, None, 2, "key"),
                ("←\nCRSR\n→", "", "", None, None, b"\x1d", b"\x9d", None, None, 2, "key"),
            ],
        ]

        main_grid = QGridLayout()
        main_grid.setSpacing(2)
        for c in range(32):
            main_grid.setColumnStretch(c, 1)

        self._shift_buttons = []
        self._shift_lock_btn = None
        self._ctrl_btn = None
        self._cbm_btn = None
        self._host_shift_held = False
        self._host_ctrl_held = False
        self._all_keys: list[_BreadbinKey] = []
        self._host_key_buttons: dict[int, list[_BreadbinKey]] = {}

        def _reg_host(qt_key: int, b: _BreadbinKey):
            self._host_key_buttons.setdefault(qt_key, []).append(b)

        for r_idx, row in enumerate(rows):
            col = 0
            for top_txt, front_txt, front_col, sc_l, sc_r, norm, shft, cbm, ctrl_b, span, kind in row:
                has_shift = (norm != shft) or (sc_r is not None) or (front_txt == "π")
                has_cbm = (cbm is not None) or (sc_l is not None)
                has_ctrl = ctrl_b is not None
                btn = _BreadbinKey(
                    top_txt,
                    front_text=front_txt,
                    front_color=front_col or "#D6CFC4",
                    front_sc_left=sc_l,
                    front_sc_right=sc_r,
                    has_shift_fn=has_shift,
                    has_cbm_fn=has_cbm,
                    has_ctrl_fn=has_ctrl,
                    mode_fn=self._active_mode,
                    is_commodore=(kind == "commodore"),
                )
                self._all_keys.append(btn)
                if kind == "shift":
                    btn.setCheckable(True)
                    btn.toggled.connect(self._on_shift_toggled)
                    self._shift_buttons.append(btn)
                    _reg_host(Qt.Key_Shift, btn)
                elif kind == "shift_lock":
                    btn.setCheckable(True)
                    btn.toggled.connect(self._on_shift_lock_toggled)
                    self._shift_lock_btn = btn
                    self._shift_buttons.append(btn)
                elif kind == "ctrl":
                    btn.setCheckable(True)
                    btn.toggled.connect(self._on_ctrl_toggled)
                    self._ctrl_btn = btn
                    _reg_host(Qt.Key_Control, btn)
                elif kind == "commodore":
                    btn.setCheckable(True)
                    btn.toggled.connect(self._on_cbm_toggled)
                    self._cbm_btn = btn
                elif kind == "restore":
                    btn.clicked.connect(self.reset_requested.emit)
                else:
                    clean_lbl = top_txt.replace("\n", " ")
                    btn.clicked.connect(
                        lambda _chk=False, n=norm, s=shft, c=cbm, ct=ctrl_b, lbl=clean_lbl: self._on_virtual_click(
                            n, s, lbl, cbm=c, ctrl=ct
                        )
                    )
                    # Register physical host key -> visual button for press-travel animation
                    if len(top_txt) == 1 and "A" <= top_txt <= "Z":
                        _reg_host(getattr(Qt, f"Key_{top_txt}"), btn)
                    elif norm is not None and len(norm) == 1 and b"0" <= norm <= b"9":
                        _reg_host(getattr(Qt, f"Key_{norm.decode()}"), btn)
                    elif top_txt == "RETURN":
                        _reg_host(Qt.Key_Return, btn)
                        _reg_host(Qt.Key_Enter, btn)
                    elif top_txt == "INST\nDEL":
                        _reg_host(Qt.Key_Backspace, btn)
                        _reg_host(Qt.Key_Delete, btn)
                    elif top_txt == "CLR\nHOME":
                        _reg_host(Qt.Key_Home, btn)
                    elif top_txt == "RUN\nSTOP":
                        _reg_host(Qt.Key_Escape, btn)
                    elif top_txt == "↑\nCRSR\n↓":
                        _reg_host(Qt.Key_Up, btn)
                        _reg_host(Qt.Key_Down, btn)
                    elif top_txt == "←\nCRSR\n→":
                        _reg_host(Qt.Key_Left, btn)
                        _reg_host(Qt.Key_Right, btn)
                main_grid.addWidget(btn, r_idx, col, 1, span)
                col += span

        # Centered long Breadbin SPACE bar
        space_btn = _BreadbinKey("", front_text="", mode_fn=self._active_mode)
        space_btn.setMinimumHeight(34)
        space_btn.clicked.connect(lambda: self._emit_key(b" ", "SPACE"))
        self._all_keys.append(space_btn)
        _reg_host(Qt.Key_Space, space_btn)
        main_grid.addWidget(space_btn, 4, 6, 1, 18)

        well_lay.addLayout(main_grid, 16)

        # Separate right-hand column for f1 / f3 / f5 / f7 taupe function keys
        fn_col = QVBoxLayout()
        fn_col.setSpacing(2)
        fn_keys = [
            ("f 1", "f 2", b"\x85", b"\x89", Qt.Key_F1, Qt.Key_F2),
            ("f 3", "f 4", b"\x86", b"\x8a", Qt.Key_F3, Qt.Key_F4),
            ("f 5", "f 6", b"\x87", b"\x8b", Qt.Key_F5, Qt.Key_F6),
            ("f 7", "f 8", b"\x88", b"\x8c", Qt.Key_F7, Qt.Key_F8),
        ]
        for top_fn, sub_fn, norm_b, shft_b, qk_a, qk_b in fn_keys:
            fbtn = _BreadbinKey(
                top_fn,
                front_text=sub_fn,
                front_color="#E5E0D8",
                has_shift_fn=True,
                mode_fn=self._active_mode,
                is_fn=True,
            )
            fbtn.setMinimumWidth(52)
            fbtn.clicked.connect(
                lambda _chk=False, n=norm_b, s=shft_b, lbl=f"{top_fn}/{sub_fn}": self._on_virtual_click(n, s, lbl)
            )
            self._all_keys.append(fbtn)
            _reg_host(qk_a, fbtn)
            _reg_host(qk_b, fbtn)
            fn_col.addWidget(fbtn)
        fn_col.addStretch(1)
        well_lay.addLayout(fn_col, 1)

        case_lay.addWidget(well)

        # Subtle bottom chassis footer for PETSCII TX telemetry
        footer = QHBoxLayout()
        footer.setContentsMargins(4, 0, 4, 0)
        hint = QLabel("COMMODORE 64 BREADBIN  |  PETSCII + Host Keyboard Mapped")
        hint.setStyleSheet("color: #4A4237; font-weight: bold; font-size: 10px;")
        self.status_lbl = QLabel("Ready — Type on physical keyboard or click keys")
        self.status_lbl.setStyleSheet("color: #1E3A5F; font-weight: bold; font-size: 10px;")
        footer.addWidget(hint)
        footer.addStretch()
        footer.addWidget(self.status_lbl)
        case_lay.addLayout(footer)

        outer.addWidget(case)

    def _active_mode(self) -> str:
        if self._ctrl_lock or self._host_ctrl_held:
            return "ctrl"
        if self._cbm_lock:
            return "cbm"
        if self._shift_lock or self._host_shift_held:
            return "shift"
        return "normal"

    def _refresh_key_modes(self):
        for k in self._all_keys:
            k.update()

    def _on_shift_toggled(self, checked: bool):
        if checked and self._cbm_lock:
            self._on_cbm_toggled(False)
            self._emit_key(b"\x0e", "C=+SHIFT (Charset)")
            checked = False
        self._shift_persistent = False
        self._shift_lock = checked
        for b in self._shift_buttons:
            b.blockSignals(True)
            b.setChecked(checked)
            b.blockSignals(False)
        self._refresh_key_modes()

    def _on_shift_lock_toggled(self, checked: bool):
        self._shift_persistent = checked
        self._shift_lock = checked
        for b in self._shift_buttons:
            b.blockSignals(True)
            b.setChecked(checked)
            b.blockSignals(False)
        self._refresh_key_modes()

    def _on_ctrl_toggled(self, checked: bool):
        self._ctrl_lock = checked
        if self._ctrl_btn is not None:
            self._ctrl_btn.blockSignals(True)
            self._ctrl_btn.setChecked(checked)
            self._ctrl_btn.blockSignals(False)
        self._refresh_key_modes()

    def _on_cbm_toggled(self, checked: bool):
        if checked and self._shift_lock:
            if not self._shift_persistent:
                self._on_shift_toggled(False)
            self._emit_key(b"\x0e", "C=+SHIFT (Charset)")
            checked = False
        self._cbm_lock = checked
        if self._cbm_btn is not None:
            self._cbm_btn.blockSignals(True)
            self._cbm_btn.setChecked(checked)
            self._cbm_btn.blockSignals(False)
        self._refresh_key_modes()

    def _on_virtual_click(
        self,
        norm: bytes,
        shft: bytes,
        label: str,
        cbm: bytes | None = None,
        ctrl: bytes | None = None,
    ):
        if self._ctrl_lock and ctrl is not None:
            payload = ctrl
            self._on_ctrl_toggled(False)
        elif self._cbm_lock and cbm is not None:
            payload = cbm
            self._on_cbm_toggled(False)
        elif self._shift_lock:
            payload = shft
            if not self._shift_persistent:
                self._on_shift_toggled(False)
        else:
            payload = norm
            if self._ctrl_lock:
                self._on_ctrl_toggled(False)
            if self._cbm_lock:
                self._on_cbm_toggled(False)
        self._emit_key(payload, label)

    def _emit_key(self, data: bytes, label: str):
        self.status_lbl.setText(f"PETSCII TX: {label} (0x{data.hex().upper()})")
        self.key_bytes.emit(data)
        self.setFocus()

    def handle_host_key(self, event: QKeyEvent, pressed: bool = True) -> bool:
        """Translate physical host QKeyEvent into C64 PETSCII bytes and CIA1 matrix edges."""
        key = event.key()
        if not event.isAutoRepeat():
            for btn in self._host_key_buttons.get(key, ()):
                btn.setHostPressed(pressed)
            if key == Qt.Key_Shift:
                self._host_shift_held = pressed
                self._refresh_key_modes()
            elif key == Qt.Key_Control:
                self._host_ctrl_held = pressed
                self._refresh_key_modes()
        if key in self._MATRIX_MAP and not event.isAutoRepeat():
            r, c = self._MATRIX_MAP[key]
            self.matrix_key.emit(r, c, pressed)
        if not pressed:
            return key in self._MATRIX_MAP or key in (Qt.Key_Shift, Qt.Key_Control)

        shift = bool(event.modifiers() & Qt.ShiftModifier)
        mapping = {
            Qt.Key_Return: b"\r",
            Qt.Key_Enter: b"\r",
            Qt.Key_Backspace: b"\x14",
            Qt.Key_Delete: b"\x14",
            Qt.Key_Home: b"\x93" if shift else b"\x13",
            Qt.Key_Escape: b"\x03",  # RUN/STOP
            Qt.Key_Down: b"\x11",
            Qt.Key_Up: b"\x91",
            Qt.Key_Right: b"\x1d",
            Qt.Key_Left: b"\x9d",
            Qt.Key_F1: b"\x85",
            Qt.Key_F2: b"\x89",
            Qt.Key_F3: b"\x86",
            Qt.Key_F4: b"\x8a",
            Qt.Key_F5: b"\x87",
            Qt.Key_F6: b"\x8b",
            Qt.Key_F7: b"\x88",
            Qt.Key_F8: b"\x8c",
        }
        if key in mapping:
            self._emit_key(mapping[key], event.text() or f"KEY_{key}")
            return True

        text = event.text()
        if text and len(text) == 1:
            code = ord(text)
            if 0x20 <= code < 0x7F:
                petscii = text.upper().encode("ascii")
                self._emit_key(petscii, f"'{text.upper()}'")
                return True
        return False

    def keyPressEvent(self, event: QKeyEvent):
        if not self.handle_host_key(event, pressed=True):
            super().keyPressEvent(event)

    def keyReleaseEvent(self, event: QKeyEvent):
        if not self.handle_host_key(event, pressed=False):
            super().keyReleaseEvent(event)
