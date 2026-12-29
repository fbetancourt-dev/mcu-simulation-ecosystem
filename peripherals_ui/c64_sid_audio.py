"""Standalone MOS 6581 SID 3-Voice Synthesizer UI with ADSR, Variable PW, and SVF Filter."""

import fcntl
import math
import shutil
import struct
import subprocess
import threading
import time
from pathlib import Path

from PySide6.QtCore import Qt, Slot
from PySide6.QtWidgets import QCheckBox, QHBoxLayout, QLabel, QPushButton, QWidget

# Authentic MOS 6581 Attack & Decay/Release timing tables (seconds)
_ATTACK_S = (
    0.002, 0.008, 0.016, 0.024, 0.038, 0.056, 0.068, 0.080,
    0.100, 0.250, 0.500, 0.800, 1.000, 3.000, 5.000, 8.000,
)
_DECAY_REL_S = (
    0.006, 0.024, 0.048, 0.072, 0.114, 0.168, 0.204, 0.240,
    0.300, 0.750, 1.500, 2.400, 3.000, 9.000, 15.000, 24.000,
)


class SidAudioModule(QWidget):
    """Real-time 3-voice SID 6581 PCM synthesizer streamed to PipeWire (pw-cat)."""

    SAMPLE_RATE = 22050
    CHUNK_FRAMES = 256  # ~11.6 ms per audio buffer for tight A/V sync

    def __init__(self, parent=None):
        super().__init__(parent)
        self._pw_cat = shutil.which("pw-cat")
        self._muted = False
        self._stop = threading.Event()
        self._lock = threading.Lock()
        self._voices = [(0, 0x800, 0, 0, 0), (0, 0x800, 0, 0, 0), (0, 0x800, 0, 0, 0)]
        self._volume = 0
        self._cutoff_11 = 0x7FF
        self._res_filt = 0
        self._mode_vol = 0
        self._last_gate_seq = None
        self._last_led_snap = None
        self._phases = [0.0, 0.0, 0.0]
        self._envs = [0.0, 0.0, 0.0]
        self._env_states = [2, 2, 2]  # 0=Attack, 1=Decay/Sustain, 2=Release
        self._lfsr = 0x7FFFF8
        self._svf_lp = 0.0
        self._svf_bp = 0.0
        self._cur_gain = 0.0
        self._proc = None

        lay = QHBoxLayout(self)
        lay.setContentsMargins(6, 4, 6, 4)

        self.voice_leds = []
        for v in (1, 2, 3):
            led = QLabel(f"V{v}")
            led.setAlignment(Qt.AlignCenter)
            led.setFixedSize(26, 20)
            led.setStyleSheet("background: #1F2937; color: #6B7280; border-radius: 3px; font-weight: bold;")
            lay.addWidget(led)
            self.voice_leds.append(led)

        backend = Path(self._pw_cat).name if self._pw_cat else "none"
        self.info_lbl = QLabel(f"SID 6581 ({backend}) | Vol: 0")
        self.info_lbl.setStyleSheet("color: #A7F3D0; font-family: 'DejaVu Sans Mono'; font-size: 11px;")
        lay.addWidget(self.info_lbl, stretch=1)

        self.mute_chk = QCheckBox("Mute")
        self.mute_chk.setFocusPolicy(Qt.NoFocus)
        self.mute_chk.toggled.connect(lambda c: setattr(self, "_muted", c))
        lay.addWidget(self.mute_chk)

        test_btn = QPushButton("Test SID Chord")
        test_btn.setFocusPolicy(Qt.NoFocus)
        test_btn.clicked.connect(self.play_test_chord)
        lay.addWidget(test_btn)

        if self._pw_cat:
            self._audio_thread = threading.Thread(target=self._audio_loop, daemon=True)
            self._audio_thread.start()

    @Slot()
    def play_test_chord(self):
        with self._lock:
            self._voices = [
                (4435, 0x800, 0x21, 0x15, 0xA4),
                (5588, 0x800, 0x41, 0x15, 0xA4),
                (6645, 0x800, 0x11, 0x15, 0xA4),
            ]
            self._volume = 12
            self._mode_vol = 12
            self._res_filt = 0
            self._env_states = [0, 0, 0]

        def _release():
            with self._lock:
                self._voices = [
                    (4435, 0x800, 0x20, 0x15, 0xA4),
                    (5588, 0x800, 0x40, 0x15, 0xA4),
                    (6645, 0x800, 0x10, 0x15, 0xA4),
                ]
                self._env_states = [2, 2, 2]

        threading.Timer(0.32, _release).start()

    @Slot(bytes, int)
    def update_full_regs(self, regs: bytes, gate_seq: int = 0):
        if len(regs) < 25:
            return
        active_count = 0
        parsed = []
        for idx in range(3):
            b = idx * 7
            freq = regs[b] | (regs[b + 1] << 8)
            pw = regs[b + 2] | ((regs[b + 3] & 0x0F) << 8)
            ctrl = regs[b + 4]
            ad = regs[b + 5]
            sr = regs[b + 6]
            parsed.append((freq, pw, ctrl, ad, sr))
            gate = (ctrl & 0x01) != 0 and freq > 0
            if gate:
                active_count += 1

        vol = regs[0x18] & 0x0F
        gates = tuple((p[2] & 0x01) != 0 and p[0] > 0 for p in parsed)
        led_snap = (gates, vol)
        if led_snap != self._last_led_snap:
            self._last_led_snap = led_snap
            for idx, gate in enumerate(gates):
                self.voice_leds[idx].setStyleSheet(
                    "background: #065F46; color: #6EE7B7; border: 1px solid #10B981; border-radius: 3px; font-weight: bold;"
                    if gate else
                    "background: #1F2937; color: #6B7280; border-radius: 3px; font-weight: bold;"
                )
            self.info_lbl.setText(f"SID 6581 | Vol: {vol} | Active Voices: {active_count}")

        with self._lock:
            retrigger = gate_seq != self._last_gate_seq
            self._last_gate_seq = gate_seq
            for idx in range(3):
                prev_ctrl = self._voices[idx][2]
                freq, pw, ctrl, ad, sr = parsed[idx]
                gate_on = (ctrl & 0x01) != 0 and freq > 0
                prev_on = (prev_ctrl & 0x01) != 0
                if gate_on and (not prev_on or retrigger):
                    self._env_states[idx] = 0  # Attack
                elif not gate_on:
                    self._env_states[idx] = 2  # Release
                self._voices[idx] = (freq, pw, ctrl, ad, sr)
            self._volume = vol
            self._cutoff_11 = (regs[0x15] & 0x07) | (regs[0x16] << 3)
            self._res_filt = regs[0x17]
            self._mode_vol = regs[0x18]

    def _open_pipe(self):
        proc = subprocess.Popen(
            [
                self._pw_cat, "-p",
                "--rate", str(self.SAMPLE_RATE),
                "--channels", "1",
                "--format", "s16",
                "--latency", "20ms",
                "-",
            ],
            stdin=subprocess.PIPE,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            bufsize=0,
        )
        try:
            # 8 KiB pipe (~185 ms at 22050 Hz mono s16): immune to GIL jitter yet low-latency
            fcntl.fcntl(proc.stdin.fileno(), getattr(fcntl, "F_SETPIPE_SZ", 1031), 8192)
        except OSError:
            pass
        return proc

    def _audio_loop(self):
        silence = b"\x00" * (self.CHUNK_FRAMES * 2)
        sr = self.SAMPLE_RATE
        chunk_s = self.CHUNK_FRAMES / sr
        pack_into = struct.pack_into
        buf = bytearray(self.CHUNK_FRAMES * 2)
        next_tick = time.perf_counter()

        while not self._stop.is_set():
            try:
                if self._proc is None or self._proc.poll() is not None:
                    self._proc = self._open_pipe()
                    next_tick = time.perf_counter()

                with self._lock:
                    voices = list(self._voices)
                    vol = self._volume
                    envs = list(self._envs)
                    estates = list(self._env_states)
                    cutoff_11 = self._cutoff_11
                    res_filt = self._res_filt
                    mode_vol = self._mode_vol

                any_audible = (not self._muted) and vol > 0 and any(
                    ((ctrl & 0x01) != 0 or envs[i] > 0.005) and freq > 0
                    for i, (freq, _pw, ctrl, _ad, _sr) in enumerate(voices)
                )

                if not any_audible:
                    self._cur_gain = 0.0
                    self._proc.stdin.write(silence)
                else:
                    target_gain = (vol / 15.0) * 9000.0
                    cur_gain = self._cur_gain
                    phases = self._phases
                    lfsr = self._lfsr
                    dt_list = [max(40.0, min(6500.0, f * 0.059604645)) / sr if f > 0 else 0.0 for f, *_ in voices]
                    duties = [max(0.05, min(0.95, pw / 4095.0)) for _, pw, *_ in voices]
                    atk_step = [1.0 / (_ATTACK_S[ad >> 4] * sr) for _, _, _, ad, _ in voices]
                    dec_step = [1.0 / (_DECAY_REL_S[ad & 0xF] * sr) for _, _, _, ad, _ in voices]
                    sus_lvl = [(sreg >> 4) / 15.0 for _, _, _, _, sreg in voices]
                    rel_step = [1.0 / (_DECAY_REL_S[sreg & 0xF] * sr) for _, _, _, _, sreg in voices]

                    # 2x oversampled SVF filter for zero self-oscillation spikes or aliasing
                    fc_hz = 30.0 + (cutoff_11 / 2047.0) * 10000.0
                    f_coef = min(0.65, 2.0 * math.sin(math.pi * min(fc_hz, sr * 0.45) / (sr * 2.0)))
                    q_damp = max(0.35, 1.0 - (res_filt >> 4) * 0.04)
                    filt_active = (mode_vol & 0x70) != 0 and (res_filt & 0x07) != 0
                    lp, bp = self._svf_lp, self._svf_bp

                    for s in range(self.CHUNK_FRAMES):
                        cur_gain += (target_gain - cur_gain) * 0.02
                        dry = 0.0
                        to_filt = 0.0
                        for idx in range(3):
                            freq, _pw, ctrl, _ad, _sreg = voices[idx]
                            if freq <= 0:
                                continue

                            st = estates[idx]
                            if st == 0:  # Attack
                                envs[idx] += atk_step[idx]
                                if envs[idx] >= 1.0:
                                    envs[idx] = 1.0
                                    estates[idx] = 1
                            elif st == 1:  # Decay -> Sustain
                                if envs[idx] > sus_lvl[idx]:
                                    envs[idx] = max(sus_lvl[idx], envs[idx] - dec_step[idx])
                            else:  # Release
                                envs[idx] = max(0.0, envs[idx] - rel_step[idx])

                            if envs[idx] < 0.002:
                                continue

                            phase = (phases[idx] + dt_list[idx]) % 1.0
                            phases[idx] = phase

                            if ctrl & 0x80:  # Noise LFSR
                                if s & 3 == 0:
                                    bit = ((lfsr >> 22) ^ (lfsr >> 17)) & 1
                                    lfsr = ((lfsr << 1) | bit) & 0x7FFFFF
                                wave_val = 1.0 if (lfsr & 1) else -1.0
                            elif ctrl & 0x20:  # Sawtooth
                                wave_val = 2.0 * phase - 1.0
                            elif ctrl & 0x40:  # Variable Pulse Width
                                wave_val = 1.0 if phase < duties[idx] else -1.0
                            else:  # Triangle
                                wave_val = 1.0 - 4.0 * abs(phase - 0.5)

                            out_v = wave_val * envs[idx]
                            if filt_active and (res_filt & (1 << idx)):
                                to_filt += out_v
                            else:
                                if not (idx == 2 and (mode_vol & 0x80)):  # 3OFF mute
                                    dry += out_v

                        if filt_active:
                            for _ in range(2):
                                hp = to_filt - lp - q_damp * bp
                                bp += f_coef * hp
                                lp += f_coef * bp
                            flt_out = 0.0
                            if mode_vol & 0x10:
                                flt_out += lp
                            if mode_vol & 0x20:
                                flt_out += bp
                            if mode_vol & 0x40:
                                flt_out += hp
                            acc = dry + flt_out
                        else:
                            acc = dry

                        # Smooth tanh soft-limiter prevents digital clipping spikes
                        sample = int(math.tanh(acc * 0.45) * cur_gain)
                        pack_into("<h", buf, s * 2, sample)

                    self._cur_gain = cur_gain
                    self._svf_lp, self._svf_bp = lp, bp
                    with self._lock:
                        self._envs = envs
                        self._env_states = estates
                    self._lfsr = lfsr
                    self._proc.stdin.write(buf)

                next_tick += chunk_s
                now = time.perf_counter()
                if next_tick > now:
                    time.sleep(next_tick - now)
                elif now - next_tick > 0.05:
                    next_tick = now
            except Exception:
                self.close_pipe()
                self._stop.wait(0.1)
                next_tick = time.perf_counter()

    def close_pipe(self):
        if self._proc:
            try:
                if self._proc.stdin:
                    self._proc.stdin.close()
                self._proc.terminate()
                self._proc.wait(timeout=1)
            except Exception:
                pass
            self._proc = None

    def close(self):
        self._stop.set()
        self.close_pipe()
