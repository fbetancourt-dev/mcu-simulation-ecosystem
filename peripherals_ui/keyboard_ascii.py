"""Standalone Dual ASCII Keyboard module (drawn virtual keys + physical keyboard mapping)."""

from PySide6.QtCore import Qt, Signal
from PySide6.QtGui import QKeyEvent
from PySide6.QtWidgets import (
    QGridLayout,
    QHBoxLayout,
    QLabel,
    QPushButton,
    QVBoxLayout,
    QWidget,
)


class AsciiKeyboardModule(QWidget):
    """Virtual Datanetics-style Apple I keypad + physical host keyboard passthrough."""

    key_bytes = Signal(bytes)
    reset_requested = Signal()
    clear_screen_requested = Signal()

    KEY_STYLE = (
        "QPushButton {"
        "  background-color: #2B2D30; color: #F2F4F8; border: 1px solid #4A4D52;"
        "  border-radius: 4px; padding: 6px 4px; font-family: 'DejaVu Sans Mono'; font-weight: bold;"
        "}"
        "QPushButton:hover { background-color: #3B3E42; }"
        "QPushButton:pressed { background-color: #1F4E79; }"
    )
    ACTION_STYLE = (
        "QPushButton {"
        "  background-color: #7A2E1D; color: #FFFFFF; border: 1px solid #A44A35;"
        "  border-radius: 4px; padding: 6px 8px; font-family: 'DejaVu Sans Mono'; font-weight: bold;"
        "}"
        "QPushButton:hover { background-color: #933824; }"
    )

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFocusPolicy(Qt.StrongFocus)

        root = QVBoxLayout(self)
        root.setContentsMargins(6, 6, 6, 6)
        root.setSpacing(6)

        header = QHBoxLayout()
        title = QLabel("ASCII KEYBOARD MODULE (Virtual + Host Keyboard Mapped)")
        title.setStyleSheet("color: #A0AAB8; font-weight: bold; font-size: 11px;")
        self.status_lbl = QLabel("Click here or type on physical keyboard")
        self.status_lbl.setStyleSheet("color: #6FCF97; font-size: 11px;")
        header.addWidget(title)
        header.addStretch()
        header.addWidget(self.status_lbl)
        root.addLayout(header)

        rows = [
            [("1", b"1"), ("2", b"2"), ("3", b"3"), ("4", b"4"), ("5", b"5"),
             ("6", b"6"), ("7", b"7"), ("8", b"8"), ("9", b"9"), ("0", b"0"),
             (":", b":"), ("-", b"-"), ("BS (_)", b"\x08"), ("ESC", b"\x1b")],
            [("Q", b"Q"), ("W", b"W"), ("E", b"E"), ("R", b"R"), ("T", b"T"),
             ("Y", b"Y"), ("U", b"U"), ("I", b"I"), ("O", b"O"), ("P", b"P"),
             ("@", b"@"), ("/", b"/"), ("RETURN", b"\r")],
            [("A", b"A"), ("S", b"S"), ("D", b"D"), ("F", b"F"), ("G", b"G"),
             ("H", b"H"), ("J", b"J"), ("K", b"K"), ("L", b"L"), (";", b";"),
             (".", b"."), ("BELL (^G)", b"\x07")],
            [("Z", b"Z"), ("X", b"X"), ("C", b"C"), ("V", b"V"), ("B", b"B"),
             ("N", b"N"), ("M", b"M"), (",", b","), ("SPACE", b" ")],
        ]

        grid = QGridLayout()
        grid.setSpacing(4)
        for r_idx, row in enumerate(rows):
            col = 0
            for label, payload in row:
                btn = QPushButton(label)
                btn.setFocusPolicy(Qt.NoFocus)
                btn.setStyleSheet(self.KEY_STYLE)
                span = 3 if label == "SPACE" else (2 if label in ("RETURN", "BELL (^G)", "BS (_)") else 1)
                btn.clicked.connect(lambda _chk=False, data=payload, lbl=label: self._emit_key(data, lbl))
                grid.addWidget(btn, r_idx, col, 1, span)
                col += span

        # Hardware buttons on bottom-right
        clr_btn = QPushButton("CLR SCR")
        clr_btn.setFocusPolicy(Qt.NoFocus)
        clr_btn.setStyleSheet(self.ACTION_STYLE)
        clr_btn.clicked.connect(self.clear_screen_requested.emit)
        grid.addWidget(clr_btn, 3, 11, 1, 2)

        rst_btn = QPushButton("RESET")
        rst_btn.setFocusPolicy(Qt.NoFocus)
        rst_btn.setStyleSheet(self.ACTION_STYLE)
        rst_btn.clicked.connect(self.reset_requested.emit)
        grid.addWidget(rst_btn, 3, 13, 1, 2)

        root.addLayout(grid)

    def _emit_key(self, data: bytes, label: str):
        self.status_lbl.setText(f"TX: {label} ({data.hex().upper()})")
        self.key_bytes.emit(data)
        self.setFocus()

    def handle_host_key(self, event: QKeyEvent) -> bool:
        """Translate a physical host QKeyEvent into ASCII bytes."""
        key = event.key()
        if key in (Qt.Key_Return, Qt.Key_Enter):
            self._emit_key(b"\r", "HOST RET")
            return True
        if key in (Qt.Key_Backspace, Qt.Key_Delete):
            self._emit_key(b"\x08", "HOST BS")
            return True
        if key == Qt.Key_Escape:
            self._emit_key(b"\x1b", "HOST ESC")
            return True
        if (event.modifiers() & Qt.ControlModifier) and key == Qt.Key_G:
            self._emit_key(b"\x07", "HOST ^G")
            return True
        text = event.text()
        if text and len(text) == 1:
            code = ord(text)
            if 0x20 <= code < 0x7F:
                upper = text.upper().encode("ascii")
                self._emit_key(upper, f"HOST '{text.upper()}'")
                return True
        return False

    def keyPressEvent(self, event: QKeyEvent):
        if not self.handle_host_key(event):
            super().keyPressEvent(event)
