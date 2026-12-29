#!/usr/bin/env python3
"""Sega Mega Drive / Genesis Modular Workstation — M68000 + Z80 + VDP + YM2612 + PSG."""

import os
import re
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

import numpy as np
from PySide6.QtCore import QRect, Qt, Signal, Slot
from PySide6.QtGui import QBrush, QColor, QImage, QKeyEvent, QPainter, QPalette, QPen, QPixmap
from PySide6.QtWidgets import (
    QApplication,
    QFileDialog,
    QFrame,
    QGridLayout,
    QHBoxLayout,
    QLabel,
    QMainWindow,
    QPushButton,
    QTabWidget,
    QVBoxLayout,
    QWidget,
)

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO_ROOT))

from peripherals_ui.gamepad_megadrive import MegaDrivePadModule  # noqa: E402


def build_megadrive_demo_rom() -> bytes:
    """Assemble a native 68000 Sega Mega Drive ROM with VDP parallax scroll, sprite & YM2612/PSG audio."""
    rom = bytearray(65536)

    def w16(addr: int, val: int):
        struct.pack_into(">H", rom, addr, val & 0xFFFF)

    def w32(addr: int, val: int):
        struct.pack_into(">I", rom, addr, val & 0xFFFFFFFF)

    # 68000 Exception Vector Table
    w32(0x0000, 0x00FFFE00)  # Initial SSP
    w32(0x0004, 0x00000200)  # Initial PC
    for vec in range(2, 64):
        w32(vec * 4, 0x00000180)  # Default RTE
    w32(0x0078, 0x00000600)  # Level 6 Autovector (VBlank IRQ)

    # Default RTE at $0180
    w16(0x0180, 0x4E73)  # RTE

    # Mega Drive ROM Header ($0100-$01FF)
    rom[0x0100:0x0110] = b"SEGA MEGA DRIVE "
    rom[0x0120:0x0150] = b"SAM SILICON DEMO - SONIC RASTER & FM            "

    # --- Data tables at $0800 (plenty of room for init $0200-$05FF and VBlank $0600-$07FF) ---
    # VDP init registers (16 words)
    vdp_regs = [
        0x8004, 0x8174, 0x8230, 0x833C, 0x8407, 0x857C, 0x8600, 0x8700,
        0x8A00, 0x8B03, 0x8C81, 0x8D3F, 0x8F02, 0x9001, 0x9100, 0x9200,
    ]
    for i, r in enumerate(vdp_regs):
        w16(0x0800 + i * 2, r)

    # CRAM Palette (16 colors, BGR 9-bit: 0x0BGR)
    pal = [
        0x0E62, 0x0EEE, 0x02CE, 0x008E, 0x00E4, 0x00A2, 0x0060, 0x0A42,
        0x0E84, 0x022E, 0x00EE, 0x0AAA, 0x0666, 0x0222, 0x0E0E, 0x0000,
    ]
    for i, c in enumerate(pal):
        w16(0x0840 + i * 2, c)

    # Tiles at $0880 (32 bytes each):
    # Tile 0: transparent; Tile 1: checkerboard grass; Tile 2: ground dirt; Tile 3: golden ring/ball sprite
    # Tile 1: emerald checkerboard
    for row in range(8):
        b = 0x44 if (row < 4) else 0x55
        c = 0x55 if (row < 4) else 0x44
        for col in range(4):
            rom[0x08A0 + row * 4 + col] = b if col < 2 else c
    # Tile 2: brick/dirt
    for row in range(8):
        for col in range(4):
            rom[0x08C0 + row * 4 + col] = 0x77 if (row in (0, 4)) else 0x33
    # Tile 3: 8x8 Sonic-like blue/gold ball sprite
    ball = [
        [0, 0, 1, 1, 1, 1, 0, 0],
        [0, 1, 8, 8, 1, 8, 1, 0],
        [1, 8, 8, 1, 8, 8, 8, 1],
        [1, 8, 1, 8, 8, 10, 8, 1],
        [1, 8, 8, 8, 10, 10, 8, 1],
        [1, 7, 8, 8, 8, 8, 7, 1],
        [0, 1, 7, 7, 7, 7, 1, 0],
        [0, 0, 1, 1, 1, 1, 0, 0],
    ]
    for r in range(8):
        for c in range(4):
            rom[0x08E0 + r * 4 + c] = (ball[r][c * 2] << 4) | ball[r][c * 2 + 1]

    # --- Main Init Program at $0200 ---
    code = []
    def emit(*words):
        code.extend(words)

    # MOVE.W #$2700, SR (disable interrupts during init)
    emit(0x46FC, 0x2700)
    # LEA $C00004, A0 (VDP Control), LEA $C00000, A1 (VDP Data)
    emit(0x41F9, 0x00C0, 0x0004)
    emit(0x43F9, 0x00C0, 0x0000)

    # Write 16 VDP registers from $0800
    emit(0x45F9, 0x0000, 0x0800)  # LEA $0800, A2
    emit(0x700F)                  # MOVEQ #15, D0
    # loop1: MOVE.W (A2)+, (A0); DBRA D0, loop1
    emit(0x309A, 0x51C8, 0xFFFC)

    # Load CRAM palette (16 words) -> VDP Ctrl $C0000000
    emit(0x20BC, 0xC000, 0x0000)  # MOVE.L #$C0000000, (A0)
    emit(0x45F9, 0x0000, 0x0840)  # LEA $0840, A2
    emit(0x700F)                  # MOVEQ #15, D0
    emit(0x329A, 0x51C8, 0xFFFC)  # MOVE.W (A2)+, (A1); DBRA D0, -4

    # Load 4 tiles (64 words) to VRAM $0000 -> VDP Ctrl $40000000
    emit(0x20BC, 0x4000, 0x0000)  # MOVE.L #$40000000, (A0)
    emit(0x45F9, 0x0000, 0x0880)  # LEA $0880, A2
    emit(0x703F)                  # MOVEQ #63, D0
    emit(0x329A, 0x51C8, 0xFFFC)  # MOVE.W (A2)+, (A1); DBRA D0, -4

    # Fill Plane A rows 20..27 (VRAM $CA00 = $C000 + 20*64*2 = $CA00) -> VDP Ctrl $4A000003
    emit(0x20BC, 0x4A00, 0x0003)  # MOVE.L #$4A000003, (A0)
    emit(0x303C, 0x0001)          # MOVE.W #$0001, D0 (tile 1 = grass)
    emit(0x723F)                  # MOVEQ #63, D1 (row 20: 64 tiles)
    emit(0x3280, 0x51C9, 0xFFFC)  # MOVE.W D0, (A1); DBRA D1, -4
    emit(0x303C, 0x0002)          # MOVE.W #$0002, D0 (tile 2 = dirt)
    emit(0x323C, 0x01BF)          # MOVE.W #447, D1 (rows 21..27)
    emit(0x3280, 0x51C9, 0xFFFC)

    # Fill Plane B row 14 (VRAM $E700 = $E000 + 14*64*2 = $E700) -> VDP Ctrl $67000003
    emit(0x20BC, 0x6700, 0x0003)
    emit(0x303C, 0x2001)          # MOVE.W #$2001, D0 (pal 1, tile 1)
    emit(0x723F)
    emit(0x3280, 0x51C9, 0xFFFC)

    # Init Sprite X=$0100, Y=$00F0 in WRAM ($FF0000 = X, $FF0002 = Y, $FF0004 = frame)
    emit(0x33FC, 0x0110, 0x00FF, 0x0000)  # MOVE.W #$0110, $FF0000
    emit(0x33FC, 0x0118, 0x00FF, 0x0002)  # MOVE.W #$0118, $FF0002
    emit(0x4279, 0x00FF, 0x0004)          # CLR.W $FF0004

    # Init YM2612 Ch0 FM instrument (Algorithm 4: 1->2 + 3->4, full ADSR + pan L/R)
    for reg_val in (
        (0x30, 0x01), (0x34, 0x01), (0x38, 0x02), (0x3C, 0x01),  # MUL
        (0x40, 0x20), (0x44, 0x24), (0x48, 0x04), (0x4C, 0x08),  # TL
        (0x50, 0x1F), (0x54, 0x1F), (0x58, 0x1F), (0x5C, 0x1F),  # AR=31
        (0x60, 0x08), (0x64, 0x08), (0x68, 0x06), (0x6C, 0x06),  # D1R
        (0x80, 0x2F), (0x84, 0x2F), (0x88, 0x3F), (0x8C, 0x3F),  # SL/RR
        (0xB0, 0x34), (0xB4, 0xC0),                              # FB=6, ALG=4, L+R
        (0xA4, 0x22), (0xA0, 0x80),                              # Block 4, Fnum
        (0x28, 0x00),                                            # Key OFF Ch0 until user interacts
    ):
        emit(0x13FC, reg_val[0], 0x00A0, 0x4000)
        emit(0x13FC, reg_val[1], 0x00A0, 0x4001)
    # PSG Tone 0 muted at boot (ATT=15) until user presses Start/A/B/C ($C00011)
    emit(0x13FC, 0x009F, 0x00C0, 0x0011)

    # Enable VBlank interrupts: MOVE.W #$2000, SR
    emit(0x46FC, 0x2000)
    # Infinite wait loop: BRA.S -2
    emit(0x60FE)

    for i, w in enumerate(code):
        w16(0x0200 + i * 2, w)

    # --- VBlank IRQ Handler at $0300 ---
    vbl = []
    def vem(*words):
        vbl.extend(words)

    # Save D0-D2/A0-A1
    vem(0x48E7, 0xE0C0)  # MOVEM.L D0-D2/A0-A1, -(SP)
    vem(0x41F9, 0x00C0, 0x0004)  # LEA $C00004, A0
    vem(0x43F9, 0x00C0, 0x0000)  # LEA $C00000, A1

    # Read Pad 1 ($A10003 with TH=1): bit0=UP, bit1=DOWN, bit2=LEFT, bit3=RIGHT, bit4=B
    vem(0x13FC, 0x0040, 0x00A1, 0x0003)  # MOVE.B #$40, $A10003
    vem(0x1039, 0x00A1, 0x0003)          # MOVE.B $A10003, D0
    # Left (bit 2 == 0) -> X -= 2
    vem(0x0800, 0x0002)                  # BTST #2, D0
    vem(0x6606)                          # BNE.S +6
    vem(0x5579, 0x00FF, 0x0000)          # SUBQ.W #2, $FF0000
    # Right (bit 3 == 0) -> X += 2
    vem(0x0800, 0x0003)                  # BTST #3, D0
    vem(0x6606)                          # BNE.S +6
    vem(0x5479, 0x00FF, 0x0000)          # ADDQ.W #2, $FF0000
    # Up (bit 0 == 0) -> Y -= 2
    vem(0x0800, 0x0000)                  # BTST #0, D0
    vem(0x6606)
    vem(0x5579, 0x00FF, 0x0002)          # SUBQ.W #2, $FF0002
    # Down (bit 1 == 0) -> Y += 2
    vem(0x0800, 0x0001)                  # BTST #1, D0
    vem(0x6606)
    vem(0x5479, 0x00FF, 0x0002)          # ADDQ.W #2, $FF0002

    # Increment frame counter ($FF0004)
    vem(0x5279, 0x00FF, 0x0004)          # ADDQ.W #1, $FF0004
    vem(0x3039, 0x00FF, 0x0004)          # MOVE.W $FF0004, D0

    # Update HScroll at VRAM $FC00 -> VDP Ctrl $7C000003
    vem(0x20BC, 0x7C00, 0x0003)
    vem(0x3200)                          # MOVE.W D0, D1
    vem(0x4441)                          # NEG.W D1 (scroll left)
    vem(0x3281)                          # MOVE.W D1, (A1) (Plane A)
    vem(0xE241)                          # ASR.W #1, D1 (parallax Plane B)
    vem(0x3281)                          # MOVE.W D1, (A1)

    # Update Sprite 0 at VRAM $F800 -> VDP Ctrl $78000003
    vem(0x20BC, 0x7800, 0x0003)
    vem(0x32B9, 0x00FF, 0x0002)          # MOVE.W $FF0002, (A1) (Y)
    vem(0x32BC, 0x0000)                  # MOVE.W #$0000, (A1) (1x1, link=0)
    vem(0x32BC, 0x8003)                  # MOVE.W #$8003, (A1) (high prio, tile 3)
    vem(0x32B9, 0x00FF, 0x0000)          # MOVE.W $FF0000, (A1) (X)

    # Play simple YM2612 FM arpeggio every 16 frames
    vem(0x0240, 0x003F)                  # ANDI.W #$3F, D0
    vem(0x0C40, 0x0000)                  # CMPI.W #0, D0
    vem(0x660E)
    vem(0x13FC, 0x00A0, 0x00A0, 0x4000)
    vem(0x13FC, 0x0080, 0x00A0, 0x4001)
    vem(0x0C40, 0x0010)
    vem(0x660E)
    vem(0x13FC, 0x00A0, 0x00A0, 0x4000)
    vem(0x13FC, 0x00A8, 0x00A0, 0x4001)
    vem(0x0C40, 0x0020)
    vem(0x660E)
    vem(0x13FC, 0x00A0, 0x00A0, 0x4000)
    vem(0x13FC, 0x00C8, 0x00A0, 0x4001)
    vem(0x0C40, 0x0030)
    vem(0x660E)
    vem(0x13FC, 0x00A0, 0x00A0, 0x4000)
    vem(0x13FC, 0x00F0, 0x00A0, 0x4001)

    vem(0x4CDF, 0x0307)                  # MOVEM.L (SP)+, D0-D2/A0-A1
    vem(0x4E73)                          # RTE

    for i, w in enumerate(vbl):
        w16(0x0600 + i * 2, w)

    return bytes(rom)


