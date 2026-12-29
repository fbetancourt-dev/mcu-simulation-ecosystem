#!/usr/bin/env python3
"""
Sega Mega Drive / Genesis Silicon Music Player (VGM · VGZ · MIDI)
Drives the real C# MegaDriveYm2612 (OPN2) + MegaDrivePsg (SN76489) silicon engine
with 44.1 kHz PipeWire audio, live stereo oscilloscope, GD3 metadata, and 6+4 channel telemetry.
"""

from __future__ import annotations

import os
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path
from typing import List

from PySide6.QtCore import QPointF, QRect, Qt, Signal, Slot
from PySide6.QtGui import QBrush, QColor, QPainter, QPainterPath, QPalette, QPen
from PySide6.QtWidgets import (
    QApplication,
    QFileDialog,
    QFrame,
    QHBoxLayout,
    QLabel,
    QListWidget,
    QListWidgetItem,
    QMainWindow,
    QPushButton,
    QSlider,
    QVBoxLayout,
    QWidget,
)

PLAYER_DIR = Path(__file__).resolve().parent
ENGINE_DLL = PLAYER_DIR / "engine/bin/Release/net8.0/VgmSiliconEngine.dll"
SAMPLE_DIR = PLAYER_DIR / "music"

from midi_to_vgm import FM_PATCHES, OP_OFFSETS, _midi_note_to_ym, convert_midi_to_vgm  # noqa: E402


