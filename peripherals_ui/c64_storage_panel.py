"""Standalone Commodore 64 Storage & Expansion UI (1541 Disk Drive, 1530 Datasette, Cartridge)."""

from PySide6.QtCore import Qt, Signal
from PySide6.QtWidgets import (
    QFileDialog,
    QGroupBox,
    QHBoxLayout,
    QLabel,
    QPushButton,
    QVBoxLayout,
    QWidget,
)


class C64StoragePanelModule(QWidget):
    """Modular UI block for C64 1541 Disk Drive, 1530 Datasette, and Cartridge Port."""

    d64_selected = Signal(str)
    tap_selected = Signal(str)
    datasette_play_toggled = Signal(bool)
    cart_selected = Signal(str)

    def __init__(self, parent=None):
        super().__init__(parent)
        root = QVBoxLayout(self)
        root.setContentsMargins(6, 6, 6, 6)
        root.setSpacing(8)

        # 1. Commodore 1541 Floppy Drive
        d_box = QGroupBox("COMMODORE 1541 DISK DRIVE (IEC #8)")
        d_box.setStyleSheet("QGroupBox { color: #FCD34D; font-weight: bold; border: 1px solid #30363D; padding-top: 12px; }")
        d_lay = QHBoxLayout(d_box)
        self.d64_lbl = QLabel("No .d64 disk mounted | Track: 18")
        self.d64_lbl.setStyleSheet("color: #E5E7EB; font-family: 'DejaVu Sans Mono'; font-size: 11px;")
        d_btn = QPushButton("Mount .D64")
        d_btn.setFocusPolicy(Qt.NoFocus)
        d_btn.clicked.connect(self._pick_d64)
        d_lay.addWidget(self.d64_lbl, stretch=1)
        d_lay.addWidget(d_btn)
        root.addWidget(d_box)

        # 2. Commodore 1530 Datasette
        t_box = QGroupBox("COMMODORE 1530 DATASETTE (C2N)")
        t_box.setStyleSheet("QGroupBox { color: #93C5FD; font-weight: bold; border: 1px solid #30363D; padding-top: 12px; }")
        t_lay = QHBoxLayout(t_box)
        self.tap_lbl = QLabel("No .tap tape | STOP")
        self.tap_lbl.setStyleSheet("color: #E5E7EB; font-family: 'DejaVu Sans Mono'; font-size: 11px;")
        t_btn = QPushButton("Insert .TAP")
        t_btn.setFocusPolicy(Qt.NoFocus)
        t_btn.clicked.connect(self._pick_tap)
        self.play_btn = QPushButton("PLAY")
        self.play_btn.setCheckable(True)
        self.play_btn.setFocusPolicy(Qt.NoFocus)
        self.play_btn.toggled.connect(self._on_play)
        t_lay.addWidget(self.tap_lbl, stretch=1)
        t_lay.addWidget(t_btn)
        t_lay.addWidget(self.play_btn)
        root.addWidget(t_box)

        # 3. Expansion Cartridge Port
        c_box = QGroupBox("EXPANSION CARTRIDGE PORT (44-PIN)")
        c_box.setStyleSheet("QGroupBox { color: #A7F3D0; font-weight: bold; border: 1px solid #30363D; padding-top: 12px; }")
        c_lay = QHBoxLayout(c_box)
        self.cart_lbl = QLabel("Empty Slot (EXROM=1, GAME=1)")
        self.cart_lbl.setStyleSheet("color: #E5E7EB; font-family: 'DejaVu Sans Mono'; font-size: 11px;")
        c_btn = QPushButton("Load .BIN/.CRT")
        c_btn.setFocusPolicy(Qt.NoFocus)
        c_btn.clicked.connect(self._pick_cart)
        c_lay.addWidget(self.cart_lbl, stretch=1)
        c_lay.addWidget(c_btn)
        root.addWidget(c_box)
        root.addStretch()

    def _pick_d64(self):
        fn, _ = QFileDialog.getOpenFileName(self, "Select C64 Disk Image", "", "D64 Images (*.d64);;All Files (*)")
        if fn:
            self.d64_lbl.setText(f"Mounted: {fn.split('/')[-1]} | Track: 18")
            self.d64_selected.emit(fn)

    def _pick_tap(self):
        fn, _ = QFileDialog.getOpenFileName(self, "Select C64 Tape Image", "", "TAP Images (*.tap);;All Files (*)")
        if fn:
            self.tap_lbl.setText(f"Tape: {fn.split('/')[-1]}")
            self.tap_selected.emit(fn)

    def _on_play(self, pressed: bool):
        self.play_btn.setText("PLAYING" if pressed else "PLAY")
        self.datasette_play_toggled.emit(pressed)

    def _pick_cart(self):
        fn, _ = QFileDialog.getOpenFileName(self, "Select C64 Cartridge", "", "Cartridges (*.bin *.crt);;All Files (*)")
        if fn:
            self.cart_lbl.setText(f"Cart: {fn.split('/')[-1]} (EXROM=0)")
            self.cart_selected.emit(fn)