class MegaDriveRenodeBridge:
    """Manages Renode process, binary 60 FPS VDP/Audio telemetry socket, and joypad TX."""

    def __init__(self, on_frame_cb, on_status_cb):
        self.on_frame_cb = on_frame_cb
        self.on_status_cb = on_status_cb
        self._proc = None
        self._mon_sock = None
        self._tel_sock = None
        self._tmpdir = None
        self._stop = threading.Event()
        self._mon_lock = threading.Lock()
        self._tx_lock = threading.Lock()
        self.mon_port = self._free_port()
        self.tel_port = self._free_port()

    @staticmethod
    def _free_port() -> int:
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
            s.bind(("127.0.0.1", 0))
            return s.getsockname()[1]

    def start(self, initial_rom: str):
        self._tmpdir = tempfile.mkdtemp(prefix="md_renode_")
        repl = Path(self._tmpdir) / "megadrive.repl"
        resc = Path(self._tmpdir) / "megadrive.resc"
        repl.write_text(
            "cpu: CPU.M68000 @ sysbus\n"
            '    cpuType: "m68000"\n\n'
            "mdbus: Memory.MegaDriveMemoryMap @ sysbus 0x000000\n"
        )
        resc.write_text(
            f'include @{REPO_ROOT / "targets/motorola_68k/core/M68000.cs"}\n'
            f'include @{REPO_ROOT / "targets/motorola_68k/megadrive/MegaDrivePsg.cs"}\n'
            f'include @{REPO_ROOT / "targets/motorola_68k/megadrive/MegaDriveYm2612.cs"}\n'
            f'include @{REPO_ROOT / "targets/motorola_68k/megadrive/MegaDriveJoypad.cs"}\n'
            f'include @{REPO_ROOT / "targets/motorola_68k/megadrive/MegaDriveVdp.cs"}\n'
            f'include @{REPO_ROOT / "targets/motorola_68k/megadrive/MegaDriveZ80.cs"}\n'
            f'include @{REPO_ROOT / "targets/motorola_68k/megadrive/MegaDriveMemoryMap.cs"}\n'
            'mach create "megadrive"\n'
            f"machine LoadPlatformDescription @{repl}\n"
            "sysbus.mdbus AttachCpu sysbus.cpu\n"
            f'sysbus.mdbus LoadRom "{initial_rom}"\n'
            f"sysbus.mdbus StartStreamServer {self.tel_port}\n"
            "start\n"
        )
        renode_bin = os.path.expanduser("~/Applications/renode/renode")
        self._proc = subprocess.Popen(
            [renode_bin, "--disable-gui", "--port", str(self.mon_port), str(resc)],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.STDOUT,
        )
        threading.Thread(target=self._connect_loop, daemon=True).start()

    def _connect_loop(self):
        for _ in range(80):
            if self._stop.is_set():
                return
            try:
                ms = socket.create_connection(("127.0.0.1", self.mon_port), timeout=2.0)
                ms.settimeout(0.5)
                self._mon_sock = ms
                break
            except OSError:
                time.sleep(0.25)

        for _ in range(80):
            if self._stop.is_set():
                return
            try:
                ts = socket.create_connection(("127.0.0.1", self.tel_port), timeout=2.0)
                ts.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                ts.settimeout(None)
                self._tel_sock = ts
                self.on_status_cb("ONLINE: M68000 (7.67 MHz) + Z80 (3.58 MHz) + VDP (60 FPS) + YM2612 + PSG")
                self._recv_frames(ts)
                return
            except OSError:
                time.sleep(0.25)
        self.on_status_cb("ERROR: Failed to connect to Mega Drive telemetry stream")

    def _recv_frames(self, sock: socket.socket):
        pkt_size = 34 + 320 * 224 * 4
        buf = bytearray()
        while not self._stop.is_set():
            try:
                chunk = sock.recv(65536)
                if not chunk:
                    break
                buf.extend(chunk)
                while len(buf) >= pkt_size:
                    if buf[:4] == b"MD60" and len(buf) < pkt_size * 2:
                        idx = 0
                    else:
                        idx = buf.rfind(b"MD60", 0, len(buf) - pkt_size + 4)
                        if idx < 0:
                            idx = buf.find(b"MD60")
                            if idx < 0:
                                del buf[:-3]
                                break
                            if idx > 0:
                                del buf[:idx]
                            if len(buf) < pkt_size:
                                break
                    pkt = bytes(buf[idx:idx + pkt_size])
                    del buf[:idx + pkt_size]
                    self.on_frame_cb(pkt)
            except OSError:
                break

    def _mon_cmd(self, cmd: str):
        with self._mon_lock:
            if not self._mon_sock:
                return
            try:
                self._mon_sock.sendall((cmd.strip() + "\n").encode("utf-8"))
            except OSError:
                pass

    def _send_tx(self, data: bytes) -> bool:
        if not self._tel_sock:
            return False
        with self._tx_lock:
            try:
                self._tel_sock.sendall(data)
                return True
            except OSError:
                return False

    def send_pad_state(self, port: int, mask: int):
        self._send_tx(bytes((0x01, port & 1, mask & 0xFF, (mask >> 8) & 0xFF)))

    def set_mute(self, muted: bool):
        self._send_tx(bytes((0x02, 1 if muted else 0)))

    def load_rom(self, path: str):
        def _send():
            pbytes = path.encode("utf-8")
            pkt = b"\x03" + struct.pack("<H", len(pbytes)) + pbytes
            if self._send_tx(pkt):
                return
            self._mon_cmd(f'sysbus.mdbus LoadRom "{path}"')
        threading.Thread(target=_send, daemon=True).start()

    def reset_machine(self):
        def _send():
            if self._send_tx(b"\x04"):
                return
            self._mon_cmd("sysbus.mdbus ResetSystem")
        threading.Thread(target=_send, daemon=True).start()

    def stop(self):
        self._stop.set()
        for s in (self._tel_sock, self._mon_sock):
            if s:
                try:
                    s.close()
                except OSError:
                    pass
        if self._proc:
            self._proc.terminate()
            try:
                self._proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                self._proc.kill()