def build_demo_chiptune_vgm(out_path: Path) -> Path:
    """Synthesize a lively 16-bit Mega Drive demo track (FM Bass + Lead + Arpeggio + PSG Noise) in VGM 1.50."""
    vgm = bytearray()

    def write_ym(ch: int, reg: int, val: int):
        vgm.extend((0x52 if ch < 3 else 0x53, reg & 0xFF, val & 0xFF))

    def load_patch(ch: int, name: str):
        alg, fb, dt_mul, tl, rs_ar, am_d1r, d2r, d1l_rr = FM_PATCHES[name]
        c_off = ch % 3
        write_ym(ch, 0xB0 + c_off, ((fb & 7) << 3) | (alg & 7))
        write_ym(ch, 0xB4 + c_off, 0xC0)
        for op in range(4):
            r_off = OP_OFFSETS[op] + c_off
            write_ym(ch, 0x30 + r_off, dt_mul[op])
            write_ym(ch, 0x40 + r_off, tl[op])
            write_ym(ch, 0x50 + r_off, rs_ar[op])
            write_ym(ch, 0x60 + r_off, am_d1r[op])
            write_ym(ch, 0x70 + r_off, d2r[op])
            write_ym(ch, 0x80 + r_off, d1l_rr[op])
            write_ym(ch, 0x90 + r_off, 0x00)

    load_patch(0, "fm_bass")
    load_patch(1, "synth_lead")
    load_patch(2, "brass")
    for pc in range(4):
        vgm.extend((0x50, 0x9F | (pc << 5)))

    bass_seq = [36, 36, 48, 36, 39, 39, 51, 39, 41, 41, 53, 41, 43, 46, 48, 43]
    lead_seq = [60, 63, 67, 72, 70, 67, 63, 67, 65, 68, 72, 77, 75, 74, 72, 67]
    step_samples = 5880  # ~112.5 BPM 16th note
    total_samples = 0

    def wait_n(n: int):
        nonlocal total_samples
        total_samples += n
        while n > 0:
            s = min(n, 65535)
            vgm.extend((0x61, s & 0xFF, (s >> 8) & 0xFF))
            n -= s

    def trigger_fm(ch: int, midi_note: int):
        blk, fn = _midi_note_to_ym(midi_note)
        c_off = ch % 3
        kch = ch if ch < 3 else ch + 1
        write_ym(0, 0x28, kch)
        write_ym(ch, 0xA4 + c_off, ((blk & 7) << 3) | ((fn >> 8) & 7))
        write_ym(ch, 0xA0 + c_off, fn & 0xFF)
        write_ym(0, 0x28, 0xF0 | kch)

    for rep in range(2):
        for i in range(16):
            trigger_fm(0, bass_seq[i])
            if (i % 2) == 0 or rep == 1:
                trigger_fm(1, lead_seq[i] + (12 if rep == 1 and (i % 4) == 3 else 0))
            if (i % 4) == 0:
                trigger_fm(2, bass_seq[i] + 24)
            # PSG hi-hat / snare
            if (i % 4) == 2:
                vgm.extend((0x50, 0xE5, 0x50, 0xF2))
            else:
                vgm.extend((0x50, 0xE4, 0x50, 0xF6))
            wait_n(step_samples // 2)
            vgm.extend((0x50, 0xFF))  # Mute noise tail
            wait_n(step_samples - (step_samples // 2))

    vgm.append(0x66)
    hdr = bytearray(0x40)
    hdr[0:4] = b"Vgm "
    struct.pack_into("<I", hdr, 0x04, (0x40 + len(vgm)) - 4)
    struct.pack_into("<I", hdr, 0x08, 0x00000150)
    struct.pack_into("<I", hdr, 0x0C, 3579545)
    struct.pack_into("<I", hdr, 0x18, total_samples)
    struct.pack_into("<I", hdr, 0x1C, 0x40 - 0x1C)
    struct.pack_into("<I", hdr, 0x20, total_samples)
    struct.pack_into("<I", hdr, 0x2C, 7670454)
    struct.pack_into("<I", hdr, 0x34, 0x0C)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(bytes(hdr) + bytes(vgm))
    return out_path


class VgmEngineClient:
    """Manages VgmSiliconEngine subprocess and 60 FPS binary telemetry/control socket."""

    def __init__(self, on_pkt_cb, on_meta_cb):
        self.on_pkt_cb = on_pkt_cb
        self.on_meta_cb = on_meta_cb
        self.port = self._free_port()
        self._proc = None
        self._sock = None
        self._tx_lock = threading.Lock()
        self._stop = threading.Event()

    @staticmethod
    def _free_port() -> int:
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
            s.bind(("127.0.0.1", 0))
            return s.getsockname()[1]

    def start(self):
        self._proc = subprocess.Popen(
            ["dotnet", str(ENGINE_DLL), str(self.port)],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        threading.Thread(target=self._connect_loop, daemon=True).start()

    def _connect_loop(self):
        for _ in range(60):
            if self._stop.is_set():
                return
            try:
                s = socket.create_connection(("127.0.0.1", self.port), timeout=2.0)
                s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                s.settimeout(None)
                self._sock = s
                self._rx_loop(s)
                return
            except OSError:
                time.sleep(0.1)

    def _rx_loop(self, sock: socket.socket):
        buf = bytearray()
        while not self._stop.is_set():
            try:
                chunk = sock.recv(16384)
                if not chunk:
                    break
                buf.extend(chunk)
                while len(buf) >= 6:
                    if buf[:4] == b"VG60":
                        if len(buf) < 163:
                            break
                        pkt = bytes(buf[:163])
                        del buf[:163]
                        self.on_pkt_cb(pkt)
                    elif buf[:4] == b"META":
                        mlen = struct.unpack_from("<H", buf, 4)[0]
                        if len(buf) < 6 + mlen:
                            break
                        msg = bytes(buf[6:6 + mlen]).decode("utf-8", errors="ignore").strip()
                        del buf[:6 + mlen]
                        self.on_meta_cb(msg)
                    else:
                        idx_v = buf.find(b"VG60")
                        idx_m = buf.find(b"META")
                        cands = [x for x in (idx_v, idx_m) if x >= 0]
                        if not cands:
                            del buf[:-3]
                            break
                        del buf[:min(cands)]
            except OSError:
                break

    def send_cmd(self, cmd: str):
        if not self._sock:
            return
        with self._tx_lock:
            try:
                self._sock.sendall((cmd.strip() + "\n").encode("utf-8"))
            except OSError:
                pass

    def stop(self):
        self._stop.set()
        self.send_cmd("QUIT")
        if self._sock:
            try:
                self._sock.close()
            except OSError:
                pass
        if self._proc:
            self._proc.terminate()
            try:
                self._proc.wait(timeout=2)
            except subprocess.TimeoutExpired:
                self._proc.kill()


class OscilloscopeWidget(QWidget):
    """Single-pass HiDPI-safe stereo waveform oscilloscope (zero nested QSS border-radius)."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setAutoFillBackground(True)
        pal = self.palette()
        pal.setColor(QPalette.Window, QColor("#0F1117"))
        self.setPalette(pal)
        self.setMinimumHeight(140)
        self._left = [0] * 64
        self._right = [0] * 64

    def set_scope(self, left_bytes: bytes, right_bytes: bytes):
        self._left = list(struct.unpack("64b", left_bytes))
        self._right = list(struct.unpack("64b", right_bytes))
        self.update()

    def paintEvent(self, event):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing, True)
        r = self.rect()
        p.fillRect(r, QColor("#0F1117"))
        p.setBrush(QBrush(QColor("#090B10")))
        p.setPen(QPen(QColor("#2A3042"), 1))
        p.drawRoundedRect(r.adjusted(1, 1, -2, -2), 10, 10)

        inner = r.adjusted(12, 10, -12, -10)
        mid_y = inner.center().y()
        p.setPen(QPen(QColor("#1E2433"), 1, Qt.DashLine))
        p.drawLine(inner.left(), mid_y, inner.right(), mid_y)

        if inner.width() > 20 and inner.height() > 20:
            amp = (inner.height() * 0.42) / 120.0
            dx = inner.width() / 63.0
            for samples, color in ((self._left, "#34D399"), (self._right, "#38BDF8")):
                path = QPainterPath()
                for i, s in enumerate(samples):
                    x = inner.left() + i * dx
                    y = mid_y - s * amp
                    if i == 0:
                        path.moveTo(QPointF(x, y))
                    else:
                        path.lineTo(QPointF(x, y))
                p.setPen(QPen(QColor(color), 1.8))
                p.drawPath(path)


class VgmPlayerWindow(QMainWindow):
    pkt_ready = Signal(bytes)
    meta_ready = Signal(str)

    def __init__(self):
        super().__init__()
        self.setWindowTitle("Mega Drive Silicon Music Player — VGM · VGZ · MIDI (YM2612 + SN76489)")
        self.resize(1040, 680)
        self.setAcceptDrops(True)
        self.setStyleSheet("QMainWindow, QWidget#root { background-color: #0F1117; color: #F1F5F9; font-family: 'DejaVu Sans'; }")

        self._latest_pkt = None
        self._pkt_pending = False
        self._pkt_lock = threading.Lock()
        self._seeking = False
        self._total_samples = 0
        self._last_ym_on = [None] * 6
        self._last_psg_on = [None] * 4
        self._midi_cache: dict[str, Path] = {}
        self._playlist_paths: List[Path] = []

        root = QWidget()
        root.setObjectName("root")
        self.setCentralWidget(root)
        lay = QVBoxLayout(root)
        lay.setContentsMargins(14, 12, 14, 12)
        lay.setSpacing(10)

        # Top macOS-style Toolbar
        bar = QFrame()
        bar.setStyleSheet(
            "QFrame { background: qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 #232734, stop:1 #181B24); "
            "border: 1px solid #303647; border-radius: 10px; }"
        )
        bl = QHBoxLayout(bar)
        bl.setContentsMargins(12, 8, 12, 8)
        bl.setSpacing(8)

        title_lbl = QLabel("YM2612 + SN76489 SILICON PLAYER")
        title_lbl.setStyleSheet("color: #38BDF8; font-weight: 700; font-size: 11px; letter-spacing: 0.7px; border: none;")
        bl.addWidget(title_lbl)
        bl.addStretch()

        btn_css = (
            "QPushButton { background: #2D3343; color: #E2E8F0; border: 1px solid #434B5E; border-radius: 7px; "
            "padding: 6px 12px; font-size: 11px; font-weight: 600; }"
            "QPushButton:hover { background: #3E4659; }"
            "QPushButton:checked { background: #0A84FF; color: #FFFFFF; border-color: #38BDF8; }"
        )
        blue_css = (
            "QPushButton { background: #0A84FF; color: #FFFFFF; border: 1px solid #3B9EFF; border-radius: 7px; "
            "padding: 6px 12px; font-size: 11px; font-weight: 600; }"
            "QPushButton:hover { background: #2393FF; }"
        )

        self.open_btn = QPushButton("Open VGM / VGZ / MIDI…")
        self.open_btn.setStyleSheet(blue_css)
        self.open_btn.clicked.connect(self._on_open_files)
        bl.addWidget(self.open_btn)

        self.play_btn = QPushButton("Play")
        self.play_btn.setStyleSheet(btn_css)
        self.play_btn.clicked.connect(lambda: self.engine.send_cmd("PLAY"))
        bl.addWidget(self.play_btn)

        self.pause_btn = QPushButton("Pause")
        self.pause_btn.setStyleSheet(btn_css)
        self.pause_btn.clicked.connect(lambda: self.engine.send_cmd("PAUSE"))
        bl.addWidget(self.pause_btn)

        self.stop_btn = QPushButton("Stop")
        self.stop_btn.setStyleSheet(btn_css)
        self.stop_btn.clicked.connect(lambda: self.engine.send_cmd("STOP"))
        bl.addWidget(self.stop_btn)

        self.loop_btn = QPushButton("Loop")
        self.loop_btn.setCheckable(True)
        self.loop_btn.setChecked(True)
        self.loop_btn.setStyleSheet(btn_css)
        self.loop_btn.toggled.connect(lambda c: self.engine.send_cmd(f"LOOP {1 if c else 0}"))
        bl.addWidget(self.loop_btn)

        self.mute_btn = QPushButton("Mute")
        self.mute_btn.setCheckable(True)
        self.mute_btn.setStyleSheet(btn_css)
        self.mute_btn.toggled.connect(lambda c: self.engine.send_cmd(f"MUTE {1 if c else 0}"))
        bl.addWidget(self.mute_btn)

        for b in (self.open_btn, self.play_btn, self.pause_btn, self.stop_btn, self.loop_btn, self.mute_btn):
            b.setFocusPolicy(Qt.NoFocus)
            b.setCursor(Qt.PointingHandCursor)

        lay.addWidget(bar)

        # Metadata + Seek Card
        meta_card = QFrame()
        meta_card.setStyleSheet("QFrame { background: #161923; border: 1px solid #2A3042; border-radius: 10px; }")
        ml = QVBoxLayout(meta_card)
        ml.setContentsMargins(14, 10, 14, 10)
        ml.setSpacing(6)

        self.track_lbl = QLabel("Demo: 16-Bit Mega Drive Chiptune")
        self.track_lbl.setStyleSheet("color: #F8FAFC; font-size: 15px; font-weight: 700; border: none;")
        ml.addWidget(self.track_lbl)

        self.sub_lbl = QLabel("Sega Mega Drive / Genesis · YM2612 + SN76489")
        self.sub_lbl.setStyleSheet("color: #94A3B8; font-size: 11px; border: none;")
        ml.addWidget(self.sub_lbl)

        seek_row = QHBoxLayout()
        self.time_lbl = QLabel("00:00 / 00:00")
        self.time_lbl.setStyleSheet("font-family: 'DejaVu Sans Mono'; font-size: 11px; color: #CBD5E1; border: none;")
        self.seek_slider = QSlider(Qt.Horizontal)
        self.seek_slider.setRange(0, 1000)
        self.seek_slider.setStyleSheet(
            "QSlider::groove:horizontal { height: 5px; background: #23293A; border-radius: 2px; }"
            "QSlider::sub-page:horizontal { background: #0A84FF; border-radius: 2px; }"
            "QSlider::handle:horizontal { background: #F8FAFC; border: 1px solid #0A84FF; width: 14px; height: 14px; margin: -5px 0; border-radius: 7px; }"
        )
        self.seek_slider.sliderPressed.connect(lambda: setattr(self, "_seeking", True))
        self.seek_slider.sliderReleased.connect(self._on_seek_released)
        seek_row.addWidget(self.seek_slider, 1)
        seek_row.addWidget(self.time_lbl)
        ml.addLayout(seek_row)
        lay.addWidget(meta_card)

        # Oscilloscope
        self.scope = OscilloscopeWidget()
        lay.addWidget(self.scope)

        # Bottom Split: Left = Playlist, Right = YM2612 + PSG Live Telemetry
        bottom = QHBoxLayout()
        bottom.setSpacing(10)

        pl_card = QFrame()
        pl_card.setStyleSheet("QFrame { background: #161923; border: 1px solid #2A3042; border-radius: 10px; }")
        pl_lay = QVBoxLayout(pl_card)
        pl_lay.setContentsMargins(10, 8, 10, 8)
        pl_hdr = QLabel("PLAYLIST (DROP .VGM / .VGZ / .MID HERE)")
        pl_hdr.setStyleSheet("color: #94A3B8; font-size: 10px; font-weight: 700; letter-spacing: 0.6px; border: none;")
        pl_lay.addWidget(pl_hdr)
        self.playlist = QListWidget()
        self.playlist.setFocusPolicy(Qt.NoFocus)
        self.playlist.setUniformItemSizes(True)
        self.playlist.setFrameShape(QFrame.NoFrame)
        self.playlist.setStyleSheet(
            "QListWidget { background: #0F1219; color: #E2E8F0; border: none; font-size: 12px; outline: none; }"
            "QListWidget::item { padding: 6px 8px; border: none; }"
            "QListWidget::item:selected { background: #0A84FF; color: #FFFFFF; border: none; }"
        )
        self.playlist.itemSelectionChanged.connect(lambda: (self.playlist.update(), self.playlist.viewport().update()))
        self.playlist.itemDoubleClicked.connect(self._on_playlist_activated)
        pl_lay.addWidget(self.playlist)
        bottom.addWidget(pl_card, 1)

        telem_card = QFrame()
        telem_card.setStyleSheet("QFrame { background: #161923; border: 1px solid #2A3042; border-radius: 10px; }")
        tl = QVBoxLayout(telem_card)
        tl.setContentsMargins(12, 8, 12, 8)
        tl.setSpacing(3)
        ym_hdr = QLabel("YAMAHA YM2612 (OPN2) · 6-CH FM + DAC")
        ym_hdr.setStyleSheet("color: #34D399; font-weight: 700; font-size: 10px; border: none;")
        tl.addWidget(ym_hdr)
        self.ym_labels = []
        for ch in range(6):
            lbl = QLabel(f"● CH{ch + 1}  OFF   ALG 0 · BLK 0 · 0x000")
            lbl.setFixedHeight(20)
            lbl.setStyleSheet("font-family: 'DejaVu Sans Mono'; font-size: 11px; color: #64748B; background: #161923; border: none;")
            tl.addWidget(lbl)
            self.ym_labels.append(lbl)

        psg_hdr = QLabel("TI SN76489 PSG · 3 TONES + NOISE")
        psg_hdr.setStyleSheet("color: #FBBF24; font-weight: 700; font-size: 10px; padding-top: 6px; border: none;")
        tl.addWidget(psg_hdr)
        self.psg_labels = []
        for ch in range(4):
            name = f"TONE {ch}" if ch < 3 else "NOISE "
            lbl = QLabel(f"● {name}  ATT 15 (OFF) · REG 0x00")
            lbl.setFixedHeight(20)
            lbl.setStyleSheet("font-family: 'DejaVu Sans Mono'; font-size: 11px; color: #64748B; background: #161923; border: none;")
            tl.addWidget(lbl)
            self.psg_labels.append(lbl)
        tl.addStretch()
        bottom.addWidget(telem_card, 1)

        lay.addLayout(bottom, 1)

        self.pkt_ready.connect(self._on_pkt_ui, Qt.QueuedConnection)
        self.meta_ready.connect(self._on_meta_ui, Qt.QueuedConnection)

        self.engine = VgmEngineClient(self._on_pkt_bg, self.meta_ready.emit)
        self.engine.start()

        # Populate built-in demo chiptune + any tracks in music/
        demo_vgm = Path(tempfile.gettempdir()) / "md_demo_chiptune.vgm"
        build_demo_chiptune_vgm(demo_vgm)
        self._add_track(demo_vgm)
        if SAMPLE_DIR.exists():
            for ext in ("*.vgm", "*.vgz", "*.mid", "*.midi"):
                for p in sorted(SAMPLE_DIR.glob(ext)):
                    self._add_track(p)

        threading.Timer(0.4, lambda: self._load_track(demo_vgm)).start()

    def _add_track(self, path: Path):
        if path in self._playlist_paths:
            return
        self._playlist_paths.append(path)
        self.playlist.addItem(QListWidgetItem(path.name))

    def _load_track(self, path: Path):
        if path.suffix.lower() in (".mid", ".midi"):
            if str(path) not in self._midi_cache:
                out = Path(tempfile.gettempdir()) / f"md_midi_{path.stem}.vgm"
                convert_midi_to_vgm(path, out)
                self._midi_cache[str(path)] = out
            self.engine.send_cmd(f"LOAD {self._midi_cache[str(path)]}")
        else:
            self.engine.send_cmd(f"LOAD {path}")

    def _on_open_files(self):
        paths, _ = QFileDialog.getOpenFileNames(
            self, "Open VGM / VGZ / MIDI", str(SAMPLE_DIR if SAMPLE_DIR.exists() else PLAYER_DIR),
            "Retro Music (*.vgm *.vgz *.mid *.midi);;All Files (*)"
        )
        for p_str in paths:
            p = Path(p_str)
            self._add_track(p)
        if paths:
            self._load_track(Path(paths[0]))

    def _on_playlist_activated(self, item: QListWidgetItem):
        row = self.playlist.row(item)
        if 0 <= row < len(self._playlist_paths):
            self._load_track(self._playlist_paths[row])

    def _on_seek_released(self):
        self._seeking = False
        if self._total_samples > 0:
            target = int((self.seek_slider.value() / 1000.0) * self._total_samples)
            self.engine.send_cmd(f"SEEK {target}")

    def dragEnterEvent(self, event):
        if event.mimeData().hasUrls():
            event.acceptProposedAction()

    def dropEvent(self, event):
        first = None
        for u in event.mimeData().urls():
            p = Path(u.toLocalFile())
            if p.suffix.lower() in (".vgm", ".vgz", ".mid", ".midi"):
                self._add_track(p)
                if first is None:
                    first = p
        if first:
            self._load_track(first)

    def _on_pkt_bg(self, pkt: bytes):
        with self._pkt_lock:
            self._latest_pkt = pkt
            if self._pkt_pending:
                return
            self._pkt_pending = True
        self.pkt_ready.emit(pkt)

    @Slot(str)
    def _on_meta_ui(self, msg: str):
        parts = msg.split("|")
        if len(parts) >= 4:
            self.track_lbl.setText(parts[1])
            self.sub_lbl.setText(f"{parts[2]}  ·  {parts[3]}")

    @Slot(bytes)
    def _on_pkt_ui(self, _pkt: bytes):
        with self._pkt_lock:
            pkt = self._latest_pkt
            self._pkt_pending = False
        if not pkt or len(pkt) < 163:
            return

        cur_s, tot_s = struct.unpack_from("<II", pkt, 4)
        self._total_samples = tot_s
        ym_t = pkt[13:27]
        psg_t = pkt[27:35]
        self.scope.set_scope(pkt[35:99], pkt[99:163])

        cur_sec = cur_s // 44100
        tot_sec = tot_s // 44100
        self.time_lbl.setText(f"{cur_sec // 60:02d}:{cur_sec % 60:02d} / {tot_sec // 60:02d}:{tot_sec % 60:02d}")
        if not self._seeking and tot_s > 0:
            self.seek_slider.setValue(min(1000, int((cur_s / tot_s) * 1000)))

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
                    f"font-family: 'DejaVu Sans Mono'; font-size: 11px; background: #161923; border: none; "
                    f"color: {'#34D399' if on else '#64748B'};"
                )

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
                    f"font-family: 'DejaVu Sans Mono'; font-size: 11px; background: #161923; border: none; "
                    f"color: {'#FBBF24' if active else '#64748B'};"
                )

    def closeEvent(self, event):
        self.engine.stop()
        super().closeEvent(event)


def main():
    app = QApplication(sys.argv)
    pal = app.palette()
    pal.setColor(QPalette.Window, QColor("#0F1117"))
    app.setPalette(pal)
    win = VgmPlayerWindow()
    win.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
