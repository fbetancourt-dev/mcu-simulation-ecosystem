"""Standalone Parallel Port Pin Tabulator & Data Monitor (Centronics D0-D7 + Control)."""

from PySide6.QtCore import Qt, Signal, Slot
from PySide6.QtWidgets import (
    QGridLayout,
    QHBoxLayout,
    QLabel,
    QLineEdit,
    QPlainTextEdit,
    QPushButton,
    QVBoxLayout,
    QWidget,
)


class ParallelPortMonitorModule(QWidget):
    """Tabulates live D0-D7 + STROBE/ACK/BUSY pins and allows injecting input byte."""

    input_byte_injected = Signal(int)

    def __init__(self, title: str = "PARALLEL PORT MONITOR (D0–D7 + STROBE/ACK/BUSY)", parent=None):
        super().__init__(parent)
        root = QVBoxLayout(self)
        root.setContentsMargins(6, 6, 6, 6)
        root.setSpacing(6)

        hdr = QLabel(title)
        hdr.setStyleSheet("color: #FCD34D; font-weight: bold; font-size: 11px;")
        root.addWidget(hdr)

        # Pin table (D7..D0 + STROBE, ACK, BUSY)
        pin_grid = QGridLayout()
        pin_grid.setSpacing(4)
        self._pin_leds = {}
        pins = ["D7", "D6", "D5", "D4", "D3", "D2", "D1", "D0", "STB", "ACK", "BSY"]
        for idx, name in enumerate(pins):
            lbl = QLabel(name)
            lbl.setAlignment(Qt.AlignCenter)
            lbl.setStyleSheet("color: #9CA3AF; font-family: 'DejaVu Sans Mono'; font-size: 10px;")
            led = QLabel("0")
            led.setAlignment(Qt.AlignCenter)
            led.setFixedSize(28, 22)
            led.setStyleSheet(
                "background: #1F2937; color: #6B7280; border: 1px solid #374151;"
                " font-family: 'DejaVu Sans Mono'; font-weight: bold; border-radius: 3px;"
            )
            pin_grid.addWidget(lbl, 0, idx)
            pin_grid.addWidget(led, 1, idx)
            self._pin_leds[name] = led
        root.addLayout(pin_grid)

        self.byte_lbl = QLabel("Last Latched Byte: 0x00 (00000000)")
        self.byte_lbl.setStyleSheet("color: #E5E7EB; font-family: 'DejaVu Sans Mono'; font-size: 11px;")
        root.addWidget(self.byte_lbl)

        self.capture = QPlainTextEdit()
        self.capture.setReadOnly(True)
        self.capture.setMaximumHeight(90)
        self.capture.setStyleSheet(
            "background: #0D1117; color: #FDE68A; font-family: 'DejaVu Sans Mono'; font-size: 11px;"
            " border: 1px solid #30363D;"
        )
        root.addWidget(self.capture)

        inj_bar = QHBoxLayout()
        self.hex_in = QLineEdit()
        self.hex_in.setPlaceholderText("Input hex byte (e.g. 5A)...")
        self.hex_in.setMaximumWidth(180)
        self.hex_in.setStyleSheet("background: #161B22; color: #F0F6FC; padding: 3px; border: 1px solid #30363D;")
        inj_btn = QPushButton("Drive Input Pins")
        inj_btn.setFocusPolicy(Qt.NoFocus)
        inj_btn.clicked.connect(self._on_inject)
        inj_bar.addWidget(self.hex_in)
        inj_bar.addWidget(inj_btn)
        inj_bar.addStretch()
        root.addLayout(inj_bar)

    def _on_inject(self):
        raw = self.hex_in.text().strip().replace("0x", "").replace("$", "")
        if not raw:
            return
        try:
            val = int(raw, 16) & 0xFF
            self.update_pins(val, strobe=False, ack=True, busy=False, append_char=False)
            self.input_byte_injected.emit(val)
        except ValueError:
            pass

    @Slot(int, bool, bool, bool, bool)
    def update_pins(self, data: int, strobe: bool = True, ack: bool = False, busy: bool = False, append_char: bool = True):
        data &= 0xFF
        for bit in range(8):
            state = (data >> bit) & 1
            led = self._pin_leds[f"D{bit}"]
            led.setText(str(state))
            if state:
                led.setStyleSheet(
                    "background: #065F46; color: #6EE7B7; border: 1px solid #10B981;"
                    " font-family: 'DejaVu Sans Mono'; font-weight: bold; border-radius: 3px;"
                )
            else:
                led.setStyleSheet(
                    "background: #1F2937; color: #6B7280; border: 1px solid #374151;"
                    " font-family: 'DejaVu Sans Mono'; font-weight: bold; border-radius: 3px;"
                )
        for name, val in (("STB", strobe), ("ACK", ack), ("BSY", busy)):
            led = self._pin_leds[name]
            led.setText("1" if val else "0")
            led.setStyleSheet(
                "background: #92400E; color: #FDE68A; border: 1px solid #F59E0B; border-radius: 3px; font-weight: bold;"
                if val else
                "background: #1F2937; color: #6B7280; border: 1px solid #374151; border-radius: 3px; font-weight: bold;"
            )
        self.byte_lbl.setText(f"Last Latched Byte: 0x{data:02X} ({data:08b})")
        if append_char and (data in (0x0A, 0x0D) or 0x20 <= data < 0x7F):
            ch = "\n" if data == 0x0D else chr(data)
            cursor = self.capture.textCursor()
            cursor.movePosition(cursor.MoveOperation.End)
            cursor.insertText(ch)
            self.capture.setTextCursor(cursor)
