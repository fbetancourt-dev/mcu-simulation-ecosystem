#!/usr/bin/python3
"""
Apple I Modular Workstation GUI (Renode + PySide6).
Interconnects swappable CPU cores (Mos6502 / W65c02s) and MC6821 PIA
with independent Display (40x24), Dual Keyboard, and System Audio modules.
"""

import os
import sys
from pathlib import Path

from PySide6.QtCore import Qt, QTimer
from PySide6.QtGui import QKeyEvent
from PySide6.QtWidgets import (
    QApplication,
    QComboBox,
    QHBoxLayout,
    QLabel,
    QMainWindow,
    QPushButton,
    QVBoxLayout,
    QWidget,
)

REPO_ROOT = Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from peripherals_ui import (  # noqa: E402
    AsciiKeyboardModule,
    AudioSpeakerModule,
    CompositeDisplay40x24,
    RenodeCpuBridge,
)


CPU_PROFILES = {
    "MOS 6502 (NMOS)": {
        "cpu_class": "CPU.Mos6502",
        "cpu_type": "mos6502",
        "includes": [
            "targets/mos_6502/core/Mos6502.cs",
            "targets/mos_6502/apple1/Mc6821Pia.cs",
        ],
    },
    "WDC W65C02S (CMOS)": {
        "cpu_class": "CPU.W65c02s",
        "cpu_type": "w65c02s",
        "includes": [
            "targets/mos_6502/core/Mos6502.cs",
            "targets/mos_6502/core/W65c02s.cs",
            "targets/mos_6502/apple1/Mc6821Pia.cs",
        ],
    },
}


class Apple1Workstation(QMainWindow):
    def __init__(self, initial_cpu: str = "MOS 6502 (NMOS)"):
        super().__init__()
        self.setWindowTitle("Apple I Modular Simulator — Swappable CPU & Peripherals")
        self.setStyleSheet("background-color: #16181D; color: #E5E7EB;")
        self.resize(820, 760)

        central = QWidget()
        self.setCentralWidget(central)
        layout = QVBoxLayout(central)
        layout.setContentsMargins(10, 10, 10, 10)
        layout.setSpacing(8)

        # Top control & interconnect bar
        top_bar = QHBoxLayout()
        top_bar.addWidget(QLabel("CPU Core:"))
        self.cpu_combo = QComboBox()
        self.cpu_combo.setFocusPolicy(Qt.NoFocus)
        self.cpu_combo.addItems(list(CPU_PROFILES.keys()))
        self.cpu_combo.setCurrentText(initial_cpu)
        self.cpu_combo.setStyleSheet(
            "QComboBox { background: #23262E; color: #F9FAFB; border: 1px solid #3B404C; padding: 4px 8px; }"
        )
        self.cpu_combo.currentTextChanged.connect(self._boot_selected_cpu)
        top_bar.addWidget(self.cpu_combo)

        self.status_lbl = QLabel("Initializing...")
        self.status_lbl.setStyleSheet("color: #6FCF97; font-family: 'DejaVu Sans Mono'; font-size: 11px;")
        top_bar.addWidget(self.status_lbl, stretch=1)

        dump_btn = QPushButton("Demo: Dump ROM")
        dump_btn.setFocusPolicy(Qt.NoFocus)
        dump_btn.setStyleSheet(
            "QPushButton { background: #1F4E79; color: white; border-radius: 4px; padding: 5px 10px; font-weight: bold; }"
        )
        dump_btn.clicked.connect(lambda: self.bridge.send_uart(b"FF00.FF1F\r"))
        top_bar.addWidget(dump_btn)

        prog_btn = QPushButton("Demo: Run 6502 + Bell")
        prog_btn.setFocusPolicy(Qt.NoFocus)
        prog_btn.setStyleSheet(
            "QPushButton { background: #2E6B47; color: white; border-radius: 4px; padding: 5px 10px; font-weight: bold; }"
        )
        prog_btn.clicked.connect(self._run_hello_bell_program)
        top_bar.addWidget(prog_btn)

        game_btn = QPushButton("Demo: Codebreaker (Game)")
        game_btn.setFocusPolicy(Qt.NoFocus)
        game_btn.setStyleSheet(
            "QPushButton { background: #7A2E1D; color: white; border-radius: 4px; padding: 5px 10px; font-weight: bold; }"
        )
        game_btn.clicked.connect(self._run_codebreaker_game)
        top_bar.addWidget(game_btn)

        layout.addLayout(top_bar)

        # Independent peripheral modules
        self.display = CompositeDisplay40x24(phosphor_color="#33FF66")
        self.speaker = AudioSpeakerModule()
        self.keyboard = AsciiKeyboardModule()
        self.bridge = RenodeCpuBridge(REPO_ROOT, self)

        # Interconnect modules via signals
        self.bridge.uart_rx.connect(self.display.feed_bytes)
        self.bridge.status_changed.connect(self.status_lbl.setText)
        self.display.bell_triggered.connect(self.speaker.play_bell)
        self.keyboard.key_bytes.connect(self.bridge.send_uart)
        self.keyboard.reset_requested.connect(self._on_reset)
        self.keyboard.clear_screen_requested.connect(self.display.clear_screen)

        layout.addWidget(self.display, stretch=3)
        layout.addWidget(self.speaker)
        layout.addWidget(self.keyboard, stretch=2)

        self._boot_selected_cpu(initial_cpu)

    def _boot_selected_cpu(self, profile_name: str):
        prof = CPU_PROFILES[profile_name]
        self.display.clear_screen()
        self.bridge.start(
            cpu_class=prof["cpu_class"],
            cpu_type=prof["cpu_type"],
            cs_includes=prof["includes"],
            rom_path="demos/apple1_mos6502_demo/build/wozmon.bin",
            rom_addr=0xFF00,
        )

    def _on_reset(self):
        self.display.clear_screen()
        self.bridge.reset_machine()

    def _run_hello_bell_program(self):
        # 6502 machine code at $0300: prints "OK!" + BEL (0x07) via ECHO ($FFEF) and returns to Woz Monitor ($FF1F)
        cmd = b"0300: A9 4F 20 EF FF A9 4B 20 EF FF A9 21 20 EF FF A9 07 20 EF FF 4C 1F FF\r"
        self.bridge.send_uart(cmd)
        QTimer.singleShot(250, lambda: self.bridge.send_uart(b"0300R\r"))

    def _run_codebreaker_game(self):
        self.display.clear_screen()
        self.bridge.load_binary("demos/apple1_mos6502_demo/games/codebreaker.8k.bin", 0x0280)
        QTimer.singleShot(350, lambda: self.bridge.send_uart(b"280R\r"))

    def keyPressEvent(self, event: QKeyEvent):
        if not self.keyboard.handle_host_key(event):
            super().keyPressEvent(event)

    def closeEvent(self, event):
        self.bridge.stop()
        self.speaker.cleanup()
        super().closeEvent(event)


def main():
    os.chdir(REPO_ROOT)
    app = QApplication(sys.argv)
    win = Apple1Workstation()
    win.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
