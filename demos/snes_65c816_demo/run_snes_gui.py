#!/usr/bin/env python3
"""Super Nintendo (SNES) Modular Workstation — Ricoh 5A22 (65C816) + S-PPU1/2 + Sony SPC700 + Sony S-DSP + Super FX GSU-1."""

import os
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
from PySide6.QtGui import QColor, QImage, QKeyEvent, QPainter, QPalette
from PySide6.QtOpenGLWidgets import QOpenGLWidget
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

from peripherals_ui.gamepad_snes import SnesPadModule  # noqa: E402


def build_snes_demo_rom() -> bytes:
    """Assemble a native 65C816 LoROM (128 KB) SNES demo with Mode 1 parallax BG, OAM sprite & APU synth."""
    rom = bytearray(0x20000)  # 128 KB LoROM

    # LoROM Header at $7FC0 ($00:FFC0)
    rom[0x7FC0:0x7FD5] = b"SAM SNES DEMO 65C816 "
    rom[0x7FD5] = 0x20  # LoROM, SlowROM
    rom[0x7FD6] = 0x00  # ROM only
    rom[0x7FD7] = 0x07  # 128 KB
    rom[0x7FD8] = 0x00  # 0 KB SRAM
    rom[0x7FD9] = 0x01  # North America (NTSC)
    rom[0x7FDA] = 0x00
    rom[0x7FDB] = 0x00
    # Checksum complement / checksum
    rom[0x7FDC] = 0xFF
    rom[0x7FDD] = 0xFF
    rom[0x7FDE] = 0x00
    rom[0x7FDF] = 0x00

    # Native vectors ($7FE0-$7FEF) & Emulation vectors ($7FF0-$7FFF)
    struct.pack_into("<H", rom, 0x7FEA, 0x8200)  # Native NMI
    struct.pack_into("<H", rom, 0x7FFA, 0x8200)  # Emulation NMI
    struct.pack_into("<H", rom, 0x7FFC, 0x8000)  # RESET -> $8000

    # --- Helper micro-assembler for 65C816 ---
    pc = 0x0000  # File offset ($0000 -> $8000 in LoROM)

    def emit(*bs):
        nonlocal pc
        for b in bs:
            rom[pc] = b & 0xFF
            pc += 1

    def emit16(w):
        emit(w & 0xFF, (w >> 8) & 0xFF)

    # $8000: Init 65C816 + PPU
    emit(0x78)              # SEI
    emit(0x18, 0xFB)        # CLC; XCE (enter Native mode)
    emit(0xC2, 0x30)        # REP #$30 (16-bit A, X, Y)
    emit(0xA9); emit16(0x1FFF)
    emit(0x1B)              # TCS (SP = $1FFF)
    emit(0xE2, 0x20)        # SEP #$20 (8-bit A, 16-bit X, Y)

    # Force blank
    emit(0xA9, 0x80, 0x8D); emit16(0x2100)  # LDA #$80; STA $2100
    # Mode 1
    emit(0xA9, 0x01, 0x8D); emit16(0x2105)  # STA $2105
    # BG1SC = $04 (VRAM $0400, 32x32), BG2SC = $08 (VRAM $0800, 32x32)
    emit(0xA9, 0x04, 0x8D); emit16(0x2107)
    emit(0xA9, 0x08, 0x8D); emit16(0x2108)
    # BG12NBA = $11 (CHR at VRAM $1000)
    emit(0xA9, 0x11, 0x8D); emit16(0x210B)
    # OBSEL = $02 (OBJ CHR at VRAM $4000, 8x8 & 16x16)
    emit(0xA9, 0x02, 0x8D); emit16(0x2101)

    # Load CGRAM palette (32 bytes at $8400 -> CGRAM 0..15) and Sprite palette (CGRAM 128..143)
    emit(0xA9, 0x00, 0x8D); emit16(0x2121)  # CGADD = 0
    emit(0xA2); emit16(0x0000)              # LDX #0
    # loop_pal1:
    loop_pal1 = pc
    emit(0xBD); emit16(0x8400)              # LDA $8400,X
    emit(0x8D); emit16(0x2122)              # STA $2122
    emit(0xE8)                              # INX
    emit(0xE0); emit16(0x0020)              # CPX #32
    emit(0xD0, (loop_pal1 - (pc + 2)) & 0xFF)

    emit(0xA9, 0x80, 0x8D); emit16(0x2121)  # CGADD = 128 (Sprite pal 0)
    emit(0xA2); emit16(0x0000)
    loop_pal2 = pc
    emit(0xBD); emit16(0x8420)              # LDA $8420,X
    emit(0x8D); emit16(0x2122)
    emit(0xE8)
    emit(0xE0); emit16(0x0020)
    emit(0xD0, (loop_pal2 - (pc + 2)) & 0xFF)

    # VMAIN = $80 (inc on $2119)
    emit(0xA9, 0x80, 0x8D); emit16(0x2115)

    # Load 4bpp CHR tiles (128 bytes = 4 tiles) to VRAM $1000
    emit(0xA9, 0x00, 0x8D); emit16(0x2116)
    emit(0xA9, 0x10, 0x8D); emit16(0x2117)
    emit(0xA2); emit16(0x0000)
    loop_chr = pc
    emit(0xBD); emit16(0x8440)              # LDA $8440,X
    emit(0x8D); emit16(0x2118)
    emit(0xBD); emit16(0x8441)              # LDA $8441,X
    emit(0x8D); emit16(0x2119)
    emit(0xE8, 0xE8)                        # INX; INX
    emit(0xE0); emit16(0x0080)              # CPX #128
    emit(0xD0, (loop_chr - (pc + 2)) & 0xFF)

    # Load Sprite CHR tile to VRAM $4000 (tile 0 & 1)
    emit(0xA9, 0x00, 0x8D); emit16(0x2116)
    emit(0xA9, 0x40, 0x8D); emit16(0x2117)
    emit(0xA2); emit16(0x0000)
    loop_schr = pc
    emit(0xBD); emit16(0x84C0)
    emit(0x8D); emit16(0x2118)
    emit(0xBD); emit16(0x84C1)
    emit(0x8D); emit16(0x2119)
    emit(0xE8, 0xE8)
    emit(0xE0); emit16(0x0040)
    emit(0xD0, (loop_schr - (pc + 2)) & 0xFF)

    # Fill BG1 tilemap at VRAM $0400 (32x32): sky (tile 0) top, grass (tile 1) row 20, brick (tile 2) rows 21..27
    emit(0xA9, 0x00, 0x8D); emit16(0x2116)
    emit(0xA9, 0x04, 0x8D); emit16(0x2117)
    emit(0xA2); emit16(0x0000)
    loop_map1 = pc
    emit(0xE0); emit16(20 * 32)
    emit(0xB0, 0x07)                        # BCS grass_check
    emit(0xA9, 0x00, 0x80, 0x0A)            # LDA #0; BRA write_t
    # grass_check:
    emit(0xE0); emit16(21 * 32)
    emit(0xB0, 0x04)
    emit(0xA9, 0x01, 0x80, 0x02)            # LDA #1; BRA write_t
    emit(0xA9, 0x02)                        # LDA #2
    # write_t:
    emit(0x8D); emit16(0x2118)
    emit(0xA9, 0x00, 0x8D); emit16(0x2119)
    emit(0xE8)
    emit(0xE0); emit16(32 * 32)
    emit(0xD0, (loop_map1 - (pc + 2)) & 0xFF)

    # Fill BG2 tilemap at VRAM $0800 with distant stars/clouds (tile 3 every 7th cell)
    emit(0xA9, 0x00, 0x8D); emit16(0x2116)
    emit(0xA9, 0x08, 0x8D); emit16(0x2117)
    emit(0xA2); emit16(0x0000)
    loop_map2 = pc
    emit(0x8A)                              # TXA
    emit(0x29, 0x07)                        # AND #$07
    emit(0xD0, 0x04)
    emit(0xA9, 0x03, 0x80, 0x02)
    emit(0xA9, 0x00)
    emit(0x8D); emit16(0x2118)
    emit(0xA9, 0x00, 0x8D); emit16(0x2119)
    emit(0xE8)
    emit(0xE0); emit16(32 * 32)
    emit(0xD0, (loop_map2 - (pc + 2)) & 0xFF)

    # Init WRAM variables ($00: scroll_x, $02: spr_x, $03: spr_y, $04: prev_pad_hi, $05: note_idx)
    emit(0xA9, 0x00, 0x85, 0x00, 0x85, 0x01)
    emit(0xA9, 120, 0x85, 0x02)             # spr_x = 120
    emit(0xA9, 110, 0x85, 0x03)             # spr_y = 110
    emit(0xA9, 0x00, 0x85, 0x04, 0x85, 0x05)

    # Enable BG1 + BG2 + OBJ ($13 -> $212C), Brightness 15 ($0F -> $2100), Enable NMI ($80 -> $4200)
    emit(0xA9, 0x13, 0x8D); emit16(0x212C)
    emit(0xA9, 0x0F, 0x8D); emit16(0x2100)
    emit(0xA9, 0x80, 0x8D); emit16(0x4200)
    emit(0x58)                              # CLI

    # Main idle loop (WAI)
    main_loop = pc
    emit(0xCB)                              # WAI
    emit(0x80, (main_loop - (pc + 2)) & 0xFF)

    # --- NMI Handler at $8200 (file offset $0200) ---
    pc = 0x0200
    emit(0x48, 0xDA)                        # PHA; PHX
    emit(0xAD); emit16(0x4210)              # Clear NMI flag

    # Scroll BG1 (+1 px/frame) & BG2 (+1/2 px/frame)
    emit(0xE6, 0x00)                        # INC $00
    emit(0xD0, 0x02)
    emit(0xE6, 0x01)
    emit(0xA5, 0x00, 0x8D); emit16(0x210D)  # BG1HOFS
    emit(0xA5, 0x01, 0x8D); emit16(0x210D)
    emit(0xA5, 0x00, 0x4A, 0x8D); emit16(0x210F)  # BG2HOFS
    emit(0xA9, 0x00, 0x8D); emit16(0x210F)

    # Read Joypad 1 ($4219 = B,Y,Sel,Start,U,D,L,R; $4218 = A,X,L,R,0,0,0,0)
    emit(0xAD); emit16(0x4219)              # A = pad_hi
    emit(0x85, 0x06)                        # save pad_hi in $06
    emit(0x29, 0x08)                        # Up?
    emit(0xF0, 0x04)
    emit(0xC6, 0x03, 0xC6, 0x03)            # DEC spr_y x2
    emit(0xA5, 0x06, 0x29, 0x04)            # Down?
    emit(0xF0, 0x04)
    emit(0xE6, 0x03, 0xE6, 0x03)            # INC spr_y x2
    emit(0xA5, 0x06, 0x29, 0x02)            # Left?
    emit(0xF0, 0x04)
    emit(0xC6, 0x02, 0xC6, 0x02)            # DEC spr_x x2
    emit(0xA5, 0x06, 0x29, 0x01)            # Right?
    emit(0xF0, 0x04)
    emit(0xE6, 0x02, 0xE6, 0x02)            # INC spr_x x2

    # Trigger APU note on $4218 (A/X/L/R) or $4219 (B/Y) rising edge
    emit(0xAD); emit16(0x4218)
    emit(0x05, 0x06)                        # ORA pad_hi
    emit(0x29, 0xF0)                        # Any action button?
    emit(0xF0, 0x1E)                        # skip if none
    emit(0xC5, 0x04)                        # CMP prev_btn
    emit(0xF0, 0x1A)                        # skip if held
    emit(0x85, 0x04)                        # save prev_btn
    emit(0xA6, 0x05)                        # LDX note_idx
    emit(0xBD); emit16(0x8500)              # LDA notes,X
    emit(0x8D); emit16(0x2142)              # port 2 = note
    emit(0xA9, 0x00, 0x8D); emit16(0x2140)  # voice 0
    emit(0xA9, 0x01, 0x8D); emit16(0x2143)  # triangle wave
    emit(0xA9, 0xFE, 0x8D); emit16(0x2141)  # trigger!
    emit(0xE6, 0x05)
    emit(0xA5, 0x05, 0x29, 0x07, 0x85, 0x05)
    emit(0x80, 0x04)
    # no_btn:
    emit(0xA5, 0x06, 0x0D); emit16(0x4218)
    emit(0x29, 0xF0, 0x85, 0x04)

    # Update OAM sprite 0
    emit(0xA9, 0x00, 0x8D); emit16(0x2102)
    emit(0xA9, 0x00, 0x8D); emit16(0x2103)
    emit(0xA5, 0x02, 0x8D); emit16(0x2104)  # X
    emit(0xA5, 0x03, 0x8D); emit16(0x2104)  # Y
    emit(0xA9, 0x00, 0x8D); emit16(0x2104)  # Tile 0
    emit(0xA9, 0x30, 0x8D); emit16(0x2104)  # Attr (prio 3, pal 0)

    emit(0xFA, 0x68, 0x40)                  # PLX; PLA; RTI

    # --- Data at $8400 (file offset $0400) ---
    # BG Palette (16 BGR15 colors = 32 bytes)
    bg_pal = [
        0x4A08, 0x7FFF, 0x03E0, 0x02A0, 0x0180, 0x15B5, 0x294A, 0x03FF,
        0x7E00, 0x7C1F, 0x5294, 0x3DEF, 0x1CE7, 0x001F, 0x021F, 0x0000,
    ]
    for i, c in enumerate(bg_pal):
        struct.pack_into("<H", rom, 0x0400 + i * 2, c)

    # Sprite Palette at $8420
    spr_pal = [
        0x0000, 0x7FFF, 0x7C1F, 0x5415, 0x03FF, 0x021F, 0x001F, 0x7FE0,
        0x7C00, 0x3FFF, 0x294A, 0x14A5, 0x03E0, 0x7E00, 0x5294, 0x0000,
    ]
    for i, c in enumerate(spr_pal):
        struct.pack_into("<H", rom, 0x0420 + i * 2, c)

    # 4bpp Tiles at $8440 (32 bytes per tile: planes 0/1 interleaved 16B, planes 2/3 interleaved 16B)
    # Tile 0: sky (all 0)
    # Tile 1: grass top (color 2 & 3)
    for row in range(8):
        p0 = 0xFF if row < 3 else 0xAA
        p1 = 0x00 if row < 2 else 0x55
        p2 = 0x00
        p3 = 0x00
        rom[0x0440 + 32 + row * 2] = p0
        rom[0x0440 + 32 + row * 2 + 1] = p1
        rom[0x0440 + 32 + 16 + row * 2] = p2
        rom[0x0440 + 32 + 16 + row * 2 + 1] = p3
    # Tile 2: dirt/brick (color 5 & 6)
    for row in range(8):
        b = 0xFF if row in (0, 4) else 0x81
        rom[0x0440 + 64 + row * 2] = b ^ 0xFF
        rom[0x0440 + 64 + row * 2 + 1] = 0x00
        rom[0x0440 + 64 + 16 + row * 2] = 0xFF
        rom[0x0440 + 64 + 16 + row * 2 + 1] = 0x00
    # Tile 3: bright star/cloud (color 1)
    for row in range(8):
        m = 0x18 if row in (2, 5) else (0x3C if row in (3, 4) else 0x00)
        rom[0x0440 + 96 + row * 2] = m

    # Sprite Tile 0 at $84C0 (SNES purple/gold star ship)
    ship_rows = [0x18, 0x3C, 0x7E, 0xFF, 0xFF, 0x7E, 0x3C, 0x18]
    for row, m in enumerate(ship_rows):
        rom[0x04C0 + row * 2] = m
        rom[0x04C0 + row * 2 + 1] = 0x00
        rom[0x04C0 + 16 + row * 2] = 0x3C if 2 <= row <= 5 else 0x00

    # Arpeggio notes at $8500 (C5, E5, G5, B5, C6, G5, E5, D5)
    notes = [72, 76, 79, 83, 84, 79, 76, 74]
    for i, n in enumerate(notes):
        rom[0x0500 + i] = n

    return bytes(rom)


