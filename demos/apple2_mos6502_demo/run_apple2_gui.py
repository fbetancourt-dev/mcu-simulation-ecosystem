#!/usr/bin/python3
"""
Apple II+ / IIe Modular Workstation GUI (Renode + PySide6).
Interconnects swappable CPUs (Mos6502 / W65c02s) and Apple II ROMs (Applesoft / Integer BASIC)
with independent Video (Text/Lo-Res/Hi-Res), Dual Keyboard, Audio Speaker,
Super Serial Console, Parallel Port Pin Tabulator, and Joystick/Game I/O.
"""

import os
import re
import socket
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

from PySide6.QtCore import QObject, Qt, QTimer, Signal, Slot
from PySide6.QtGui import QKeyEvent
from PySide6.QtWidgets import (
    QApplication,
    QComboBox,
    QGroupBox,
    QHBoxLayout,
    QLabel,
    QMainWindow,
    QPushButton,
    QSlider,
    QTabWidget,
    QVBoxLayout,
    QWidget,
)

REPO_ROOT = Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from peripherals_ui import (  # noqa: E402
    Apple2VideoModule,
    AsciiKeyboardModule,
    AudioSpeakerModule,
    ParallelPortMonitorModule,
    SerialConsoleModule,
)


CPU_PROFILES = {
    "MOS 6502 (NMOS)": ("CPU.Mos6502", "mos6502"),
    "WDC W65C02S (CMOS)": ("CPU.W65c02s", "w65c02s"),
}

ROM_PROFILES = {
    "Applesoft BASIC (Autostart)": ("demos/apple2_mos6502_demo/roms/apple2-asoft-auto.rom", 0),
    "Integer BASIC (Autostart)": ("demos/apple2_mos6502_demo/roms/apple2-int-auto.rom", 0x1000),
}


