"""Standalone Commodore 64 GPIO & Port Pin Tabulator (CIA1 Joysticks, CIA2 User Port/IEC, 6510 Port)."""

from PySide6.QtCore import Qt, Signal, Slot
from PySide6.QtWidgets import (
    QGridLayout,
    QGroupBox,
    QHBoxLayout,
    QLabel,
    QPushButton,
    QTabWidget,
    QVBoxLayout,
    QWidget,
)


class C64GpioPanelModule(QWidget):
    """Visual GPIO pin inspector & bit-toggler for C64 CIA1, CIA2, and 6510 I/O ports."""

    joystick_changed = Signal(int, int)   # (port_num 1|2, active_low_mask)
    user_port_bit_toggled = Signal(int, bool)  # (bit 0..7, new_level)

    BTN_IDLE = (
        "QPushButton { background: #1F2937; color: #9CA3AF; border: 1px solid #374151;"
        " border-radius: 3px; font-family: 'DejaVu Sans Mono'; font-weight: bold; font-size: 11px; padding: 4px; }"
    )
    BTN_ACTIVE = (
        "QPushButton { background: #92400E; color: #FDE68A; border: 1px solid #F59E0B;"
        " border-radius: 3px; font-family: 'DejaVu Sans Mono'; font-weight: bold; font-size: 11px; padding: 4px; }"
    )
    LED_HIGH = (
        "background: #065F46; color: #6EE7B7; border: 1px solid #10B981;"
        " border-radius: 3px; font-family: 'DejaVu Sans Mono'; font-weight: bold; font-size: 11px;"
    )
    LED_LOW = (
        "background: #1F2937; color: #6B7280; border: 1px solid #374151;"
        " border-radius: 3px; font-family: 'DejaVu Sans Mono'; font-weight: bold; font-size: 11px;"
    )

    def __init__(self, parent=None):
        super().__init__(parent)
        root = QVBoxLayout(self)
        root.setContentsMargins(4, 4, 4, 4)

        self._last_ports_snap = None
        self._last_reu_snap = None

        self.tabs = QTabWidget()
        tabs = self.tabs
        self.tabs.setStyleSheet("QTabWidget::pane { border: 1px solid #30363D; }")
        root.addWidget(self.tabs)
        tabs = self.tabs

        # --- Tab 1: Joystick Ports 1 & 2 (CIA1 DE-9) ---
        joy_tab = QWidget()
        jlay = QVBoxLayout(joy_tab)
        self._joy_masks = {1: 0xFF, 2: 0xFF}
        self._joy_btns = {1: {}, 2: {}}
        self._joy_hex = {}

        for port in (1, 2):
            box = QGroupBox(f"JOYSTICK PORT {port} (CIA1 {'$DC01 PB' if port == 1 else '$DC00 PA'}, Active-Low)")
            box.setStyleSheet("QGroupBox { color: #FCD34D; font-weight: bold; border: 1px solid #30363D; padding-top: 12px; }")
            blay = QVBoxLayout(box)
            grid = QGridLayout()
            for idx, (bit, name) in enumerate(((0, "UP"), (1, "DOWN"), (2, "LEFT"), (3, "RIGHT"), (4, "FIRE"))):
                btn = QPushButton(f"{name}\n(1)")
                btn.setCheckable(True)
                btn.setFocusPolicy(Qt.NoFocus)
                btn.setStyleSheet(self.BTN_IDLE)
                btn.toggled.connect(lambda chk, p=port, b=bit, n=name: self._on_joy_toggle(p, b, n, chk))
                grid.addWidget(btn, 0, idx)
                self._joy_btns[port][bit] = btn
            blay.addLayout(grid)
            hlbl = QLabel(f"Pin Register: 0xFF (11111111)")
            hlbl.setStyleSheet("color: #D1D5DB; font-family: 'DejaVu Sans Mono'; font-size: 11px;")
            blay.addWidget(hlbl)
            self._joy_hex[port] = hlbl
            jlay.addWidget(box)
        jlay.addStretch()
        tabs.addTab(joy_tab, "Joysticks (CIA1)")

        # --- Tab 2: User Port (PB0-PB7) + IEC Serial + VIC Bank (CIA2) ---
        cia2_tab = QWidget()
        c2lay = QVBoxLayout(cia2_tab)

        up_box = QGroupBox("USER PORT GPIO PB0–PB7 (CIA2 $DD01 / DDRB $DD03)")
        up_box.setStyleSheet("QGroupBox { color: #93C5FD; font-weight: bold; border: 1px solid #30363D; padding-top: 12px; }")
        ugrid = QGridLayout(up_box)
        self._up_leds = {}
        self._up_dir = {}
        self._up_in_state = 0xFF
        for col, bit in enumerate(range(7, -1, -1)):
            lbl = QLabel(f"PB{bit}")
            lbl.setAlignment(Qt.AlignCenter)
            lbl.setStyleSheet("color: #9CA3AF; font-family: 'DejaVu Sans Mono'; font-size: 10px;")
            dlbl = QLabel("IN")
            dlbl.setAlignment(Qt.AlignCenter)
            dlbl.setStyleSheet("color: #60A5FA; font-family: 'DejaVu Sans Mono'; font-size: 9px;")
            btn = QPushButton("1")
            btn.setCheckable(True)
            btn.setChecked(True)
            btn.setFocusPolicy(Qt.NoFocus)
            btn.setFixedSize(32, 24)
            btn.setStyleSheet(self.BTN_IDLE)
            btn.toggled.connect(lambda chk, b=bit: self._on_user_bit(b, chk))
            ugrid.addWidget(lbl, 0, col)
            ugrid.addWidget(dlbl, 1, col)
            ugrid.addWidget(btn, 2, col)
            self._up_dir[bit] = dlbl
            self._up_leds[bit] = btn
        c2lay.addWidget(up_box)

        iec_box = QGroupBox("IEC SERIAL BUS & VIC-II BANK (CIA2 $DD00)")
        iec_box.setStyleSheet("QGroupBox { color: #A7F3D0; font-weight: bold; border: 1px solid #30363D; padding-top: 12px; }")
        igrid = QGridLayout(iec_box)
        self._iec_leds = {}
        iec_names = [(7, "DATA IN"), (6, "CLK IN"), (5, "DATA OUT"), (4, "CLK OUT"), (3, "ATN OUT"), (1, "VA15"), (0, "VA14")]
        for col, (bit, name) in enumerate(iec_names):
            lbl = QLabel(name)
            lbl.setAlignment(Qt.AlignCenter)
            lbl.setStyleSheet("color: #9CA3AF; font-family: 'DejaVu Sans Mono'; font-size: 9px;")
            led = QLabel("0")
            led.setAlignment(Qt.AlignCenter)
            led.setFixedHeight(22)
            led.setStyleSheet(self.LED_LOW)
            igrid.addWidget(lbl, 0, col)
            igrid.addWidget(led, 1, col)
            self._iec_leds[bit] = led
        self._vic_bank_lbl = QLabel("VIC-II 16KB Bank: 0 ($0000–$3FFF)")
        self._vic_bank_lbl.setStyleSheet("color: #E5E7EB; font-family: 'DejaVu Sans Mono'; font-size: 11px;")
        igrid.addWidget(self._vic_bank_lbl, 2, 0, 1, len(iec_names))
        c2lay.addWidget(iec_box)

        # --- 6510 On-Chip Port ($0000/$0001) ---
        p6510_box = QGroupBox("MOS 6510 ON-CHIP I/O PORT ($0000 DDR / $0001 DATA)")
        p6510_box.setStyleSheet("QGroupBox { color: #F9A8D4; font-weight: bold; border: 1px solid #30363D; padding-top: 12px; }")
        pgrid = QGridLayout(p6510_box)
        self._p6510_leds = {}
        for col, (bit, name) in enumerate(((5, "CAS MTR"), (4, "CAS SNS"), (3, "CAS WRT"), (2, "CHAREN"), (1, "HIRAM"), (0, "LORAM"))):
            lbl = QLabel(name)
            lbl.setAlignment(Qt.AlignCenter)
            lbl.setStyleSheet("color: #9CA3AF; font-family: 'DejaVu Sans Mono'; font-size: 9px;")
            led = QLabel("1")
            led.setAlignment(Qt.AlignCenter)
            led.setFixedHeight(22)
            led.setStyleSheet(self.LED_HIGH)
            pgrid.addWidget(lbl, 0, col)
            pgrid.addWidget(led, 1, col)
            self._p6510_leds[bit] = led
        c2lay.addWidget(p6510_box)
        c2lay.addStretch()

        tabs.addTab(cia2_tab, "User Port / IEC / 6510")

        # --- Tab 3: PLA Memory Map + 512KB REU (1750) ---
        mem_tab = QWidget()
        mlay = QVBoxLayout(mem_tab)

        pla_box = QGroupBox("PLA BANKING MAP ($0001 BITS 2:0)")
        pla_box.setStyleSheet("QGroupBox { color: #C4B5FD; font-weight: bold; border: 1px solid #30363D; padding-top: 12px; }")
        pl_lay = QVBoxLayout(pla_box)
        self._pla_a000 = QLabel("$A000–$BFFF: BASIC ROM (8 KB)")
        self._pla_d000 = QLabel("$D000–$DFFF: I/O (VIC, SID, Color, CIA1/2, REU)")
        self._pla_e000 = QLabel("$E000–$FFFF: KERNAL ROM (8 KB)")
        for lbl in (self._pla_a000, self._pla_d000, self._pla_e000):
            lbl.setStyleSheet("color: #E5E7EB; font-family: 'DejaVu Sans Mono'; font-size: 11px;")
            pl_lay.addWidget(lbl)
        mlay.addWidget(pla_box)

        reu_box = QGroupBox("COMMODORE 1750 REU — 512 KB RAM EXPANSION ($DF00–$DF0A)")
        reu_box.setStyleSheet("QGroupBox { color: #6EE7B7; font-weight: bold; border: 1px solid #30363D; padding-top: 12px; }")
        rl_lay = QVBoxLayout(reu_box)
        self._reu_status = QLabel("Status: 0x10 (512 KB Ready) | DMA Ops: 0")
        self._reu_c64 = QLabel("C64 Base ($DF02–$DF03): $0000")
        self._reu_addr = QLabel("REU Addr ($DF04–$DF06): $00000 (Bank 0/7)")
        self._reu_len = QLabel("DMA Len  ($DF07–$DF08): $FFFF")
        for lbl in (self._reu_status, self._reu_c64, self._reu_addr, self._reu_len):
            lbl.setStyleSheet("color: #D1FAE5; font-family: 'DejaVu Sans Mono'; font-size: 11px;")
            rl_lay.addWidget(lbl)
        mlay.addWidget(reu_box)
        mlay.addStretch()
        tabs.addTab(mem_tab, "Memory & REU 512KB")

        # --- Tab 4: Physical Hardware Connectors & Pinouts ---
        conn_tab = QWidget()
        cn_lay = QVBoxLayout(conn_tab)
        connectors = [
            (
                "EXPANSION PORT (44-Pin Edge Connector)",
                "Signals: EXROM*, GAME*, IO1* ($DE00), IO2* ($DF00), ROML* ($8000), ROMH* ($A000/$E000), IRQ*, NMI*, DMA*, BA, PHI2, R/W*, D0–D7, A0–A15",
            ),
            (
                "JOYSTICK PORTS 1 & 2 (Atari DE-9)",
                "Pin 1: UP | Pin 2: DOWN | Pin 3: LEFT | Pin 4: RIGHT | Pin 5: POTY | Pin 6: FIRE | Pin 7: +5V | Pin 8: GND | Pin 9: POTX",
            ),
            (
                "SERIAL IEC BUS (6-Pin DIN)",
                "Pin 1: SRQ IN | Pin 2: GND | Pin 3: ATN (CIA2 PA3) | Pin 4: CLK (PA4/6) | Pin 5: DATA (PA5/7) | Pin 6: RESET*",
            ),
            (
                "USER PORT (24-Pin Edge: RS-232 / Centronics / GPIO)",
                "Pins C–L: PB0–PB7 (CIA2 $DD01) | Pin M: PA2 | Pin 8: PC2* | Pin B: FLAG2* | Pin 9: ATN* | Pin 2/10/11: +5V / 9VAC",
            ),
            (
                "CASSETTE / DATASETTE (6-Pin Edge)",
                "Pin 1: GND | Pin 2: +5V | Pin 3: MOTOR (6510 P5) | Pin 4: READ (CIA1 FLAG*) | Pin 5: WRITE (6510 P3) | Pin 6: SENSE (6510 P4)",
            ),
        ]
        for title_txt, pins_txt in connectors:
            cbox = QGroupBox(title_txt)
            cbox.setStyleSheet("QGroupBox { color: #FDE68A; font-weight: bold; border: 1px solid #30363D; padding-top: 10px; font-size: 10px; }")
            cl = QVBoxLayout(cbox)
            pl = QLabel(pins_txt)
            pl.setWordWrap(True)
            pl.setStyleSheet("color: #D1D5DB; font-family: 'DejaVu Sans Mono'; font-size: 10px;")
            cl.addWidget(pl)
            cn_lay.addWidget(cbox)
        cn_lay.addStretch()
        tabs.addTab(conn_tab, "Connectors & Pinouts")

    def _on_joy_toggle(self, port: int, bit: int, name: str, pressed: bool):
        btn = self._joy_btns[port][bit]
        if pressed:
            self._joy_masks[port] &= ~(1 << bit)
            btn.setText(f"{name}\n(0)")
            btn.setStyleSheet(self.BTN_ACTIVE)
        else:
            self._joy_masks[port] |= (1 << bit)
            btn.setText(f"{name}\n(1)")
            btn.setStyleSheet(self.BTN_IDLE)
        mask = self._joy_masks[port]
        self._joy_hex[port].setText(f"Pin Register: 0x{mask:02X} ({mask:08b})")
        self.joystick_changed.emit(port, mask)

    def _on_user_bit(self, bit: int, high: bool):
        btn = self._up_leds[bit]
        btn.setText("1" if high else "0")
        self.user_port_bit_toggled.emit(bit, high)

    @Slot(int, int, int, int)
    def update_ports(self, cia2_pra: int, cia2_prb: int, cia2_ddrb: int, port6510: int):
        snap = (cia2_pra, cia2_prb, cia2_ddrb, port6510)
        if snap == self._last_ports_snap:
            return
        self._last_ports_snap = snap
        for bit, led in self._iec_leds.items():
            val = (cia2_pra >> bit) & 1
            led.setText(str(val))
            led.setStyleSheet(self.LED_HIGH if val else self.LED_LOW)
        bank = (~cia2_pra) & 0x03
        bank_bases = ["$0000–$3FFF", "$4000–$7FFF", "$8000–$BFFF", "$C000–$FFFF"]
        self._vic_bank_lbl.setText(f"VIC-II 16KB Bank: {bank} ({bank_bases[bank]})")

        for bit in range(8):
            is_out = bool((cia2_ddrb >> bit) & 1)
            self._up_dir[bit].setText("OUT" if is_out else "IN")
            if is_out:
                val = (cia2_prb >> bit) & 1
                btn = self._up_leds[bit]
                btn.blockSignals(True)
                btn.setChecked(bool(val))
                btn.setText(str(val))
                btn.setStyleSheet(self.BTN_ACTIVE if val else self.BTN_IDLE)
                btn.blockSignals(False)

        for bit, led in self._p6510_leds.items():
            val = (port6510 >> bit) & 1
            led.setText(str(val))
            led.setStyleSheet(self.LED_HIGH if val else self.LED_LOW)

        loram = bool(port6510 & 0x01)
        hiram = bool(port6510 & 0x02)
        charen = bool(port6510 & 0x04)
        self._pla_a000.setText(f"$A000–$BFFF: {'BASIC ROM (8 KB)' if (loram and hiram) else '64KB RAM'}")
        if not loram and not hiram:
            d000_src = "64KB RAM"
        elif not charen:
            d000_src = "Character ROM (4 KB)"
        else:
            d000_src = "I/O (VIC-II, SID, Color, CIA1/2, REU)"
        self._pla_d000.setText(f"$D000–$DFFF: {d000_src}")
        self._pla_e000.setText(f"$E000–$FFFF: {'KERNAL ROM (8 KB)' if hiram else '64KB RAM'}")

    @Slot(int, int, int, int, int)
    def update_reu(self, status: int, c64_base: int, reu_addr: int, tx_len: int, dma_cnt: int):
        snap = (status, c64_base, reu_addr, tx_len, dma_cnt)
        if snap == self._last_reu_snap:
            return
        self._last_reu_snap = snap
        bank = (reu_addr >> 16) & 0x07
        self._reu_status.setText(f"Status: 0x{status:02X} (512 KB) | DMA Ops: {dma_cnt}")
        self._reu_c64.setText(f"C64 Base ($DF02–$DF03): ${c64_base:04X}")
        self._reu_addr.setText(f"REU Addr ($DF04–$DF06): ${reu_addr:05X} (Bank {bank}/7)")
        self._reu_len.setText(f"DMA Len  ($DF07–$DF08): ${tx_len:04X}")