class SnesRenodeBridge:
    """Manages Renode headless process, binary video/telemetry stream, and fast ROM/input IPC."""

    def __init__(self, on_frame_cb, on_status_cb):
        self.on_frame_cb = on_frame_cb
        self.on_status_cb = on_status_cb
        self.mon_port = self._free_port()
        self.tel_port = self._free_port()
        self._proc = None
        self._tel_sock = None
        self._mon_sock = None
        self._stop = threading.Event()
        self._tmpdir = None

    @staticmethod
    def _free_port() -> int:
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
            s.bind(("127.0.0.1", 0))
            return s.getsockname()[1]

    def start(self, initial_rom: str):
        self._tmpdir = tempfile.mkdtemp(prefix="snes_renode_")
        repl = Path(self._tmpdir) / "snes.repl"
        resc = Path(self._tmpdir) / "snes.resc"
        repl.write_text(
            "cpu: CPU.Wdc65816 @ sysbus\n"
            '    cpuType: "wdc65816"\n\n'
            "snesbus: Memory.SnesMemoryMap @ sysbus 0x000000\n"
        )
        resc.write_text(
            f'include @{REPO_ROOT / "targets/wdc_65816/core/Wdc65816.cs"}\n'
            f'include @{REPO_ROOT / "targets/wdc_65816/snes/SnesJoypad.cs"}\n'
            f'include @{REPO_ROOT / "targets/wdc_65816/snes/SnesDsp.cs"}\n'
            f'include @{REPO_ROOT / "targets/wdc_65816/snes/SnesSpc700.cs"}\n'
            f'include @{REPO_ROOT / "targets/wdc_65816/snes/SnesApu.cs"}\n'
            f'include @{REPO_ROOT / "targets/wdc_65816/snes/SnesPpu.cs"}\n'
            f'include @{REPO_ROOT / "targets/wdc_65816/snes/SnesSuperFx.cs"}\n'
            f'include @{REPO_ROOT / "targets/wdc_65816/snes/SnesMemoryMap.cs"}\n'
            'mach create "snes"\n'
            'emulation SetGlobalQuantum "0.001"\n'
            'emulation SetGlobalAdvanceImmediately true\n'
            f"machine LoadPlatformDescription @{repl}\n"
            "sysbus.snesbus AttachCpu sysbus.cpu\n"
            f'sysbus.snesbus LoadRom "{initial_rom}"\n'
            f"sysbus.snesbus StartStreamServer {self.tel_port}\n"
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
                self.on_status_cb("ONLINE: Ricoh 5A22 (65C816) + S-PPU1/2 (5C77/5C78) + Sony SPC700 + Sony S-DSP")
                self._recv_frames(ts)
                return
            except OSError:
                time.sleep(0.25)
        self.on_status_cb("ERROR: Failed to connect to SNES telemetry stream")

    def _recv_frames(self, sock: socket.socket):
        pkt_size = 34 + 256 * 224 * 4
        buf = bytearray()
        while not self._stop.is_set():
            try:
                chunk = sock.recv(65536)
                if not chunk:
                    break
                buf.extend(chunk)
                while len(buf) >= pkt_size:
                    if buf[:4] == b"SN60" and len(buf) < pkt_size * 2:
                        idx = 0
                    else:
                        idx = buf.rfind(b"SN60", 0, len(buf) - pkt_size + 4)
                        if idx < 0:
                            idx = buf.find(b"SN60")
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

    def send_joypad(self, port: int, mask: int):
        if self._tel_sock is not None:
            try:
                self._tel_sock.sendall(struct.pack("<BBH", 0x01, port & 1, mask & 0xFFFF))
            except OSError:
                pass

    def set_mute(self, muted: bool):
        if self._tel_sock is not None:
            try:
                self._tel_sock.sendall(struct.pack("<BB", 0x02, 1 if muted else 0))
            except OSError:
                pass

    def load_rom(self, path: str):
        if self._tel_sock is not None:
            try:
                b = path.encode("utf-8")
                self._tel_sock.sendall(struct.pack("<BH", 0x03, len(b)) + b)
                return
            except OSError:
                pass

    def reset(self):
        if self._tel_sock is not None:
            try:
                self._tel_sock.sendall(b"\x04")
            except OSError:
                pass

    def stop(self):
        self._stop.set()
        for s in (self._tel_sock, self._mon_sock):
            if s is not None:
                try:
                    s.close()
                except OSError:
                    pass
        if self._proc is not None and self._proc.poll() is None:
            self._proc.terminate()
            try:
                self._proc.wait(timeout=2.0)
            except subprocess.TimeoutExpired:
                self._proc.kill()


class PpuCanvasWidget(QOpenGLWidget):
    """GPU-accelerated S-PPU canvas under XCB/XWayland (eliminates 16ms/33ms Wayland SHM judder when maximized)."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setUpdateBehavior(QOpenGLWidget.NoPartialUpdate)
        self.setMinimumSize(512, 448)
        self._pkt_ref = None
        self._qimg = None

    def set_frame(self, pkt: bytes):
        arr = np.frombuffer(pkt, dtype=np.uint32, offset=34, count=256 * 224).reshape((224, 256))
        self._pkt_ref = pkt
        self._qimg = QImage(arr.data, 256, 224, arr.strides[0], QImage.Format_RGB32)
        self.update()

    def paintGL(self):
        p = QPainter(self)
        r = self.rect()
        p.fillRect(r, Qt.black)
        if self._qimg is not None and not self._qimg.isNull():
            p.setRenderHint(QPainter.SmoothPixmapTransform, False)
            iw, ih = self._qimg.width(), self._qimg.height()
            rw, rh = r.width(), r.height()
            if rw > 0 and rh > 0:
                scale = min(rw / iw, rh / ih)
                tw, th = int(iw * scale), int(ih * scale)
                tx = (rw - tw) // 2
                ty = (rh - th) // 2
                p.drawImage(QRect(tx, ty, tw, th), self._qimg)
        p.end()


class SnesWorkstationWindow(QMainWindow):
    frame_ready = Signal()
    status_ready = Signal(str)

    def __init__(self):
        super().__init__()
        self.setWindowTitle("Super Nintendo (SNES) Workstation — Ricoh 5A22 • S-PPU1/2 • Sony SPC700 • Sony S-DSP")
        self.resize(1180, 760)
        self._frame_lock = threading.Lock()
        self._latest_pkt = None
        self._frame_pending = False
        self._dialog_open = False
        self._muted = False

        self._demo_rom_path = Path(tempfile.gettempdir()) / "sam_snes_demo.sfc"
        self._demo_rom_path.write_bytes(build_snes_demo_rom())

        self._build_ui()
        self.frame_ready.connect(self._update_frame)
        self.status_ready.connect(self._on_status)

        self.bridge = SnesRenodeBridge(self._on_pkt, self.status_ready.emit)
        self.bridge.start(str(self._demo_rom_path))

    def _build_ui(self):
        root = QWidget()
        root.setStyleSheet("background: #0F1117; color: #E2E8F0; font-family: 'DejaVu Sans';")
        self.setCentralWidget(root)
        main = QVBoxLayout(root)
        main.setContentsMargins(12, 10, 12, 10)
        main.setSpacing(8)

        # Header Bar
        hdr = QHBoxLayout()
        title = QLabel("SNES  |  Ricoh 5A22 • S-PPU1/2 • Sony SPC700 • Sony S-DSP • GSU-1")
        title.setStyleSheet("font-size: 14px; font-weight: bold; color: #C084FC;")
        hdr.addWidget(title)
        hdr.addStretch(1)

        for label, cb in [
            ("Load ROM (.sfc/.smc)", self._on_load_rom),
            ("Built-in Demo", self._on_demo_rom),
            ("Reset", lambda: self.bridge.reset()),
        ]:
            btn = QPushButton(label)
            btn.setFocusPolicy(Qt.NoFocus)
            btn.setStyleSheet(
                "QPushButton { background: #1E293B; color: #E2E8F0; border: 1px solid #334155; "
                "border-radius: 6px; padding: 5px 12px; font-weight: bold; } "
                "QPushButton:hover { background: #334155; border-color: #A855F7; }"
            )
            btn.clicked.connect(cb)
            hdr.addWidget(btn)

        self.mute_btn = QPushButton("Audio: ON")
        self.mute_btn.setFocusPolicy(Qt.NoFocus)
        self.mute_btn.setStyleSheet(
            "QPushButton { background: #312E81; color: #E9D5FF; border: 1px solid #7C3AED; "
            "border-radius: 6px; padding: 5px 12px; font-weight: bold; }"
        )
        self.mute_btn.clicked.connect(self._toggle_mute)
        hdr.addWidget(self.mute_btn)

        fs_btn = QPushButton("Fullscreen (F11)")
        fs_btn.setFocusPolicy(Qt.NoFocus)
        fs_btn.setStyleSheet(
            "QPushButton { background: #1E293B; color: #E2E8F0; border: 1px solid #334155; "
            "border-radius: 6px; padding: 5px 12px; font-weight: bold; }"
        )
        fs_btn.clicked.connect(self._toggle_fullscreen)
        hdr.addWidget(fs_btn)
        main.addLayout(hdr)

        # Body: Left (PPU + Pad) | Right (Inspector Tabs)
        body = QHBoxLayout()
        body.setSpacing(10)

        left = QVBoxLayout()
        left.setSpacing(8)
        self.ppu_canvas = PpuCanvasWidget()
        left.addWidget(self.ppu_canvas, stretch=1)

        self.pad_widget = SnesPadModule()
        self.pad_widget.state_changed.connect(lambda m: self.bridge.send_joypad(0, m))
        left.addWidget(self.pad_widget)
        body.addLayout(left, stretch=3)

        self.right_tabs = QTabWidget()
        self.right_tabs.setFixedWidth(340)
        self.right_tabs.setStyleSheet(
            "QTabWidget::pane { border: 1px solid #2A3042; background: #151923; border-radius: 8px; } "
            "QTabBar::tab { background: #1E293B; color: #94A3B8; padding: 6px 12px; border-top-left-radius: 6px; border-top-right-radius: 6px; } "
            "QTabBar::tab:selected { background: #2E1065; color: #F3E8FF; font-weight: bold; }"
        )

        # Tab 1: 65C816 + PPU Inspector
        cpu_tab = QWidget()
        cl = QVBoxLayout(cpu_tab)
        grid = QGridLayout()
        self.reg_labels = {}
        fields = ["PC", "A", "X", "Y", "SP", "P", "DBR", "PBR", "MODE", "BGMODE", "INIDISP", "TM", "APU0", "APU1", "MAP"]
        for i, name in enumerate(fields):
            k = QLabel(name)
            k.setStyleSheet("color: #94A3B8; font-weight: bold; font-size: 11px;")
            v = QLabel("----")
            v.setStyleSheet("color: #C084FC; font-family: 'DejaVu Sans Mono'; font-size: 12px;")
            grid.addWidget(k, i, 0)
            grid.addWidget(v, i, 1)
            self.reg_labels[name] = v
        cl.addLayout(grid)
        cl.addStretch(1)
        self.right_tabs.addTab(cpu_tab, "5A22 • PPU1/2 • Sony S-DSP")

        body.addWidget(self.right_tabs)
        main.addLayout(body, stretch=1)

        self.status_lbl = QLabel("Starting Renode Ricoh 5A22 + S-PPU1/2 + Sony SPC700/S-DSP...")
        self.status_lbl.setStyleSheet("color: #94A3B8; font-size: 11px;")
        main.addWidget(self.status_lbl)

    def _on_pkt(self, pkt: bytes):
        if self._dialog_open:
            return
        emit_now = False
        with self._frame_lock:
            self._latest_pkt = pkt
            if not self._frame_pending:
                self._frame_pending = True
                emit_now = True
        if emit_now:
            self.frame_ready.emit()

    @Slot()
    def _update_frame(self):
        with self._frame_lock:
            pkt = self._latest_pkt
            self._frame_pending = False
        if pkt is None:
            return
        self.ppu_canvas.set_frame(pkt)
        if self.right_tabs.isHidden():
            return
        pc = pkt[4] | (pkt[5] << 8) | (pkt[6] << 16)
        emu = pkt[7]
        a, x, y, sp = struct.unpack_from("<HHHH", pkt, 8)
        p, dbr, pbr, bgm, ini, tm, apu0, apu1, hi = pkt[16:25]
        self.reg_labels["PC"].setText(f"${pc:06X}")
        self.reg_labels["A"].setText(f"${a:04X}")
        self.reg_labels["X"].setText(f"${x:04X}")
        self.reg_labels["Y"].setText(f"${y:04X}")
        self.reg_labels["SP"].setText(f"${sp:04X}")
        self.reg_labels["P"].setText(f"${p:02X}")
        self.reg_labels["DBR"].setText(f"${dbr:02X}")
        self.reg_labels["PBR"].setText(f"${pbr:02X}")
        self.reg_labels["MODE"].setText("6502 Emu" if emu else "Native 16b")
        self.reg_labels["BGMODE"].setText(f"Mode {bgm}")
        self.reg_labels["INIDISP"].setText(f"${ini:02X}")
        self.reg_labels["TM"].setText(f"${tm:02X}")
        self.reg_labels["APU0"].setText(f"${apu0:02X}")
        self.reg_labels["APU1"].setText(f"${apu1:02X}")
        self.reg_labels["MAP"].setText("HiROM" if hi else "LoROM")

    @Slot(str)
    def _on_status(self, msg: str):
        self.status_lbl.setText(msg)

    def _toggle_mute(self):
        self._muted = not self._muted
        self.bridge.set_mute(self._muted)
        self.mute_btn.setText("Audio: MUTED" if self._muted else "Audio: ON")

    def _on_demo_rom(self):
        self.bridge.load_rom(str(self._demo_rom_path))
        self.status_lbl.setText("ONLINE: Built-in SNES 65C816 Demo ROM")

    def _on_load_rom(self):
        roms_dir = REPO_ROOT / "demos/snes_65c816_demo/roms"
        start_dir = str(roms_dir if roms_dir.exists() else REPO_ROOT)
        self._dialog_open = True
        try:
            path, _ = QFileDialog.getOpenFileName(
                self,
                "Load Super Nintendo ROM",
                start_dir,
                "SNES ROMs (*.sfc *.smc *.fig *.bin);;All Files (*)",
                options=QFileDialog.Option.DontUseNativeDialog,
            )
        finally:
            self._dialog_open = False
        if path:
            self.bridge.load_rom(path)
            self.status_lbl.setText(f"ONLINE: Loaded {Path(path).name}")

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
    if sys.platform.startswith("linux") and os.environ.get("DISPLAY"):
        os.environ.setdefault("QT_QPA_PLATFORM", "xcb")
    app = QApplication(sys.argv)
    pal = app.palette()
    pal.setColor(QPalette.Window, QColor("#0F1117"))
    app.setPalette(pal)
    win = SnesWorkstationWindow()
    win.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
