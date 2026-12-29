"""Standalone System Audio / Speaker module routed to host sound card."""

import math
import shutil
import struct
import subprocess
import tempfile
import threading
import wave
from pathlib import Path

from PySide6.QtCore import Qt, QTimer, Slot
from PySide6.QtWidgets import QCheckBox, QHBoxLayout, QLabel, QPushButton, QWidget


class AudioSpeakerModule(QWidget):
    """Synthesizes terminal/speaker tones and plays them via PipeWire/PulseAudio/ALSA."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self._player = self._detect_player()
        self._wav_path = self._generate_bell_wav(freq_hz=980.0, duration_s=0.14)
        self._muted = False

        layout = QHBoxLayout(self)
        layout.setContentsMargins(6, 4, 6, 4)

        self.led = QLabel("●")
        self.led.setStyleSheet("color: #3A3F45; font-size: 14px;")
        layout.addWidget(self.led)

        backend = Path(self._player).name if self._player else "none"
        self.label = QLabel(f"AUDIO / SPEAKER ({backend})")
        self.label.setStyleSheet("color: #A0AAB8; font-weight: bold; font-size: 11px;")
        layout.addWidget(self.label)

        self.mute_chk = QCheckBox("Mute")
        self.mute_chk.setFocusPolicy(Qt.NoFocus)
        self.mute_chk.setStyleSheet("color: #D0D6E0; font-size: 11px;")
        self.mute_chk.toggled.connect(self._on_mute)
        layout.addWidget(self.mute_chk)

        test_btn = QPushButton("Test Bell")
        test_btn.setFocusPolicy(Qt.NoFocus)
        test_btn.setStyleSheet(
            "QPushButton { background: #2B2D30; color: #E5E7EB; border: 1px solid #4A4D52;"
            " border-radius: 4px; padding: 3px 8px; font-size: 11px; }"
        )
        test_btn.clicked.connect(self.play_bell)
        layout.addWidget(test_btn)

    @staticmethod
    def _detect_player():
        for cmd in ("pw-play", "paplay", "aplay"):
            found = shutil.which(cmd)
            if found:
                return found
        return None

    @staticmethod
    def _generate_bell_wav(freq_hz: float, duration_s: float) -> str:
        sample_rate = 22050
        n_samples = int(sample_rate * duration_s)
        tmp = tempfile.NamedTemporaryFile(suffix=".wav", delete=False)
        tmp.close()
        with wave.open(tmp.name, "wb") as wf:
            wf.setnchannels(1)
            wf.setsampwidth(2)
            wf.setframerate(sample_rate)
            frames = bytearray()
            for i in range(n_samples):
                env = math.exp(-5.0 * (i / n_samples))
                sample = int(16000 * env * math.sin(2.0 * math.pi * freq_hz * (i / sample_rate)))
                frames.extend(struct.pack("<h", sample))
            wf.writeframes(bytes(frames))
        return tmp.name

    def _on_mute(self, checked: bool):
        self._muted = checked

    @Slot()
    def play_bell(self):
        self.led.setStyleSheet("color: #FBBF24; font-size: 14px;")
        QTimer.singleShot(180, lambda: self.led.setStyleSheet("color: #3A3F45; font-size: 14px;"))
        if self._muted or not self._player:
            return

        def _worker():
            try:
                subprocess.run([self._player, self._wav_path], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            except Exception:
                pass

        threading.Thread(target=_worker, daemon=True).start()

    def cleanup(self):
        try:
            Path(self._wav_path).unlink(missing_ok=True)
        except Exception:
            pass
