"""Real-Time MOS 6581 SID Internal Register & Voice State Inspector."""

from PySide6.QtCore import Qt, Slot
from PySide6.QtWidgets import (
    QCheckBox,
    QGridLayout,
    QGroupBox,
    QHBoxLayout,
    QLabel,
    QListWidget,
    QProgressBar,
    QPushButton,
    QVBoxLayout,
    QWidget,
)


class C64SidInspectorModule(QWidget):
    """Displays live 60 FPS SID 6581 voices, waveforms, ADSR, frequency bars, and filter state."""

    _LED_OFF = (
        "background: #1F2937; color: #6B7280; border: 1px solid #374151;"
        " border-radius: 3px; font-family: 'DejaVu Sans Mono'; font-weight: bold; font-size: 10px; padding: 1px 4px;"
    )
    _LED_GATE = (
        "background: #065F46; color: #6EE7B7; border: 1px solid #10B981;"
        " border-radius: 3px; font-family: 'DejaVu Sans Mono'; font-weight: bold; font-size: 10px; padding: 1px 4px;"
    )
    _LED_WAVE = (
        "background: #1E3A8A; color: #93C5FD; border: 1px solid #3B82F6;"
        " border-radius: 3px; font-family: 'DejaVu Sans Mono'; font-weight: bold; font-size: 10px; padding: 1px 4px;"
    )
    _LED_NOISE = (
        "background: #831843; color: #F9A8D4; border: 1px solid #EC4899;"
        " border-radius: 3px; font-family: 'DejaVu Sans Mono'; font-weight: bold; font-size: 10px; padding: 1px 4px;"
    )

    def __init__(self, parent=None):
        super().__init__(parent)
        self._last_snapshot = None
        self._prev_regs = None
        self._prev_gate_seq = None
        self._log_seq = 0

        root = QVBoxLayout(self)
        root.setContentsMargins(6, 6, 6, 6)
        root.setSpacing(6)

        self._voice_ui = []
        base_addrs = ("$D400", "$D407", "$D40E")
        for idx in range(3):
            box = QGroupBox(f"VOICE {idx + 1} ({base_addrs[idx]})")
            box.setStyleSheet(
                "QGroupBox { color: #A7F3D0; font-weight: bold; border: 1px solid #30363D;"
                " border-radius: 4px; margin-top: 8px; padding-top: 12px; }"
                " QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 4px; }"
            )
            vlay = QVBoxLayout(box)
            vlay.setContentsMargins(8, 10, 8, 6)
            vlay.setSpacing(4)

            top_row = QHBoxLayout()
            leds = {}
            for name in ("GATE", "TRI", "SAW", "PLS", "NOI", "RING", "SYNC"):
                lbl = QLabel(name)
                lbl.setAlignment(Qt.AlignCenter)
                lbl.setStyleSheet(self._LED_OFF)
                top_row.addWidget(lbl)
                leds[name] = lbl
            top_row.addStretch()
            vlay.addLayout(top_row)

            freq_row = QHBoxLayout()
            freq_lbl = QLabel("FREQ: 0x0000 (   0.0 Hz)")
            freq_lbl.setStyleSheet("color: #E5E7EB; font-family: 'DejaVu Sans Mono'; font-size: 11px;")
            freq_row.addWidget(freq_lbl)

            bar = QProgressBar()
            bar.setRange(0, 1500)
            bar.setValue(0)
            bar.setTextVisible(False)
            bar.setFixedHeight(10)
            bar.setStyleSheet(
                "QProgressBar { background: #111827; border: 1px solid #374151; border-radius: 3px; }"
                "QProgressBar::chunk { background: #10B981; border-radius: 2px; }"
            )
            freq_row.addWidget(bar, stretch=1)
            vlay.addLayout(freq_row)

            meta_lbl = QLabel("PW: 0x000 ( 0%) | ADSR: A:0 D:0 S:0 R:0 | CTRL: 0x00")
            meta_lbl.setStyleSheet("color: #9CA3AF; font-family: 'DejaVu Sans Mono'; font-size: 10px;")
            vlay.addWidget(meta_lbl)

            root.addWidget(box)
            self._voice_ui.append({
                "leds": leds,
                "freq_lbl": freq_lbl,
                "bar": bar,
                "meta_lbl": meta_lbl,
            })

        # Global Filter & Volume Box ($D415-$D418)
        fbox = QGroupBox("FILTER && MASTER OUTPUT ($D415–$D418)")
        fbox.setStyleSheet(
            "QGroupBox { color: #FCD34D; font-weight: bold; border: 1px solid #30363D;"
            " border-radius: 4px; margin-top: 8px; padding-top: 12px; }"
            " QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 4px; }"
        )
        flay = QVBoxLayout(fbox)
        flay.setContentsMargins(8, 10, 8, 6)
        flay.setSpacing(5)

        vol_row = QHBoxLayout()
        self._vol_lbl = QLabel("VOL:  0/15")
        self._vol_lbl.setStyleSheet("color: #E5E7EB; font-family: 'DejaVu Sans Mono'; font-size: 11px;")
        vol_row.addWidget(self._vol_lbl)
        self._vol_bar = QProgressBar()
        self._vol_bar.setRange(0, 15)
        self._vol_bar.setValue(0)
        self._vol_bar.setTextVisible(False)
        self._vol_bar.setFixedHeight(10)
        self._vol_bar.setStyleSheet(
            "QProgressBar { background: #111827; border: 1px solid #374151; border-radius: 3px; }"
            "QProgressBar::chunk { background: #F59E0B; border-radius: 2px; }"
        )
        vol_row.addWidget(self._vol_bar, stretch=1)
        self._gate_cnt_lbl = QLabel("Gates: 000")
        self._gate_cnt_lbl.setStyleSheet("color: #93C5FD; font-family: 'DejaVu Sans Mono'; font-size: 11px;")
        vol_row.addWidget(self._gate_cnt_lbl)
        flay.addLayout(vol_row)

        self._filter_info = QLabel("CUTOFF: 0x000 | RES: 0 | ROUTING: -")
        self._filter_info.setStyleSheet("color: #D1D5DB; font-family: 'DejaVu Sans Mono'; font-size: 10px;")
        flay.addWidget(self._filter_info)

        f_leds_row = QHBoxLayout()
        self._filter_leds = {}
        for name in ("LP", "BP", "HP", "3OFF", "F1", "F2", "F3", "EXT"):
            lbl = QLabel(name)
            lbl.setAlignment(Qt.AlignCenter)
            lbl.setStyleSheet(self._LED_OFF)
            f_leds_row.addWidget(lbl)
            self._filter_leds[name] = lbl
        f_leds_row.addStretch()
        flay.addLayout(f_leds_row)

        root.addWidget(fbox)

        # Live SID Command Sequence Log
        lbox = QGroupBox("SID COMMAND SEQUENCE LOG")
        lbox.setStyleSheet(
            "QGroupBox { color: #93C5FD; font-weight: bold; border: 1px solid #30363D;"
            " border-radius: 4px; margin-top: 8px; padding-top: 12px; }"
            " QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 4px; }"
        )
        llay = QVBoxLayout(lbox)
        llay.setContentsMargins(8, 10, 8, 6)
        llay.setSpacing(4)

        ctrl_row = QHBoxLayout()
        self._autoscroll_chk = QCheckBox("Auto-scroll (select latest)")
        self._autoscroll_chk.setChecked(True)
        self._autoscroll_chk.setFocusPolicy(Qt.NoFocus)
        self._autoscroll_chk.setStyleSheet("color: #D1D5DB; font-size: 10px;")
        ctrl_row.addWidget(self._autoscroll_chk)
        ctrl_row.addStretch()

        clear_btn = QPushButton("Clear")
        clear_btn.setFocusPolicy(Qt.NoFocus)
        clear_btn.setStyleSheet(
            "QPushButton { background: #1F2937; color: #D1D5DB; border: 1px solid #374151;"
            " border-radius: 3px; font-size: 10px; padding: 2px 8px; }"
        )
        clear_btn.clicked.connect(self._clear_log)
        ctrl_row.addWidget(clear_btn)
        llay.addLayout(ctrl_row)

        self._log_list = QListWidget()
        self._log_list.setMinimumHeight(110)
        self._log_list.setStyleSheet(
            "QListWidget { background: #0D1117; color: #D1D5DB; border: 1px solid #30363D;"
            " font-family: 'DejaVu Sans Mono'; font-size: 10px; }"
            " QListWidget::item:selected { background: #1E3A8A; color: #FFFFFF; }"
        )
        llay.addWidget(self._log_list, stretch=1)
        root.addWidget(lbox, stretch=1)

    def _clear_log(self):
        self._log_list.clear()
        self._log_seq = 0

    def _append_log(self, line: str):
        self._log_seq += 1
        self._log_list.addItem(f"[{self._log_seq:04d}] {line}")
        while self._log_list.count() > 300:
            self._log_list.takeItem(0)
        if self._autoscroll_chk.isChecked() and self._log_list.count() > 0:
            self._log_list.setCurrentRow(self._log_list.count() - 1)
            self._log_list.scrollToBottom()

    @staticmethod
    def _wave_tag(ctrl: int) -> str:
        tags = []
        if ctrl & 0x10:
            tags.append("TRI")
        if ctrl & 0x20:
            tags.append("SAW")
        if ctrl & 0x40:
            tags.append("PLS")
        if ctrl & 0x80:
            tags.append("NOI")
        return "+".join(tags) if tags else "---"

    @Slot(bytes, int)
    def update_registers(self, regs: bytes, gate_seq: int):
        if len(regs) < 25:
            return
        snap = (regs[:25], gate_seq)
        if snap == self._last_snapshot:
            return
        self._last_snapshot = snap

        for idx in range(3):
            base = idx * 7
            freq = regs[base] | (regs[base + 1] << 8)
            pw = regs[base + 2] | ((regs[base + 3] & 0x0F) << 8)
            ctrl = regs[base + 4]
            ad = regs[base + 5]
            sr = regs[base + 6]
            hz = freq * 0.059604645 if freq > 0 else 0.0

            ui = self._voice_ui[idx]
            leds = ui["leds"]
            gate_on = (ctrl & 0x01) != 0
            leds["GATE"].setStyleSheet(self._LED_GATE if gate_on else self._LED_OFF)
            leds["SYNC"].setStyleSheet(self._LED_WAVE if (ctrl & 0x02) else self._LED_OFF)
            leds["RING"].setStyleSheet(self._LED_WAVE if (ctrl & 0x04) else self._LED_OFF)
            leds["TRI"].setStyleSheet(self._LED_WAVE if (ctrl & 0x10) else self._LED_OFF)
            leds["SAW"].setStyleSheet(self._LED_WAVE if (ctrl & 0x20) else self._LED_OFF)
            leds["PLS"].setStyleSheet(self._LED_WAVE if (ctrl & 0x40) else self._LED_OFF)
            leds["NOI"].setStyleSheet(self._LED_NOISE if (ctrl & 0x80) else self._LED_OFF)

            ui["freq_lbl"].setText(f"FREQ: 0x{freq:04X} ({hz:6.1f} Hz)")
            ui["bar"].setValue(int(min(1500, hz)) if gate_on else 0)
            pw_pct = int(round((pw / 4095.0) * 100))
            ui["meta_lbl"].setText(
                f"PW: 0x{pw:03X} ({pw_pct:2d}%) | ADSR: A:{ad >> 4:X} D:{ad & 0xF:X} S:{sr >> 4:X} R:{sr & 0xF:X} | CTRL: 0x{ctrl:02X}"
            )

        cutoff = (regs[0x15] & 0x07) | (regs[0x16] << 3)
        res_filt = regs[0x17]
        mode_vol = regs[0x18]
        vol = mode_vol & 0x0F

        self._vol_lbl.setText(f"VOL: {vol:2d}/15")
        self._vol_bar.setValue(vol)
        self._gate_cnt_lbl.setText(f"Gates: {gate_seq:03d}")
        self._filter_info.setText(f"CUTOFF: 0x{cutoff:03X} | RES: {res_filt >> 4:X} | MODE/VOL: 0x{mode_vol:02X}")

        self._filter_leds["F1"].setStyleSheet(self._LED_GATE if (res_filt & 0x01) else self._LED_OFF)

        prev = self._prev_regs
        gate_changed = self._prev_gate_seq is not None and gate_seq != self._prev_gate_seq
        for idx in range(3):
            base = idx * 7
            cur_slice = regs[base:base + 7]
            prev_slice = prev[base:base + 7] if prev is not None else None
            ctrl = cur_slice[4]
            if prev_slice is None or cur_slice != prev_slice or (gate_changed and (ctrl & 0x01)):
                if any(cur_slice):
                    freq = cur_slice[0] | (cur_slice[1] << 8)
                    pw = cur_slice[2] | ((cur_slice[3] & 0x0F) << 8)
                    hz = freq * 0.059604645 if freq > 0 else 0.0
                    ad, sr = cur_slice[5], cur_slice[6]
                    wtag = self._wave_tag(ctrl)
                    self._append_log(
                        f"V{idx + 1} [{wtag}] GATE={ctrl & 1} FREQ=0x{freq:04X} ({hz:6.1f}Hz) PW=0x{pw:03X} ADSR={ad:02X}{sr:02X} CTRL=0x{ctrl:02X}"
                    )
        if prev is None or regs[0x15:0x19] != prev[0x15:0x19]:
            if any(regs[0x15:0x19]):
                self._append_log(
                    f"FLT VOL={vol:2d} CUT=0x{cutoff:03X} RES={res_filt >> 4:X} ROUT=0x{res_filt & 0xF:X} MODE=0x{mode_vol:02X}"
                )
        self._prev_regs = bytes(regs[:25])
        self._prev_gate_seq = gate_seq
        self._filter_leds["F2"].setStyleSheet(self._LED_GATE if (res_filt & 0x02) else self._LED_OFF)
        self._filter_leds["F3"].setStyleSheet(self._LED_GATE if (res_filt & 0x04) else self._LED_OFF)
        self._filter_leds["EXT"].setStyleSheet(self._LED_GATE if (res_filt & 0x08) else self._LED_OFF)
        self._filter_leds["LP"].setStyleSheet(self._LED_WAVE if (mode_vol & 0x10) else self._LED_OFF)
        self._filter_leds["BP"].setStyleSheet(self._LED_WAVE if (mode_vol & 0x20) else self._LED_OFF)
        self._filter_leds["HP"].setStyleSheet(self._LED_WAVE if (mode_vol & 0x40) else self._LED_OFF)
        self._filter_leds["3OFF"].setStyleSheet(self._LED_NOISE if (mode_vol & 0x80) else self._LED_OFF)