class Apple2RenodeBridge(QObject):
    """Decoupled Renode transport for Apple II: Video RAM polling, Keyboard, Serial, Parallel, Joystick."""

    video_updated = Signal(bytes, bool, bool, bool, bool)
    serial_rx = Signal(bytes)
    speaker_bell = Signal()
    parallel_updated = Signal(int, bool, bool, bool, bool)
    status_changed = Signal(str)

    def __init__(self, repo_root: Path, parent=None):
        super().__init__(parent)
        self.repo_root = Path(repo_root)
        self.renode_bin = self._find_renode()
        self._proc = None
        self._mon_sock = None
        self._kbd_sock = None
        self._ssc_sock = None
        self._tmpdir = None
        self._stop = threading.Event()
        self._mon_lock = threading.Lock()
        self._last_strobe_count = 0

    @staticmethod
    def _find_renode() -> str:
        for c in (Path.home() / ".local/bin/renode", Path.home() / "Applications/renode/renode"):
            if c.exists():
                return str(c)
        return "renode"

    @staticmethod
    def _free_port() -> int:
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            return s.getsockname()[1]

    @staticmethod
    def _wait_port(port: int, timeout: float = 20.0) -> socket.socket:
        dl = time.time() + timeout
        while time.time() < dl:
            try:
                return socket.create_connection(("127.0.0.1", port), timeout=1.0)
            except OSError:
                time.sleep(0.1)
        raise TimeoutError(f"Port {port} timeout")

    def _mon_cmd(self, cmd: str) -> str:
        with self._mon_lock:
            if not self._mon_sock:
                return ""
            self._mon_sock.settimeout(0.03)
            while True:
                try:
                    if not self._mon_sock.recv(4096):
                        break
                except socket.timeout:
                    break
                except OSError:
                    return ""
            try:
                self._mon_sock.sendall((cmd + "\n").encode("ascii"))
            except OSError:
                return ""
            self._mon_sock.settimeout(0.15)
            buf = ""
            dl = time.time() + 2.0
            while time.time() < dl:
                try:
                    chunk = self._mon_sock.recv(8192)
                    if chunk:
                        buf += chunk.decode("latin1", errors="replace")
                        if "(Apple-II)" in buf:
                            return buf
                except socket.timeout:
                    continue
                except OSError:
                    break
            return buf

    def start(self, cpu_class: str, cpu_type: str, rom_rel: str, rom_offset: int):
        self.stop()
        self._stop.clear()
        self._tmpdir = tempfile.TemporaryDirectory()
        mon_p = self._free_port()
        kbd_p = self._free_port()
        ssc_p = self._free_port()

        repl_p = Path(self._tmpdir.name) / "apple2.repl"
        repl_p.write_text(
            f'cpu: {cpu_class} @ sysbus\n'
            f'    cpuType: "{cpu_type}"\n\n'
            f'ram: Memory.MappedMemory @ sysbus 0x0000\n'
            f'    size: 0xC000\n\n'
            f'io: Miscellaneous.Apple2Io @ sysbus 0xC000\n\n'
            f'langCardCtrl: Memory.Apple2LanguageCardControl @ sysbus 0xC080\n'
            f'    card: langCard\n\n'
            f'parallel: Miscellaneous.Apple2ParallelCard @ sysbus 0xC090\n\n'
            f'serial: UART.Apple2SuperSerial @ sysbus 0xC0A8\n\n'
            f'disk2: Storage.Apple2DiskII @ sysbus 0xC0E0\n\n'
            f'disk2Rom: Memory.MappedMemory @ sysbus 0xC600\n'
            f'    size: 0x0100\n\n'
            f'langCard: Memory.Apple2LanguageCard @ sysbus 0xD000\n',
            encoding="utf-8",
        )

        resc_p = Path(self._tmpdir.name) / "boot.resc"
        resc_p.write_text(
            f'using sysbus\n'
            f'mach create "Apple-II"\n'
            f'include @targets/mos_6502/core/Mos6502.cs\n'
            f'include @targets/mos_6502/core/W65c02s.cs\n'
            f'include @targets/mos_6502/apple2/Apple2Io.cs\n'
            f'include @targets/mos_6502/apple2/Apple2LanguageCard.cs\n'
            f'include @targets/mos_6502/apple2/Apple2ParallelCard.cs\n'
            f'include @targets/mos_6502/apple2/Apple2SuperSerial.cs\n'
            f'include @targets/mos_6502/apple2/Apple2DiskII.cs\n'
            f'machine LoadPlatformDescription @{repl_p}\n'
            f'sysbus.langCard LoadRomFromFile @{rom_rel} {rom_offset}\n'
            f'emulation CreateServerSocketTerminal {kbd_p} "apple2_kbd" false\n'
            f'connector Connect io apple2_kbd\n'
            f'emulation CreateServerSocketTerminal {ssc_p} "apple2_ssc" false\n'
            f'connector Connect serial apple2_ssc\n',
            encoding="utf-8",
        )

        self.status_changed.emit(f"Starting Apple II ({cpu_type})...")
        self._proc = subprocess.Popen(
            [self.renode_bin, "--disable-xwt", "--port", str(mon_p), "-e", f"include @{resc_p}; start"],
            cwd=str(self.repo_root),
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )

        def _worker():
            try:
                self._mon_sock = self._wait_port(mon_p)
                self._kbd_sock = self._wait_port(kbd_p)
                self._ssc_sock = self._wait_port(ssc_p)
                self._kbd_sock.settimeout(0.05)
                self._ssc_sock.settimeout(0.05)
                self.status_changed.emit(f"ONLINE: {cpu_type} @ 1.02 MHz | BASIC + LangCard + SSC + Parallel + Game I/O")

                last_poll = 0.0
                ram_buf = bytearray(65536)
                while not self._stop.is_set():
                    for sock, cb in ((self._kbd_sock, self._on_kbd_rx), (self._ssc_sock, self.serial_rx.emit)):
                        try:
                            chunk = sock.recv(4096)
                            if chunk:
                                cb(chunk)
                        except socket.timeout:
                            pass
                        except OSError:
                            pass

                    now = time.time()
                    if now - last_poll >= 0.12:
                        last_poll = now
                        txt = "True" in self._mon_cmd("sysbus.io TextMode")
                        mix = "True" in self._mon_cmd("sysbus.io MixedMode")
                        pg2 = "True" in self._mon_cmd("sysbus.io Page2")
                        hir = "True" in self._mon_cmd("sysbus.io HiResMode")

                        base = 0x0800 if pg2 else 0x0400
                        dump = self._mon_cmd(f"sysbus ReadBytes 0x{base:04X} 1024")
                        vals = [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{2})(?=[\s,\]])", dump)]
                        if len(vals) >= 1024:
                            ram_buf[base : base + 1024] = bytes(vals[:1024])

                        if not txt and hir:
                            hbase = 0x4000 if pg2 else 0x2000
                            hdump = self._mon_cmd(f"sysbus ReadBytes 0x{hbase:04X} 8192")
                            hvals = [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{2})(?=[\s,\]])", hdump)]
                            if len(hvals) >= 8192:
                                ram_buf[hbase : hbase + 8192] = bytes(hvals[:8192])

                        self.video_updated.emit(bytes(ram_buf), txt, mix, pg2, hir)

                        par_cnt_out = self._mon_cmd("sysbus.parallel StrobeCount")
                        m = re.search(r"0x([0-9A-Fa-f]+)", par_cnt_out)
                        cnt = int(m.group(1), 16) if m else 0
                        if cnt != self._last_strobe_count:
                            self._last_strobe_count = cnt
                            d_out = self._mon_cmd("sysbus.parallel DataOut")
                            dm = re.search(r"0x([0-9A-Fa-f]{2})", d_out)
                            val = int(dm.group(1), 16) if dm else 0
                            self.parallel_updated.emit(val, True, True, False, True)
            except Exception as exc:
                self.status_changed.emit(f"Bridge error: {exc}")

        threading.Thread(target=_worker, daemon=True).start()

    def _on_kbd_rx(self, data: bytes):
        if b"\x07" in data:
            self.speaker_bell.emit()

    @Slot(bytes)
    def send_key(self, data: bytes):
        if self._kbd_sock:
            try:
                self._kbd_sock.sendall(data)
            except OSError:
                pass

    @Slot(bytes)
    def send_serial(self, data: bytes):
        if self._ssc_sock:
            try:
                self._ssc_sock.sendall(data)
            except OSError:
                pass

    @Slot(int)
    def inject_parallel(self, val: int):
        self._mon_cmd(f"sysbus.parallel DataIn {val & 0xFF}")

    def set_joystick(self, pdl0: int, pdl1: int, btn0: bool, btn1: bool):
        self._mon_cmd(f"sysbus.io Paddle0 {pdl0}; sysbus.io Paddle1 {pdl1}; sysbus.io Button0 {str(btn0).lower()}; sysbus.io Button1 {str(btn1).lower()}")

    def reset_machine(self):
        self._mon_cmd("machine Reset; start")

    def stop(self):
        self._stop.set()
        for s in (self._kbd_sock, self._ssc_sock, self._mon_sock):
            if s:
                try:
                    s.close()
                except OSError:
                    pass
        self._kbd_sock = self._ssc_sock = self._mon_sock = None
        if self._proc:
            self._proc.terminate()
            try:
                self._proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                self._proc.kill()
            self._proc = None
        if self._tmpdir:
            self._tmpdir.cleanup()
            self._tmpdir = None


