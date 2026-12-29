"""Standalone Serial Console UI module (connectable to ACIA / Super Serial Card / UART)."""

from PySide6.QtCore import Qt, Signal, Slot
from PySide6.QtWidgets import (
    QCheckBox,
    QHBoxLayout,
    QLabel,
    QLineEdit,
    QPlainTextEdit,
    QPushButton,
    QVBoxLayout,
    QWidget,
)


class SerialConsoleModule(QWidget):
    """Independent serial terminal for inspecting TX/RX streams and sending serial data."""

    tx_bytes = Signal(bytes)

    def __init__(self, title: str = "SERIAL CONSOLE (RS-232 / ACIA)", parent=None):
        super().__init__(parent)
        root = QVBoxLayout(self)
        root.setContentsMargins(6, 6, 6, 6)
        root.setSpacing(4)

        hdr = QHBoxLayout()
        lbl = QLabel(title)
        lbl.setStyleSheet("color: #93C5FD; font-weight: bold; font-size: 11px;")
        hdr.addWidget(lbl)
        hdr.addStretch()

        self.hex_chk = QCheckBox("Hex View")
        self.hex_chk.setFocusPolicy(Qt.NoFocus)
        self.hex_chk.setStyleSheet("color: #D0D6E0; font-size: 11px;")
        hdr.addWidget(self.hex_chk)

        clr_btn = QPushButton("Clear")
        clr_btn.setFocusPolicy(Qt.NoFocus)
        clr_btn.clicked.connect(lambda: self.log.clear())
        hdr.addWidget(clr_btn)
        root.addLayout(hdr)

        self.log = QPlainTextEdit()
        self.log.setReadOnly(True)
        self.log.setStyleSheet(
            "background: #0D1117; color: #C9D1D9; font-family: 'DejaVu Sans Mono'; font-size: 11px;"
            " border: 1px solid #30363D;"
        )
        root.addWidget(self.log)

        tx_bar = QHBoxLayout()
        self.tx_input = QLineEdit()
        self.tx_input.setPlaceholderText("Type serial TX string and press Enter...")
        self.tx_input.setStyleSheet(
            "background: #161B22; color: #F0F6FC; font-family: 'DejaVu Sans Mono'; padding: 4px;"
            " border: 1px solid #30363D;"
        )
        self.tx_input.returnPressed.connect(self._send_line)
        tx_bar.addWidget(self.tx_input)

        send_btn = QPushButton("Send CR")
        send_btn.setFocusPolicy(Qt.NoFocus)
        send_btn.clicked.connect(self._send_line)
        tx_bar.addWidget(send_btn)
        root.addLayout(tx_bar)

    def _send_line(self):
        txt = self.tx_input.text()
        self.tx_input.clear()
        self.tx_bytes.emit((txt + "\r").encode("ascii", errors="replace"))

    @Slot(bytes)
    def feed_rx(self, data: bytes):
        if self.hex_chk.isChecked():
            text = " ".join(f"{b:02X}" for b in data) + " "
        else:
            text = data.decode("latin1", errors="replace").replace("\r", "\n")
        cursor = self.log.textCursor()
        cursor.movePosition(cursor.MoveOperation.End)
        cursor.insertText(text)
        self.log.setTextCursor(cursor)
        self.log.ensureCursorVisible()