class VdpCanvasWidget(QWidget):
    """Flicker-free, zero-CSS-bleed VDP canvas that paints QImage directly with exact aspect ratio."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setAutoFillBackground(True)
        pal = self.palette()
        pal.setColor(QPalette.Window, QColor(0, 0, 0))
        self.setPalette(pal)
        self.setMinimumSize(640, 448)
        self._pkt_ref = None
        self._qimg = None

    def set_frame(self, pkt: bytes, w: int):
        arr = np.frombuffer(pkt, dtype=np.uint32, offset=34, count=320 * 224).reshape((224, 320))
        if w == 256:
            arr = np.ascontiguousarray(arr[:, :256])
            self._pkt_ref = arr
        else:
            self._pkt_ref = pkt
        self._qimg = QImage(arr.data, arr.shape[1], arr.shape[0], arr.strides[0], QImage.Format_ARGB32)
        self.update()

    def paintEvent(self, event):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing, True)
        r = self.rect()
        p.fillRect(r, QColor("#0F1117"))
        p.setBrush(QBrush(QColor("#000000")))
        p.setPen(QPen(QColor("#2A3042"), 1))
        p.drawRoundedRect(r.adjusted(1, 1, -2, -2), 12, 12)
        if self._qimg is not None and not self._qimg.isNull():
            p.setRenderHint(QPainter.Antialiasing, False)
            inner = r.adjusted(8, 8, -8, -8)
            iw = self._qimg.width()
            ih = self._qimg.height()
            rw, rh = inner.width(), inner.height()
            if rw > 0 and rh > 0:
                scale = min(rw / iw, rh / ih)
                tw = int(iw * scale)
                th = int(ih * scale)
                tx = inner.x() + (rw - tw) // 2
                ty = inner.y() + (rh - th) // 2
                p.drawImage(QRect(tx, ty, tw, th), self._qimg)


class MegaDriveWorkstationWindow(QMainWindow):
    frame_ready = Signal()
    status_ready = Signal(str)

    def __init__(self):
        super().__init__()
        self.setWindowTitle("Sega Mega Drive / Genesis Workstation — M68000 · Z80 · VDP · YM2612 · PSG")
        self.resize(1260, 780)
        self.setStyleSheet(
            "QMainWindow, QWidget#centralRoot { background-color: #0F1117; color: #F1F5F9; font-family: 'DejaVu Sans'; }"
        )

        self._latest_pkt = None
        self._frame_pending = False
        self._pkt_lock = threading.Lock()
        self._last_ym = b""
        self._last_psg = b""
        self._last_ym_on = [None] * 6
        self._last_psg_on = [None] * 4

        self.demo_rom_path = Path(tempfile.gettempdir()) / "md_silicon_demo.bin"
        self.demo_rom_path.write_bytes(build_megadrive_demo_rom())

        central = QWidget()
        central.setObjectName("centralRoot")
        self.setCentralWidget(central)
        root = QVBoxLayout(central)
        root.setContentsMargins(12, 10, 12, 10)
        root.setSpacing(10)

        # macOS-inspired Unified Toolbar
        toolbar = QFrame()
        toolbar.setObjectName("macToolbar")
        toolbar.setStyleSheet(
            "QFrame#macToolbar {"
            "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #232734, stop:1 #181B24);"
            "  border: 1px solid #303647;"
            "  border-radius: 10px;"
            "}"
        )
        top = QHBoxLayout(toolbar)
        top.setContentsMargins(12, 7, 12, 7)
        top.setSpacing(8)

        # Left status pill with live LED
        self.led_lbl = QLabel("●")
        self.led_lbl.setStyleSheet("color: #F59E0B; font-size: 12px;")
        top.addWidget(self.led_lbl)

        title_col = QVBoxLayout()
        title_col.setSpacing(0)
        brand_lbl = QLabel("SEGA MEGA DRIVE / GENESIS")
        brand_lbl.setStyleSheet("color: #F8FAFC; font-weight: bold; font-size: 11px; letter-spacing: 0.8px;")
        self.status_lbl = QLabel("Booting M68000 (7.67 MHz) · Z80 · YM2612 · VDP…")
        self.status_lbl.setStyleSheet("color: #94A3B8; font-family: 'DejaVu Sans Mono'; font-size: 10px;")
        title_col.addWidget(brand_lbl)
        title_col.addWidget(self.status_lbl)
        top.addLayout(title_col)
        top.addStretch()

        mac_btn = (
            "QPushButton {"
            "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #353B4B, stop:1 #262B38);"
            "  color: #E2E8F0; border: 1px solid #434B5E; border-radius: 7px;"
            "  padding: 6px 12px; font-size: 11px; font-weight: 600;"
            "}"
            "QPushButton:hover { background: #3E4659; border-color: #5B6680; }"
            "QPushButton:pressed { background: #1E222D; }"
            "QPushButton:checked { background: #0A84FF; color: #FFFFFF; border-color: #38BDF8; }"
        )
        mac_primary = (
            "QPushButton {"
            "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #1D8EFF, stop:1 #0066CC);"
            "  color: #FFFFFF; border: 1px solid #3B9EFF; border-radius: 7px;"
            "  padding: 6px 13px; font-size: 11px; font-weight: bold;"
            "}"
            "QPushButton:hover { background: #2694FF; }"
            "QPushButton:pressed { background: #0055B3; }"
        )

        self.load_btn = QPushButton("Open ROM…")
        self.load_btn.setStyleSheet(mac_primary)
        self.load_btn.clicked.connect(self._on_load_rom)
        top.addWidget(self.load_btn)

        # Segmented ROM selector group (macOS style)
        seg_frame = QFrame()
        seg_frame.setStyleSheet(
            "QFrame { background: #151821; border: 1px solid #323848; border-radius: 8px; }"
        )
        seg_lay = QHBoxLayout(seg_frame)
        seg_lay.setContentsMargins(2, 2, 2, 2)
        seg_lay.setSpacing(2)
        seg_btn_css = (
            "QPushButton { background: transparent; color: #CBD5E1; border: none; border-radius: 6px; padding: 5px 10px; font-size: 11px; font-weight: 600; }"
            "QPushButton:hover { background: #282E3D; color: #FFFFFF; }"
            "QPushButton:pressed { background: #0A84FF; color: #FFFFFF; }"
        )

        self.demo_btn = QPushButton("Raster & FM")
        self.demo_btn.setStyleSheet(seg_btn_css)
        self.demo_btn.clicked.connect(lambda: self._load_and_announce(self.demo_rom_path, "Raster & FM"))
        seg_lay.addWidget(self.demo_btn)

        ffj_rom = REPO_ROOT / "demos/megadrive_m68k_demo/roms/fixitfelixjr.bin"
        self.ffj_btn = QPushButton("Fix-It Felix Jr.")
        self.ffj_btn.setStyleSheet(seg_btn_css)
        self.ffj_btn.clicked.connect(lambda: self._load_and_announce(ffj_rom, "Fix-It Felix Jr."))
        seg_lay.addWidget(self.ffj_btn)

        cd_rom = REPO_ROOT / "demos/megadrive_m68k_demo/roms/crazydriver.bin"
        self.cd_btn = QPushButton("Crazy Driver")
        self.cd_btn.setStyleSheet(seg_btn_css)
        self.cd_btn.clicked.connect(lambda: self._load_and_announce(cd_rom, "Crazy Driver"))
        seg_lay.addWidget(self.cd_btn)
        top.addWidget(seg_frame)

        self.mute_btn = QPushButton("Mute")
        self.mute_btn.setCheckable(True)
        self.mute_btn.setStyleSheet(mac_btn)
        self.mute_btn.toggled.connect(lambda chk: self.bridge.set_mute(chk))
        top.addWidget(self.mute_btn)

        self.rst_btn = QPushButton("Reset")
        self.rst_btn.setStyleSheet(
            "QPushButton {"
            "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #4A252A, stop:1 #361A1E);"
            "  color: #FCA5A5; border: 1px solid #6B2D35; border-radius: 7px;"
            "  padding: 6px 12px; font-size: 11px; font-weight: 600;"
            "}"
            "QPushButton:hover { background: #5E2D34; color: #FFFFFF; }"
        )
        self.rst_btn.clicked.connect(lambda: self.bridge.reset_machine())
        top.addWidget(self.rst_btn)

        self.fs_btn = QPushButton("Fullscreen")
        self.fs_btn.setStyleSheet(mac_btn)
        self.fs_btn.clicked.connect(self._toggle_fullscreen)
        top.addWidget(self.fs_btn)

        for b in (self.load_btn, self.demo_btn, self.ffj_btn, self.cd_btn, self.mute_btn, self.rst_btn, self.fs_btn):
            b.setFocusPolicy(Qt.NoFocus)
            b.setCursor(Qt.PointingHandCursor)
        root.addWidget(toolbar)

        # Main workspace split: Left = VDP Display + Gamepad, Right = macOS Inspector
        main_split = QHBoxLayout()
        main_split.setSpacing(12)

        left_col = QVBoxLayout()
        left_col.setSpacing(10)

        self.video_lbl = VdpCanvasWidget()
        left_col.addWidget(self.video_lbl, 3)

        self.pad_widget = MegaDrivePadModule()
        left_col.addWidget(self.pad_widget, 1)
        main_split.addLayout(left_col, 3)

        # Right macOS-style Inspector pane
        self.right_tabs = QTabWidget()
        self.right_tabs.setFocusPolicy(Qt.NoFocus)
        self.right_tabs.setStyleSheet(
            "QTabWidget::pane { border: 1px solid #2A3042; border-radius: 10px; background: #141720; padding: 6px; }"
            "QTabBar::tab { background: #1C202C; color: #94A3B8; border: 1px solid #2A3042; border-radius: 6px; padding: 6px 14px; margin-right: 4px; font-size: 11px; font-weight: 600; }"
            "QTabBar::tab:selected { background: #262C3D; color: #F8FAFC; border-color: #0A84FF; }"
        )

        # Tab 1: YM2612 + PSG Audio Telemetry
        audio_tab = QWidget()
        audio_lay = QVBoxLayout(audio_tab)
        audio_lay.setSpacing(6)

        ym_card = QFrame()
        ym_card.setStyleSheet("QFrame { background: #1A1E2A; border: 1px solid #282F40; border-radius: 8px; }")
        ym_lay = QVBoxLayout(ym_card)
        ym_lay.setContentsMargins(10, 8, 10, 8)
        ym_lay.setSpacing(4)
        ym_hdr = QLabel("YAMAHA YM2612 (OPN2) · 6-CH FM + DAC")
        ym_hdr.setStyleSheet("color: #34D399; font-weight: bold; font-size: 10px; letter-spacing: 0.6px; border: none;")
        ym_lay.addWidget(ym_hdr)

        self.ym_labels = []
        for ch in range(6):
            lbl = QLabel(f"● CH{ch + 1}  OFF   ALG 0 · BLK 0 · 0x000")
            lbl.setStyleSheet("font-family: 'DejaVu Sans Mono'; font-size: 11px; color: #64748B; padding: 2px 4px; border: none;")
            self.ym_labels.append(lbl)
            ym_lay.addWidget(lbl)
        audio_lay.addWidget(ym_card)

        psg_card = QFrame()
        psg_card.setStyleSheet("QFrame { background: #1A1E2A; border: 1px solid #282F40; border-radius: 8px; }")
        psg_lay = QVBoxLayout(psg_card)
        psg_lay.setContentsMargins(10, 8, 10, 8)
        psg_lay.setSpacing(4)
        psg_hdr = QLabel("TI SN76489 PSG · 3 TONES + NOISE")
        psg_hdr.setStyleSheet("color: #FBBF24; font-weight: bold; font-size: 10px; letter-spacing: 0.6px; border: none;")
        psg_lay.addWidget(psg_hdr)
        self.psg_labels = []
        for ch in range(4):
            name = f"TONE {ch}" if ch < 3 else "NOISE "
            lbl = QLabel(f"● {name}  ATT 15 (OFF) · REG 0x00")
            lbl.setStyleSheet("font-family: 'DejaVu Sans Mono'; font-size: 11px; color: #64748B; padding: 2px 4px; border: none;")
            self.psg_labels.append(lbl)
            psg_lay.addWidget(lbl)
        audio_lay.addWidget(psg_card)
        audio_lay.addStretch()
        self.right_tabs.addTab(audio_tab, "Audio Synth")

        # Tab 2: Architecture & Bus Overview
        bus_tab = QWidget()
        bus_lay = QVBoxLayout(bus_tab)
        bus_card = QFrame()
        bus_card.setStyleSheet("QFrame { background: #1A1E2A; border: 1px solid #282F40; border-radius: 8px; }")
        bc_lay = QVBoxLayout(bus_card)
        self.arch_lbl = QLabel(
            "SEGA MEGA DRIVE / GENESIS\n"
            "─────────────────────────\n"
            "Main CPU   MC68000 @ 7.67 MHz (Big-Endian)\n"
            "Sound CPU  Zilog Z80 @ 3.58 MHz (8 KB SRAM)\n"
            "Video VDP  YM7101 (64 KB VRAM · 64 CRAM)\n"
            "           Plane A/B · Window · 80 Sprites\n"
            "FM Synth   Yamaha YM2612 (6-ch 4-op + DAC)\n"
            "PSG Synth  TI SN76489 (3 sq + 1 LFSR noise)\n"
            "Work RAM   64 KB ($FF0000–$FFFFFF)\n"
            "Joypads    DE-9 ($A10003 / $A10005)"
        )
        self.arch_lbl.setStyleSheet("font-family: 'DejaVu Sans Mono'; font-size: 11px; color: #CBD5E1; padding: 6px; border: none;")
        bc_lay.addWidget(self.arch_lbl)
        bus_lay.addWidget(bus_card)
        bus_lay.addStretch()
        self.right_tabs.addTab(bus_tab, "System Bus")

        main_split.addWidget(self.right_tabs, 1)
        root.addLayout(main_split)

        self.frame_ready.connect(self._render_latest_frame, Qt.QueuedConnection)
        self.status_ready.connect(self._on_status_update, Qt.QueuedConnection)

        self.bridge = MegaDriveRenodeBridge(self._on_pkt, self.status_ready.emit)
        self.pad_widget.pad_state_changed.connect(self.bridge.send_pad_state)
        self.bridge.start(str(self.demo_rom_path))

    @Slot(str)
    def _on_status_update(self, text: str):
        self.status_lbl.setText(text)
        if text.startswith("ONLINE"):
            self.led_lbl.setStyleSheet("color: #22C55E; font-size: 12px;")
        elif text.startswith("ERROR"):
            self.led_lbl.setStyleSheet("color: #EF4444; font-size: 12px;")

    def _on_pkt(self, pkt: bytes):
        with self._pkt_lock:
            self._latest_pkt = pkt
            if self._frame_pending:
                return
            self._frame_pending = True
        self.frame_ready.emit()

    @Slot()
    def _render_latest_frame(self):
        with self._pkt_lock:
            pkt = self._latest_pkt
            self._frame_pending = False
        if not pkt or len(pkt) < 34 + 320 * 224 * 4:
            return

        w, h = struct.unpack_from("<HH", pkt, 4)
        ym_t = pkt[8:22]
        psg_t = pkt[22:30]

        self.video_lbl.set_frame(pkt, w)

        if ym_t != self._last_ym:
            self._last_ym = ym_t
            for ch in range(6):
                b0 = ym_t[ch]
                on = (b0 & 0x80) != 0
                blk = (b0 >> 4) & 7
                alg = b0 & 7
                fnum = ym_t[6 + ch] << 3
                dac_tag = " [DAC]" if (ch == 5 and ym_t[12]) else ""
                lbl = self.ym_labels[ch]
                lbl.setText(f"● CH{ch + 1}  {'ON ' if on else 'OFF'}   ALG {alg} · BLK {blk} · 0x{fnum:03X}{dac_tag}")
                if self._last_ym_on[ch] != on:
                    self._last_ym_on[ch] = on
                    lbl.setStyleSheet(
                        f"font-family: 'DejaVu Sans Mono'; font-size: 11px; padding: 2px 4px; border: none; "
                        f"color: {'#34D399' if on else '#64748B'}; font-weight: {'bold' if on else 'normal'};"
                    )

        if psg_t != self._last_psg:
            self._last_psg = psg_t
            for ch in range(4):
                att = psg_t[ch] & 0x0F
                reg = psg_t[4 + ch]
                name = f"TONE {ch}" if ch < 3 else "NOISE "
                active = att < 15
                lbl = self.psg_labels[ch]
                lbl.setText(f"● {name}  ATT {att:2d} {'(ON) ' if active else '(OFF)'} · REG 0x{reg:02X}")
                if self._last_psg_on[ch] != active:
                    self._last_psg_on[ch] = active
                    lbl.setStyleSheet(
                        f"font-family: 'DejaVu Sans Mono'; font-size: 11px; padding: 2px 4px; border: none; "
                        f"color: {'#FBBF24' if active else '#64748B'}; font-weight: {'bold' if active else 'normal'};"
                    )

    def _load_and_announce(self, rom_path: Path, title: str):
        if not rom_path.exists():
            self.status_lbl.setText(f"Missing ROM: {rom_path}")
            return
        self.status_lbl.setText(f"ONLINE: M68000 + VDP + YM2612 | ROM: {title} ({rom_path.name})")
        self.bridge.load_rom(str(rom_path))

    def _on_load_rom(self):
        roms_dir = REPO_ROOT / "demos/megadrive_m68k_demo/roms"
        start_dir = str(roms_dir if roms_dir.exists() else REPO_ROOT)
        path, _ = QFileDialog.getOpenFileName(
            self, "Load Sega Mega Drive / Genesis ROM", start_dir, "Mega Drive ROMs (*.bin *.md *.gen *.smd);;All Files (*)"
        )
        if path:
            self.bridge.load_rom(path)

    def _toggle_fullscreen(self):
        if self.isFullScreen():
            self.showNormal()
            self.right_tabs.show()
            self.pad_widget.show()
        else:
            self.right_tabs.hide()
            self.pad_widget.hide()
            self.showFullScreen()

    def keyPressEvent(self, event: QKeyEvent):
        if event.key() == Qt.Key_F11:
            self._toggle_fullscreen()
            return
        if event.key() == Qt.Key_Escape and self.isFullScreen():
            self._toggle_fullscreen()
            return
        if self.pad_widget.handle_host_key(event, pressed=True):
            return
        super().keyPressEvent(event)

    def keyReleaseEvent(self, event: QKeyEvent):
        if self.pad_widget.handle_host_key(event, pressed=False):
            return
        super().keyReleaseEvent(event)

    def focusOutEvent(self, event):
        self.pad_widget.clear_all()
        super().focusOutEvent(event)

    def closeEvent(self, event):
        self.bridge.stop()
        super().closeEvent(event)


def main():
    app = QApplication(sys.argv)
    pal = app.palette()
    pal.setColor(QPalette.Window, QColor("#0F1117"))
    app.setPalette(pal)
    win = MegaDriveWorkstationWindow()
    win.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