class Apple2Workstation(QMainWindow):
    def __init__(self):
        super().__init__()
        self.setWindowTitle("Apple II+ / IIe Modular Workstation — Swappable CPU, BASIC, Serial, Parallel & Game I/O")
        self.setStyleSheet("background-color: #16181D; color: #E5E7EB;")
        self.resize(1120, 790)

        central = QWidget()
        self.setCentralWidget(central)
        root = QVBoxLayout(central)
        root.setContentsMargins(10, 10, 10, 10)
        root.setSpacing(8)

        # Top control bar
        top = QHBoxLayout()
        top.addWidget(QLabel("CPU:"))
        self.cpu_combo = QComboBox()
        self.cpu_combo.setFocusPolicy(Qt.NoFocus)
        self.cpu_combo.addItems(list(CPU_PROFILES.keys()))
        top.addWidget(self.cpu_combo)

        top.addWidget(QLabel("ROM:"))
        self.rom_combo = QComboBox()
        self.rom_combo.setFocusPolicy(Qt.NoFocus)
        self.rom_combo.addItems(list(ROM_PROFILES.keys()))
        top.addWidget(self.rom_combo)

        boot_btn = QPushButton("Reboot System")
        boot_btn.setFocusPolicy(Qt.NoFocus)
        boot_btn.clicked.connect(self._reboot)
        top.addWidget(boot_btn)

        self.status_lbl = QLabel("Initializing...")
        self.status_lbl.setStyleSheet("color: #6FCF97; font-family: 'DejaVu Sans Mono'; font-size: 11px;")
        top.addWidget(self.status_lbl, stretch=1)

        lores_btn = QPushButton("Demo: Lo-Res Bars")
        lores_btn.setFocusPolicy(Qt.NoFocus)
        lores_btn.setStyleSheet("background: #1F4E79; color: white; padding: 5px 10px; border-radius: 4px; font-weight: bold;")
        lores_btn.clicked.connect(self._demo_lores)
        top.addWidget(lores_btn)

        tag_btn = QPushButton("Game: TAG (Lo-Res)")
        tag_btn.setFocusPolicy(Qt.NoFocus)
        tag_btn.setStyleSheet("background: #7A2E1D; color: white; padding: 5px 10px; border-radius: 4px; font-weight: bold;")
        tag_btn.clicked.connect(self._demo_tag_game)
        top.addWidget(tag_btn)

        io_btn = QPushButton("Demo: Serial + Parallel")
        io_btn.setFocusPolicy(Qt.NoFocus)
        io_btn.setStyleSheet("background: #2E6B47; color: white; padding: 5px 10px; border-radius: 4px; font-weight: bold;")
        io_btn.clicked.connect(self._demo_serial_parallel)
        top.addWidget(io_btn)
        root.addLayout(top)

        # Main split: Left (Video + Audio + Keyboard) | Right (Serial + Parallel + Joystick)
        mid = QHBoxLayout()
        left_col = QVBoxLayout()
        self.video = Apple2VideoModule()
        self.speaker = AudioSpeakerModule()
        self.keyboard = AsciiKeyboardModule()
        left_col.addWidget(self.video, stretch=3)
        left_col.addWidget(self.speaker)
        left_col.addWidget(self.keyboard, stretch=2)
        mid.addLayout(left_col, stretch=3)

        right_tabs = QTabWidget()
        right_tabs.setStyleSheet("QTabWidget::pane { border: 1px solid #30363D; }")

        io_panel = QWidget()
        io_lay = QVBoxLayout(io_panel)
        self.serial_ui = SerialConsoleModule("SUPER SERIAL CARD (Slot 2 $C0A8)")
        self.parallel_ui = ParallelPortMonitorModule("PARALLEL CARD (Slot 1 $C090)")
        io_lay.addWidget(self.serial_ui, stretch=2)
        io_lay.addWidget(self.parallel_ui, stretch=2)

        # Game I/O / Joystick widget
        joy_box = QGroupBox("GAME I/O / JOYSTICK ($C061–$C070)")
        joy_box.setStyleSheet("QGroupBox { color: #A7F3D0; font-weight: bold; border: 1px solid #30363D; padding-top: 12px; }")
        joy_lay = QVBoxLayout(joy_box)
        self.pdl0 = QSlider(Qt.Horizontal)
        self.pdl0.setRange(0, 255)
        self.pdl0.setValue(128)
        self.pdl1 = QSlider(Qt.Horizontal)
        self.pdl1.setRange(0, 255)
        self.pdl1.setValue(128)
        self.btn0 = QPushButton("PB0 (Button 0)")
        self.btn0.setCheckable(True)
        self.btn1 = QPushButton("PB1 (Button 1)")
        self.btn1.setCheckable(True)
        for w in (self.pdl0, self.pdl1, self.btn0, self.btn1):
            w.setFocusPolicy(Qt.NoFocus)
        self.pdl0.valueChanged.connect(self._push_joy)
        self.pdl1.valueChanged.connect(self._push_joy)
        self.btn0.toggled.connect(self._push_joy)
        self.btn1.toggled.connect(self._push_joy)
        joy_lay.addWidget(QLabel("PDL0 (X Axis 0–255):"))
        joy_lay.addWidget(self.pdl0)
        joy_lay.addWidget(QLabel("PDL1 (Y Axis 0–255):"))
        joy_lay.addWidget(self.pdl1)
        hb = QHBoxLayout()
        hb.addWidget(self.btn0)
        hb.addWidget(self.btn1)
        joy_lay.addLayout(hb)
        io_lay.addWidget(joy_box, stretch=1)

        right_tabs.addTab(io_panel, "Expansion Cards & Game I/O")
        mid.addWidget(right_tabs, stretch=2)
        root.addLayout(mid)

        # Bridge & Wiring
        self.bridge = Apple2RenodeBridge(REPO_ROOT, self)
        self.bridge.video_updated.connect(self.video.update_state)
        self.bridge.serial_rx.connect(self.serial_ui.feed_rx)
        self.bridge.speaker_bell.connect(self.speaker.play_bell)
        self.bridge.parallel_updated.connect(self.parallel_ui.update_pins)
        self.bridge.status_changed.connect(self.status_lbl.setText)

        self.keyboard.key_bytes.connect(self.bridge.send_key)
        self.keyboard.reset_requested.connect(self.bridge.reset_machine)
        self.serial_ui.tx_bytes.connect(self.bridge.send_serial)
        self.parallel_ui.input_byte_injected.connect(self.bridge.inject_parallel)

        self._reboot()

    def _reboot(self):
        cpu_class, cpu_type = CPU_PROFILES[self.cpu_combo.currentText()]
        rom_rel, rom_off = ROM_PROFILES[self.rom_combo.currentText()]
        self.bridge.start(cpu_class, cpu_type, rom_rel, rom_off)

    def _push_joy(self):
        self.bridge.set_joystick(self.pdl0.value(), self.pdl1.value(), self.btn0.isChecked(), self.btn1.isChecked())

    def _demo_lores(self):
        # Applesoft commands to switch to Lo-Res graphics + mixed text and draw colored bars
        self.bridge.send_key(b'GR\rCOLOR= 9\rHLIN 0,39 AT 10\rCOLOR= 12\rHLIN 0,39 AT 20\rPRINT "APPLE II MODULAR OK!"\r')

    def _demo_tag_game(self):
        # Stream tag.bas line-by-line in a background thread so Applesoft tokenizes cleanly
        bas_path = REPO_ROOT / "demos/apple2_mos6502_demo/games/tag.bas"
        lines = [ln.strip() for ln in bas_path.read_text().splitlines() if ln.strip()]

        def _loader():
            import time
            self.bridge.send_key(b"NEW\r")
            time.sleep(0.2)
            for ln in lines:
                self.bridge.send_key((ln + "\r").encode("ascii", errors="ignore"))
                time.sleep(0.08)
            time.sleep(0.3)
            self.bridge.send_key(b"RUN\r")

        threading.Thread(target=_loader, daemon=True).start()

    def _demo_serial_parallel(self):
        # Poke Parallel Port ($C090 = 49296) and Super Serial ($C0A8 = 49320) from BASIC
        self.bridge.send_key(b'POKE 49296,65: POKE 49320,72: POKE 49320,73: POKE 49320,13\r')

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
    win = Apple2Workstation()
    win.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
