#!/usr/bin/python3
"""
Commodore 64 Modular Workstation GUI (Renode + PySide6).
Interconnects MOS 6510 + PLA + VIC-II + SID 6581 + 2x CIA 6526
with independent C64 VIC-II Video (CharROM + 16 colors), SID 3-Voice Audio,
Dual Keyboard, and Dual Atari/C64 Joystick Ports.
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

from PySide6.QtCore import QObject, Qt, Signal, Slot
from PySide6.QtGui import QKeyEvent
from PySide6.QtWidgets import (
    QApplication,
    QCheckBox,
    QGroupBox,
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
    C64GpioPanelModule,
    C64KeyboardModule,
    C64SidInspectorModule,
    C64StoragePanelModule,
    C64VideoModule,
    SidAudioModule,
)
from peripherals_ui.c64_sid_songs import build_giana_sisters_frames  # noqa: E402


class C64RenodeBridge(QObject):
    """Decoupled Renode transport for Commodore 64."""

    frame_available = Signal()
    status_changed = Signal(str)

    def __init__(self, repo_root: Path, parent=None):
        super().__init__(parent)
        self.repo_root = Path(repo_root)
        self.renode_bin = self._find_renode()
        self._proc = None
        self._mon_sock = None
        self._tel_sock = None
        self._tmpdir = None
        self._stop = threading.Event()
        self._mon_lock = threading.Lock()
        self._key_queue: list[int] = []
        self._key_lock = threading.Lock()
        self._frame_lock = threading.Lock()
        self._latest_frame: bytes | None = None
        self._frame_pending = False

    def take_latest_frame(self) -> bytes | None:
        with self._frame_lock:
            pkt = self._latest_frame
            self._latest_frame = None
            self._frame_pending = False
            return pkt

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
            dl = time.time() + 2.5
            while time.time() < dl:
                try:
                    chunk = self._mon_sock.recv(8192)
                    if chunk:
                        buf += chunk.decode("latin1", errors="replace")
                        if "(C64)" in buf:
                            return buf
                except socket.timeout:
                    continue
                except OSError:
                    break
            return buf

    def start(self):
        self.stop()
        self._stop.clear()
        self._tmpdir = tempfile.TemporaryDirectory()
        mon_p = self._free_port()
        tel_p = self._free_port()

        resc_p = Path(self._tmpdir.name) / "c64.resc"
        resc_p.write_text(
            'using sysbus\n'
            'mach create "C64"\n'
            'include @targets/mos_6502/core/Mos6502.cs\n'
            'include @targets/mos_6502/c64/Mos6510.cs\n'
            'include @targets/mos_6502/c64/Cia6526.cs\n'
            'include @targets/mos_6502/c64/VicIi6567.cs\n'
            'include @targets/mos_6502/c64/Sid6581.cs\n'
            'include @targets/mos_6502/c64/C64Reu1750.cs\n'
            'include @targets/mos_6502/c64/C64Drive1541.cs\n'
            'include @targets/mos_6502/c64/C64Datasette1530.cs\n'
            'include @targets/mos_6502/c64/C64CartridgePort.cs\n'
            'include @targets/mos_6502/c64/C64MemoryMap.cs\n'
            'machine LoadPlatformDescription @targets/mos_6502/c64/c64.repl\n'
            'sysbus.cpu DirectMemory sysbus.mem\n'
            'sysbus.mem AttachDrive sysbus.drive1541\n'
            'sysbus.mem AttachCpuTrap sysbus.cpu\n'
            'sysbus.mem LoadBasicRom @demos/c64_mos6510_demo/roms/basic.rom\n'
            'sysbus.mem LoadKernalRom @demos/c64_mos6510_demo/roms/kernal.rom\n'
            'sysbus.mem LoadCharRom @demos/c64_mos6510_demo/roms/chargen.rom\n'
            f'sysbus.mem StartTelemetryServer {tel_p}\n'
            'emulation SetGlobalQuantum "0.005"\n',
            encoding="utf-8",
        )

        self.status_changed.emit("Booting C64 KERNAL (RAMTAS)...")
        self._proc = subprocess.Popen(
            [self.renode_bin, "--disable-xwt", "--port", str(mon_p), "-e", f"include @{resc_p}; start"],
            cwd=str(self.repo_root),
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )

        def _video_stream_worker():
            try:
                self._tel_sock = self._wait_port(tel_p)
                self._tel_sock.settimeout(None)
                self._tel_sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                self.status_changed.emit("ONLINE: MOS 6510 (1.0x RT) + VIC-II (60 FPS) + SID 6581 + 2x CIA 6526")
                while not self._stop.is_set():
                    buf = bytearray()
                    while len(buf) < 11392 and not self._stop.is_set():
                        chunk = self._tel_sock.recv(11392 - len(buf))
                        if not chunk:
                            return
                        buf.extend(chunk)
                    if len(buf) == 11392:
                        pkt = bytes(buf)
                        should_notify = False
                        with self._frame_lock:
                            self._latest_frame = pkt
                            if not self._frame_pending:
                                self._frame_pending = True
                                should_notify = True
                        if should_notify:
                            self.frame_available.emit()
            except Exception as exc:
                if not self._stop.is_set():
                    self.status_changed.emit(f"Stream error: {exc}")

        def _worker():
            try:
                self._mon_sock = self._wait_port(mon_p)
                self._mon_cmd("echo ready")
                threading.Thread(target=_video_stream_worker, daemon=True).start()
            except Exception as exc:
                self.status_changed.emit(f"Bridge error: {exc}")
            except Exception as exc:
                self.status_changed.emit(f"Bridge error: {exc}")

        threading.Thread(target=_worker, daemon=True).start()

    @Slot(bytes)
    def send_keys(self, data: bytes):
        if not self._tel_sock:
            return
        pkt = bytearray()
        for b in data:
            pkt.append(0x01)
            pkt.append(0x14 if b == 0x08 else b)
        try:
            self._tel_sock.sendall(bytes(pkt))
        except OSError:
            pass

    def set_joystick(self, port_num: int, mask: int):
        if self._tel_sock:
            try:
                self._tel_sock.sendall(bytes([0x02, port_num & 0xFF, mask & 0xFF]))
                return
            except OSError:
                pass
        if port_num == 1:
            self._mon_cmd(f"sysbus.cia1 Joystick1 0x{mask:02X}")
        else:
            self._mon_cmd(f"sysbus.cia1 Joystick2 0x{mask:02X}")

    def set_user_port_bit(self, bit: int, high: bool):
        # Update CIA2 Joystick1 input lines (which drive PRB when DDRB=0)
        cur = self._mon_cmd("sysbus.cia2 Joystick1")
        m = re.search(r"0x([0-9A-Fa-f]{2})", cur)
        val = int(m.group(1), 16) if m else 0xFF
        if high:
            val |= (1 << bit)
        else:
            val &= ~(1 << bit)
        self._mon_cmd(f"sysbus.cia2 Joystick1 0x{val:02X}")

    def send_matrix_key(self, row: int, col: int, pressed: bool):
        if not self._tel_sock:
            return
        try:
            self._tel_sock.sendall(bytes((0x04, row & 7, col & 7, 1 if pressed else 0)))
        except OSError:
            pass

    def clear_matrix(self):
        if not self._tel_sock:
            return
        try:
            self._tel_sock.sendall(b"\x05")
        except OSError:
            pass

    def set_realistic_drive(self, enabled: bool):
        if not self._tel_sock:
            return
        try:
            self._tel_sock.sendall(bytes((0x06, 1 if enabled else 0)))
        except OSError:
            pass

    def send_sid_writes(self, writes: list[tuple[int, int]]):
        if not self._tel_sock or not writes:
            return
        pkt = bytearray()
        for reg, val in writes:
            pkt.extend((0x03, reg & 0x1F, val & 0xFF))
        try:
            self._tel_sock.sendall(bytes(pkt))
        except OSError:
            pass

    def mount_d64(self, path: str):
        self._mon_cmd(f'sysbus.drive1541 LoadD64 "{path}"')

    def insert_tap(self, path: str):
        self._mon_cmd(f'sysbus.datasette LoadTap "{path}"')

    def set_datasette_play(self, playing: bool):
        self._mon_cmd(f"sysbus.datasette PlayPressed {str(playing).lower()}")

    def load_cartridge(self, path: str):
        self._mon_cmd(f'sysbus.cartridge LoadRomL "{path}"')

    def reset_machine(self):
        self._mon_cmd("machine Reset; start")

    def stop(self):
        self._stop.set()
        for s in (self._tel_sock, self._mon_sock):
            if s:
                try:
                    s.close()
                except OSError:
                    pass
        self._tel_sock = self._mon_sock = None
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


class C64Workstation(QMainWindow):
    _song_finished = Signal()

    def __init__(self):
        super().__init__()
        self.setWindowTitle("Commodore 64 Modular Workstation — MOS 6510 + VIC-II + SID 6581 + 2x CIA 6526")
        self.setStyleSheet("background-color: #16181D; color: #E5E7EB;")
        self.resize(1040, 780)

        central = QWidget()
        self.setCentralWidget(central)
        self._root_layout = QVBoxLayout(central)
        self._root_layout.setContentsMargins(10, 10, 10, 10)
        self._root_layout.setSpacing(8)

        # Top Bar
        self._top_bar = QWidget()
        top = QHBoxLayout(self._top_bar)
        top.setContentsMargins(0, 0, 0, 0)
        self.status_lbl = QLabel("Initializing C64...")
        self.status_lbl.setStyleSheet("color: #93C5FD; font-family: 'DejaVu Sans Mono'; font-size: 11px;")
        top.addWidget(self.status_lbl, stretch=1)

        demo_btn = QPushButton("Demo: Color & Text")
        demo_btn.setFocusPolicy(Qt.NoFocus)
        demo_btn.setStyleSheet("background: #1F4E79; color: white; padding: 5px 10px; border-radius: 4px; font-weight: bold;")
        demo_btn.clicked.connect(self._demo_colors)
        top.addWidget(demo_btn)

        sid_btn = QPushButton("Demo: SID Music")
        sid_btn.setFocusPolicy(Qt.NoFocus)
        sid_btn.setStyleSheet("background: #2E6B47; color: white; padding: 5px 10px; border-radius: 4px; font-weight: bold;")
        sid_btn.clicked.connect(self._demo_sid_music)
        top.addWidget(sid_btn)

        self.song_btn = QPushButton("Demo: Giana Sisters")
        self.song_btn.setFocusPolicy(Qt.NoFocus)
        self.song_btn.setStyleSheet("background: #6D28D9; color: white; padding: 5px 10px; border-radius: 4px; font-weight: bold;")
        self.song_btn.clicked.connect(lambda: self._toggle_song("giana", "GIANA SISTERS", build_giana_sisters_frames))
        top.addWidget(self.song_btn)

        ultima_btn = QPushButton("Boot: Ultima II")
        ultima_btn.setFocusPolicy(Qt.NoFocus)
        ultima_btn.setToolTip("Mount Ultima II .d64 and run LOAD\"*\",8,1 + RUN")
        ultima_btn.setStyleSheet("background: #B45309; color: white; padding: 5px 10px; border-radius: 4px; font-weight: bold;")
        ultima_btn.clicked.connect(self._boot_ultima_ii)
        top.addWidget(ultima_btn)

        self._song_finished.connect(self._reset_song_buttons)
        self._song_stop = threading.Event()
        self._song_thread = None
        self._active_song = None

        self.drive_spd_btn = QPushButton("1541 Real Speed: ON")
        self.drive_spd_btn.setCheckable(True)
        self.drive_spd_btn.setChecked(True)
        self.drive_spd_btn.setFocusPolicy(Qt.NoFocus)
        self.drive_spd_btn.setToolTip("Toggle authentic 1541 floppy read timing vs instant DMA load")
        self.drive_spd_btn.setStyleSheet("background: #047857; color: white; padding: 5px 10px; border-radius: 4px; font-weight: bold;")
        self.drive_spd_btn.toggled.connect(self._toggle_drive_speed)
        top.addWidget(self.drive_spd_btn)

        self.fs_btn = QPushButton("Fullscreen (F11)")
        self.fs_btn.setFocusPolicy(Qt.NoFocus)
        self.fs_btn.setToolTip("Expand C64 CRT to fullscreen (Esc or F11 to exit)")
        self.fs_btn.setStyleSheet("background: #374151; color: white; padding: 5px 10px; border-radius: 4px; font-weight: bold;")
        self.fs_btn.clicked.connect(self.toggle_fullscreen)
        top.addWidget(self.fs_btn)
        self._root_layout.addWidget(self._top_bar)

        # Main split: Video + SID + Keyboard on left, Joysticks on right
        mid = QHBoxLayout()
        left = QVBoxLayout()
        chargen = REPO_ROOT / "demos/c64_mos6510_demo/roms/chargen.rom"
        self.video = C64VideoModule(chargen)
        self.sid_ui = SidAudioModule()
        self.keyboard = C64KeyboardModule()
        left.addWidget(self.video, stretch=3)
        left.addWidget(self.sid_ui)
        left.addWidget(self.keyboard, stretch=2)
        mid.addLayout(left, stretch=4)

        # Right panel: C64 GPIO, Memory/REU & Storage/Cartridge Tabs
        self._right_panel = QWidget()
        right_col = QVBoxLayout(self._right_panel)
        right_col.setContentsMargins(0, 0, 0, 0)
        self.gpio_panel = C64GpioPanelModule()
        self.sid_inspector = C64SidInspectorModule()
        self.gpio_panel.tabs.addTab(self.sid_inspector, "SID 6581")
        self.storage_panel = C64StoragePanelModule()
        right_col.addWidget(self.gpio_panel, stretch=3)
        right_col.addWidget(self.storage_panel, stretch=2)
        mid.addWidget(self._right_panel, stretch=2)
        self._root_layout.addLayout(mid)

        self.bridge = C64RenodeBridge(REPO_ROOT, self)
        self.bridge.frame_available.connect(self._on_frame_available)
        self.bridge.status_changed.connect(self.status_lbl.setText)
        self.keyboard.key_bytes.connect(self.bridge.send_keys)
        self.keyboard.matrix_key.connect(self.bridge.send_matrix_key)
        self.keyboard.reset_requested.connect(self.bridge.reset_machine)
        self.gpio_panel.joystick_changed.connect(self.bridge.set_joystick)
        self.gpio_panel.user_port_bit_toggled.connect(self.bridge.set_user_port_bit)
        self.storage_panel.d64_selected.connect(self.bridge.mount_d64)
        self.storage_panel.tap_selected.connect(self.bridge.insert_tap)
        self.storage_panel.datasette_play_toggled.connect(self.bridge.set_datasette_play)
        self.storage_panel.cart_selected.connect(self.bridge.load_cartridge)

        self.bridge.start()

    @Slot()
    def _on_frame_available(self):
        buf = self.bridge.take_latest_frame()
        if not buf or len(buf) < 11392:
            return
        self.video.update_state(
            buf[:1000],
            buf[1000:2000],
            buf[2000],
            buf[2001],
            buf[2002],
            buf[2044],
            buf[2045],
            buf[2048:10048],
            buf[2046],
            buf[2047],
            buf[10048:10848],
            buf[10848:11392],
        )
        self.gpio_panel.update_ports(buf[2004], buf[2005], buf[2006], buf[2003])
        svals = buf[2008:2033]
        self.sid_ui.update_full_regs(svals, buf[2043])
        self.sid_inspector.update_registers(svals, buf[2043])
        r_st = buf[2033]
        r_c64 = buf[2034] | (buf[2035] << 8)
        r_addr = buf[2036] | (buf[2037] << 8) | (buf[2038] << 16)
        r_len = buf[2039] | (buf[2040] << 8)
        r_cnt = buf[2041] | (buf[2042] << 8)
        self.gpio_panel.update_reu(r_st, r_c64, r_addr, r_len, r_cnt)

    def _demo_colors(self):
        def _send():
            self.bridge.send_keys(b"\rPOKE 53280,0:POKE 53281,11:POKE 646,7\r")
            time.sleep(0.25)
            self.bridge.send_keys(b'PRINT "COLOR RAM & VIC-II OK!":POKE 55296,1\r')
        threading.Thread(target=_send, daemon=True).start()

    def _demo_sid_music(self):
        def _send():
            # Reset Gate, configure Volume/ADSR/Freq, then trigger and release Gate deterministically in 6510 BASIC
            self.bridge.send_keys(b"\rPOKE 54276,32:POKE 54296,15\r")
            time.sleep(0.28)
            self.bridge.send_keys(b"POKE 54277,17:POKE 54278,240\r")
            time.sleep(0.28)
            self.bridge.send_keys(b"POKE 54273,17:POKE 54272,83:POKE 54276,33\r")
            time.sleep(0.32)
            self.bridge.send_keys(b"FOR I=1 TO 180:NEXT:POKE 54276,32\r")
        threading.Thread(target=_send, daemon=True).start()

    def _toggle_drive_speed(self, enabled: bool):
        self.drive_spd_btn.setText(f"1541 Real Speed: {'ON' if enabled else 'OFF'}")
        self.drive_spd_btn.setStyleSheet(
            f"background: {'#047857' if enabled else '#4B5563'}; color: white; padding: 5px 10px; border-radius: 4px; font-weight: bold;"
        )
        self.bridge.set_realistic_drive(enabled)

    def _boot_ultima_ii(self):
        d64 = REPO_ROOT / "demos/c64_mos6510_demo/disks/ultima2_side_a.d64"
        if not d64.exists():
            self.status_lbl.setText(f"Missing disk image: {d64}")
            return
        self.storage_panel.d64_lbl.setText(f"Mounted: {d64.name} | Track: 18")

        def _boot():
            self.bridge.reset_machine()
            time.sleep(2.4)
            self.bridge.mount_d64(str(d64))
            time.sleep(0.25)
            self.bridge.send_keys(b'\rLOAD"*",8,1\r')
            time.sleep(2.8 if self.drive_spd_btn.isChecked() else 1.2)
            self.bridge.send_keys(b"RUN\r")
        threading.Thread(target=_boot, daemon=True).start()

    def _reset_song_buttons(self):
        self.song_btn.setText("Demo: Giana Sisters")
        self._active_song = None

    def _toggle_song(self, key: str, title: str, builder_fn):
        was_same = self._active_song == key and self._song_thread and self._song_thread.is_alive()
        if self._song_thread and self._song_thread.is_alive():
            self._song_stop.set()
            self._song_thread.join(timeout=0.5)
        self._reset_song_buttons()
        if was_same:
            return

        self._active_song = key
        self.song_btn.setText("Stop Giana")
        self._song_stop.clear()
        self.gpio_panel.tabs.setCurrentWidget(self.sid_inspector)

        def _play():
            self.bridge.send_keys(f'\rPRINT CHR$(147);"PLAYING: {title} (SID 6581)"\r'.encode("ascii"))
            step_s, frames = builder_fn()
            for writes in frames:
                if self._song_stop.is_set():
                    break
                if writes:
                    self.bridge.send_sid_writes(writes)
                self._song_stop.wait(step_s)
            self.bridge.send_sid_writes([(0x04, 0x40), (0x0B, 0x20), (0x12, 0x10)])
            self._song_finished.emit()

        self._song_thread = threading.Thread(target=_play, daemon=True)
        self._song_thread.start()

    def toggle_fullscreen(self):
        self.set_fullscreen(not self.isFullScreen())

    def set_fullscreen(self, enabled: bool):
        for w in (self._top_bar, self.sid_ui, self.keyboard, self._right_panel):
            w.setVisible(not enabled)
        if enabled:
            self._root_layout.setContentsMargins(0, 0, 0, 0)
            self._root_layout.setSpacing(0)
            self.showFullScreen()
        else:
            self._root_layout.setContentsMargins(10, 10, 10, 10)
            self._root_layout.setSpacing(8)
            self.showNormal()

    def keyPressEvent(self, event: QKeyEvent):
        if event.key() == Qt.Key_F11:
            self.toggle_fullscreen()
            return
        if event.key() == Qt.Key_Escape and self.isFullScreen():
            self.set_fullscreen(False)
            return
        if not self.keyboard.handle_host_key(event, pressed=True):
            super().keyPressEvent(event)

    def keyReleaseEvent(self, event: QKeyEvent):
        if not self.keyboard.handle_host_key(event, pressed=False):
            super().keyReleaseEvent(event)

    def focusOutEvent(self, event):
        self.bridge.clear_matrix()
        super().focusOutEvent(event)

    def closeEvent(self, event):
        self._song_stop.set()
        self.sid_ui.close()
        self.bridge.stop()
        super().closeEvent(event)


def main():
    os.chdir(REPO_ROOT)
    app = QApplication(sys.argv)
    win = C64Workstation()
    win.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
