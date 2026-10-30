#!/usr/bin/env python3
"""
GTD 1.5 - Virtual Display & Keypad Console (Renesas RX66N)
Interactive PySide6 Desktop Visualizer for UC1608 Monochrome LCD & 3x4 Matrix Keypad.
Reconstructs display directly from hardware bus decoder telemetry and validates protocol.
"""

import sys
import socket
import time
import struct
import numpy as np
from PySide6.QtCore import Qt, QThread, Signal, Slot, QTimer, QRect
from PySide6.QtGui import QPainter, QColor, QFont, QPen, QBrush, QImage, QPixmap
from PySide6.QtWidgets import (
    QApplication, QMainWindow, QWidget, QVBoxLayout, QHBoxLayout,
    QLabel, QPushButton, QGridLayout, QFrame, QButtonGroup, QComboBox
)

# Display dimensions
LCD_WIDTH  = 240
LCD_HEIGHT = 128
LCD_PAGES  = 16 # 128 / 8
FB_SIZE    = LCD_WIDTH * LCD_PAGES # 3840 bytes

# Theme color palettes: (bg_color, pixel_on, pixel_off_ghost, bezel_bg)
THEMES = {
    "Classic STN Green": {
        "bg": QColor(139, 163, 92),
        "on": QColor(26, 36, 14),
        "ghost": QColor(130, 153, 85),
        "bezel": QColor(35, 42, 30),
        "frame_border": QColor(60, 75, 50)
    },
    "FSTN White / Blue": {
        "bg": QColor(205, 222, 230),
        "on": QColor(14, 27, 44),
        "ghost": QColor(192, 208, 216),
        "bezel": QColor(25, 35, 45),
        "frame_border": QColor(50, 70, 90)
    },
    "Amber Industrial": {
        "bg": QColor(218, 148, 32),
        "on": QColor(35, 20, 5),
        "ghost": QColor(200, 135, 25),
        "bezel": QColor(40, 30, 15),
        "frame_border": QColor(80, 55, 25)
    }
}

# Keypad 3x4 Matrix Mapping: [Col (0..2), Row (0..3)]
KEY_MATRIX_MAP = {
    "F1":      (0, 0),
    "MENU":    (0, 1),
    "DFST":    (0, 2),
    "SS/CONT": (0, 3),
    "F2":      (1, 0),
    "F3":      (1, 1),
    "ALARM":   (1, 2),
    "F4":      (1, 3),
    "DOWN":    (2, 0),
    "EQUAL":   (2, 1),
    "UP":      (2, 2),
}

UDP_CMD_PORT = 9998

class UDPReceiverThread(QThread):
    frame_received = Signal(bytes, int) # (ddram_bytes, port3_podr)
    telemetry_received = Signal(dict)
    fps_updated = Signal(float)
    resync_requested = Signal()

    def __init__(self, port=9999):
        super().__init__()
        self.port = port
        self.running = True
        self.last_seq = None

    def run(self):
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        sock.bind(("0.0.0.0", self.port))
        sock.settimeout(0.5)

        frame_count = 0
        last_time = time.time()

        while self.running:
            try:
                data, _ = sock.recvfrom(8192)
                if len(data) >= FB_SIZE:
                    fb_bytes = data[:FB_SIZE]
                    port3_podr = data[FB_SIZE] if len(data) > FB_SIZE else 0
                    self.frame_received.emit(fb_bytes, port3_podr)

                    if len(data) >= 3925:
                        strobes, cmds, data_writes, violations = struct.unpack_from('<IIII', data, 3841)
                        active_page = data[3857]
                        active_col = data[3858]
                        display_on = (data[3859] != 0)
                        contrast = data[3860]
                        last_msg = data[3861:3861+64].split(b'\x00')[0].decode('ascii', errors='ignore')

                        seq_num = 0
                        disp_ver = 0
                        if len(data) >= 3933:
                            seq_num, disp_ver = struct.unpack_from('<II', data, 3925)
                            if self.last_seq is not None and seq_num > self.last_seq + 1:
                                gap = seq_num - (self.last_seq + 1)
                                print(f"[Visualizer] Transport gap detected: missed {gap} frame(s). Requesting resync...")
                                self.resync_requested.emit()
                            self.last_seq = seq_num

                        telem = {
                            'strobes': strobes,
                            'cmds': cmds,
                            'data_writes': data_writes,
                            'violations': violations,
                            'page': active_page,
                            'col': active_col,
                            'display_on': display_on,
                            'contrast': contrast,
                            'last_msg': last_msg,
                            'seq_num': seq_num,
                            'disp_ver': disp_ver
                        }
                        self.telemetry_received.emit(telem)

                    frame_count += 1
                    now = time.time()
                    if now - last_time >= 1.0:
                        fps = frame_count / (now - last_time)
                        self.fps_updated.emit(fps)
                        frame_count = 0
                        last_time = now
            except socket.timeout:
                now = time.time()
                if now - last_time >= 1.0:
                    fps = frame_count / (now - last_time)
                    self.fps_updated.emit(fps)
                    frame_count = 0
                    last_time = now
            except Exception as e:
                time.sleep(0.01)

        sock.close()

    def stop(self):
        self.running = False
        self.wait()

class LcdDisplayWidget(QWidget):
    def __init__(self, parent=None):
        super().__init__(parent)
        self.scale_factor = 4
        self.setFixedSize(LCD_WIDTH * self.scale_factor, LCD_HEIGHT * self.scale_factor)
        self.current_theme = "Classic STN Green"
        self.fb = bytes(FB_SIZE)
        self.image = QImage(LCD_WIDTH, LCD_HEIGHT, QImage.Format_RGB32)
        self.grid_overlay = None
        self.update_grid_overlay()
        self.update_image()

    def update_grid_overlay(self):
        theme = THEMES[self.current_theme]
        self.grid_overlay = QPixmap(self.width(), self.height())
        self.grid_overlay.fill(Qt.transparent)
        painter = QPainter(self.grid_overlay)
        painter.setPen(QPen(theme["ghost"], 1))
        for x in range(0, self.width(), self.scale_factor):
            painter.drawLine(x, 0, x, self.height())
        for y in range(0, self.height(), self.scale_factor):
            painter.drawLine(0, y, self.width(), y)
        painter.end()

    def set_theme(self, theme_name):
        if theme_name in THEMES:
            self.current_theme = theme_name
            self.update_grid_overlay()
            self.update_image()
            self.update()

    def set_framebuffer(self, fb_bytes):
        if len(fb_bytes) >= FB_SIZE:
            new_fb = bytes(fb_bytes[:FB_SIZE])
            if new_fb != self.fb:
                self.fb = new_fb
                self.update_image()
                self.update()

    def update_image(self):
        theme = THEMES[self.current_theme]
        bg = np.uint32(theme["bg"].rgb())
        on = np.uint32(theme["on"].rgb())

        # Vectorized bit-unpacking for UC1608: 16 vertical pages x 240 columns
        arr = np.frombuffer(self.fb, dtype=np.uint8).reshape((16, 240))
        bits = np.unpackbits(arr[:, :, None], axis=2, bitorder='little')
        mono = bits.transpose((0, 2, 1)).reshape((128, 240))

        # Map to 32-bit RGB image buffer directly
        rgb_data = np.where(mono, on, bg).astype(np.uint32)
        qimg = QImage(rgb_data.data, 240, 128, 240 * 4, QImage.Format_RGB32)
        self.image = qimg.copy()

    def paintEvent(self, event):
        painter = QPainter(self)
        painter.drawImage(self.rect(), self.image)
        if self.grid_overlay:
            painter.drawPixmap(0, 0, self.grid_overlay)

class MainWindow(QMainWindow):
    def __init__(self):
        super().__init__()
        self.setWindowTitle("GTD 1.5 - Hardware Bus Decoder & Virtual Console (Renesas RX66N)")
        self.setStyleSheet("""
            QMainWindow {
                background-color: #14171E;
            }
            QLabel {
                color: #D8DEE9;
                font-family: 'Monospace', 'Courier New', sans-serif;
            }
            QFrame#bezelFrame {
                background-color: #20242E;
                border: 3px solid #363B48;
                border-radius: 8px;
            }
            QPushButton.keyBtn {
                background-color: #252A36;
                color: #FFFFFF;
                border: 2px solid #3F475A;
                border-radius: 6px;
                font-weight: bold;
                font-size: 13px;
                padding: 10px 14px;
                min-width: 80px;
                min-height: 40px;
            }
            QPushButton.keyBtn:hover {
                background-color: #343B4D;
                border-color: #5E6984;
            }
            QPushButton.keyBtn:pressed {
                background-color: #00ADB5;
                color: #000000;
                border-color: #00FFF5;
            }
            QPushButton.testBtn {
                background-color: #2F3542;
                color: #ECEFF4;
                border: 1px solid #4C566A;
                border-radius: 4px;
                font-size: 10px;
                font-weight: bold;
                padding: 4px 8px;
            }
            QPushButton.testBtn:hover {
                background-color: #BF616A;
                color: #FFFFFF;
                border-color: #E74C3C;
            }
            QComboBox {
                background-color: #252A36;
                color: #FFFFFF;
                border: 1px solid #3F475A;
                border-radius: 4px;
                padding: 4px 8px;
            }
        """)

        # Direct UDP Command Socket for Keypad & Protocol Injection (Port 9998)
        self.cmd_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

        # Cache states to avoid high-frequency setStyleSheet CSS re-parsing
        self.last_led0_state = None
        self.last_led1_state = None
        self.last_violations = None

        # Keypad safety auto-release timer (250ms fallback)
        self.auto_release_timer = QTimer(self)
        self.auto_release_timer.setSingleShot(True)
        self.auto_release_timer.timeout.connect(self.on_auto_release_timeout)

        # Main Layout
        central = QWidget()
        self.setCentralWidget(central)
        main_layout = QVBoxLayout(central)
        main_layout.setContentsMargins(18, 14, 18, 16)
        main_layout.setSpacing(10)

        # --- Top Header Bar ---
        header_layout = QHBoxLayout()
        
        self.title_label = QLabel("GTD 1.5 UC1608 HARDWARE BUS DECODER & CONSOLE")
        self.title_label.setStyleSheet("font-size: 15px; font-weight: bold; color: #00ADB5; letter-spacing: 1px;")
        header_layout.addWidget(self.title_label)

        header_layout.addStretch()

        # LED0 & LED1 indicators
        self.led0_dot = QLabel("● LED0 (P32)")
        self.led0_dot.setStyleSheet("font-weight: bold; color: #444;")
        header_layout.addWidget(self.led0_dot)
        header_layout.addSpacing(10)

        self.led1_dot = QLabel("● LED1 (P33)")
        self.led1_dot.setStyleSheet("font-weight: bold; color: #444;")
        header_layout.addWidget(self.led1_dot)
        header_layout.addSpacing(20)

        # Bus Activity & Event-Driven Status
        self.fps_label = QLabel("BUS: Standby (0% Bus CPU) | Event-Driven")
        self.fps_label.setStyleSheet("color: #9E9E9E; font-size: 12px;")
        header_layout.addWidget(self.fps_label)
        header_layout.addSpacing(15)

        # Theme selector
        theme_combo = QComboBox()
        theme_combo.addItems(list(THEMES.keys()))
        theme_combo.currentTextChanged.connect(self.on_theme_changed)
        header_layout.addWidget(theme_combo)

        main_layout.addLayout(header_layout)

        # --- Center: LCD Display Bezel ---
        bezel = QFrame()
        bezel.setObjectName("bezelFrame")
        bezel_layout = QVBoxLayout(bezel)
        bezel_layout.setContentsMargins(10, 10, 10, 10)
        bezel_layout.setAlignment(Qt.AlignCenter)

        self.lcd = LcdDisplayWidget()
        bezel_layout.addWidget(self.lcd)
        main_layout.addWidget(bezel, alignment=Qt.AlignCenter)

        # --- Middle: Hardware Bus Decoder & Protocol Validator Panel ---
        bus_panel = QFrame()
        bus_panel.setStyleSheet("""
            QFrame {
                background-color: #191C24;
                border: 1px solid #2B303C;
                border-radius: 6px;
                padding: 2px 6px;
            }
        """)
        bus_layout = QHBoxLayout(bus_panel)
        bus_layout.setContentsMargins(10, 6, 10, 6)

        # Protocol Status Indicator
        self.proto_status = QLabel("● PROTOCOL: VALIDATED (0 ERRORS)")
        self.proto_status.setStyleSheet("color: #00FF66; font-weight: bold; font-size: 11px;")
        bus_layout.addWidget(self.proto_status)
        bus_layout.addSpacing(12)

        # Bus Strobe / Command / Data Counters
        self.strobes_lbl = QLabel("STROBES: 0")
        self.strobes_lbl.setStyleSheet("color: #88C0D0; font-size: 11px;")
        bus_layout.addWidget(self.strobes_lbl)
        bus_layout.addSpacing(8)

        self.cmds_lbl = QLabel("CMDS: 0")
        self.cmds_lbl.setStyleSheet("color: #81A1C1; font-size: 11px;")
        bus_layout.addWidget(self.cmds_lbl)
        bus_layout.addSpacing(8)

        self.data_lbl = QLabel("DATA: 0")
        self.data_lbl.setStyleSheet("color: #B48EAD; font-size: 11px;")
        bus_layout.addWidget(self.data_lbl)
        bus_layout.addSpacing(8)

        self.addr_lbl = QLabel("ADDR: P00:C000")
        self.addr_lbl.setStyleSheet("color: #EBCB8B; font-size: 11px;")
        bus_layout.addWidget(self.addr_lbl)
        bus_layout.addSpacing(8)

        self.ver_lbl = QLabel("VER: 0")
        self.ver_lbl.setStyleSheet("color: #D08770; font-size: 11px;")
        bus_layout.addWidget(self.ver_lbl)
        bus_layout.addSpacing(8)

        self.seq_lbl = QLabel("SEQ: 0")
        self.seq_lbl.setStyleSheet("color: #A3BE8C; font-size: 11px;")
        bus_layout.addWidget(self.seq_lbl)

        bus_layout.addStretch()

        # Error injection buttons for verification
        btn_inv_cmd = QPushButton("⚡ Inject Invalid Cmd")
        btn_inv_cmd.setProperty("class", "testBtn")
        btn_inv_cmd.clicked.connect(self.inject_test_invalid_cmd)
        bus_layout.addWidget(btn_inv_cmd)

        btn_cs_err = QPushButton("⚡ Inject CS Error")
        btn_cs_err.setProperty("class", "testBtn")
        btn_cs_err.clicked.connect(self.inject_test_cs_error)
        bus_layout.addWidget(btn_cs_err)

        main_layout.addWidget(bus_panel)

        # Violation Alert Banner (Hidden by default, turns red on violation)
        self.alert_banner = QLabel("STATUS: All bus writes conform to UC1608 hardware specification.")
        self.alert_banner.setStyleSheet("color: #4C566A; font-size: 10px; font-style: italic; padding-left: 4px;")
        main_layout.addWidget(self.alert_banner)

        # --- Bottom: Keypad Matrix (3 cols x 4 rows) ---
        keypad_frame = QFrame()
        keypad_frame.setStyleSheet("background-color: #1A1D26; border: 2px solid #2B313E; border-radius: 8px; padding: 6px;")
        keypad_vbox = QVBoxLayout(keypad_frame)
        keypad_vbox.setContentsMargins(10, 4, 10, 6)

        keypad_title = QLabel("PHYSICAL 3x4 MATRIX KEYPAD (CLICK OR USE HOTKEYS)")
        keypad_title.setStyleSheet("font-size: 11px; font-weight: bold; color: #7F8C9E;")
        keypad_title.setAlignment(Qt.AlignCenter)
        keypad_vbox.addWidget(keypad_title)

        grid = QGridLayout()
        grid.setSpacing(8)
        grid.setAlignment(Qt.AlignCenter)

        buttons_matrix = [
            [("F1 (F1)", "F1"),       ("F2 (F2)", "F2"),       ("DOWN (▼)", "DOWN")],
            [("MENU (M)", "MENU"),    ("F3 (F3)", "F3"),       ("EQUAL (=)", "EQUAL")],
            [("DFST (D)", "DFST"),    ("ALARM (A)", "ALARM"),  ("UP (▲)", "UP")],
            [("SS/CONT (S)", "SS/CONT"), ("F4 (F4)", "F4"),    ("------", None)]
        ]

        for row, cols in enumerate(buttons_matrix):
            for col, (label, key_id) in enumerate(cols):
                btn = QPushButton(label)
                btn.setProperty("class", "keyBtn")
                if key_id:
                    btn.pressed.connect(lambda k=key_id: self.on_key_press(k))
                    btn.released.connect(self.on_key_release)
                else:
                    btn.setEnabled(False)
                    btn.setStyleSheet("background-color: #14171E; border: 1px dashed #282E3D; color: #353B4B;")
                grid.addWidget(btn, row, col)

        keypad_vbox.addLayout(grid)
        main_layout.addWidget(keypad_frame, alignment=Qt.AlignCenter)

        # Start UDP Receiver Thread
        self.receiver = UDPReceiverThread(9999)
        self.receiver.frame_received.connect(self.on_frame_received)
        self.receiver.telemetry_received.connect(self.on_telemetry_received)
        self.receiver.fps_updated.connect(self.on_fps_updated)
        self.receiver.resync_requested.connect(self.request_sync)
        self.receiver.start()

        # Request initial framebuffer synchronization from Renode
        QTimer.singleShot(150, self.request_sync)

        if '--test-capture' in sys.argv:
            QTimer.singleShot(300, self.request_sync)
            QTimer.singleShot(12000, self.auto_capture_and_exit)
        elif '--test-capture-error' in sys.argv:
            QTimer.singleShot(15000, self.save_error_screenshot_and_quit)
        elif '--test-keypad-capture' in sys.argv:
            QTimer.singleShot(1000, self.auto_keypad_step1_press_f1)
            QTimer.singleShot(12000, QApplication.quit)

    def auto_capture_and_exit(self):
        pixmap = self.grab()
        out_path = '/home/fbetancourt/.gemini/antigravity/brain/0b538069-6a00-428c-b8d6-106fee0512c7/lcd_console_render.png'
        pixmap.save(out_path)
        print(f"[lcd_gui_visualizer] Saved pixel-perfect screenshot to {out_path}")
        QApplication.quit()

    def auto_inject_and_capture_error(self):
        print("[lcd_gui_visualizer] Injecting test unknown opcode 0x55...")
        self.inject_test_invalid_cmd()
        QTimer.singleShot(1000, self.save_error_screenshot_and_quit)

    def save_error_screenshot_and_quit(self):
        pixmap = self.grab()
        out_path = '/home/fbetancourt/.gemini/antigravity/brain/0b538069-6a00-428c-b8d6-106fee0512c7/lcd_console_error_detected.png'
        pixmap.save(out_path)
        print(f"[lcd_gui_visualizer] Saved error detection screenshot to {out_path}")
        QApplication.quit()

    def auto_keypad_step1_press_f1(self):
        print("[lcd_gui_visualizer] Automated Test: Pressing [F1]...")
        self.on_key_press("F1")
        QTimer.singleShot(1500, self.auto_keypad_step2_capture_f1)

    def auto_keypad_step2_capture_f1(self):
        pixmap = self.grab()
        out_path = '/home/fbetancourt/.gemini/antigravity/brain/0b538069-6a00-428c-b8d6-106fee0512c7/lcd_console_f1_pressed.png'
        pixmap.save(out_path)
        print(f"[lcd_gui_visualizer] Saved F1 pressed screenshot to {out_path}")
        self.on_key_release()
        QTimer.singleShot(1000, self.auto_keypad_step3_press_menu)

    def auto_keypad_step3_press_menu(self):
        print("[lcd_gui_visualizer] Automated Test: Pressing [MENU]...")
        self.on_key_press("MENU")
        QTimer.singleShot(1500, self.auto_keypad_step4_capture_menu)

    def auto_keypad_step4_capture_menu(self):
        pixmap = self.grab()
        out_path = '/home/fbetancourt/.gemini/antigravity/brain/0b538069-6a00-428c-b8d6-106fee0512c7/lcd_console_menu_pressed.png'
        pixmap.save(out_path)
        print(f"[lcd_gui_visualizer] Saved MENU pressed screenshot to {out_path}")
        self.on_key_release()
        QTimer.singleShot(800, QApplication.quit)

    def request_sync(self):
        self.send_cmd(bytes([0xFE, 0xFE]))

    def send_cmd(self, payload):
        if getattr(self, 'is_closing', False) or not self.cmd_sock:
            return
        try:
            self.cmd_sock.sendto(payload, ("127.0.0.1", UDP_CMD_PORT))
        except Exception as e:
            if not getattr(self, 'is_closing', False):
                print(f"[Keypad] Error sending UDP command: {e}")

    def inject_test_invalid_cmd(self):
        print("[lcd_gui_visualizer] Sending test invalid opcode 0x55 via UDP...")
        self.send_cmd(bytes([0xAA, 0x55]))

    def inject_test_cs_error(self):
        print("[lcd_gui_visualizer] Sending test CS inactive error via UDP...")
        self.send_cmd(bytes([0xBB, 0xAA]))

    def on_auto_release_timeout(self):
        self.send_cmd(bytes([255, 255]))
        print("[Keypad] Safety auto-release watchdog fired (250ms timeout)")

    def on_key_press(self, key_id):
        if key_id in KEY_MATRIX_MAP:
            col, row = KEY_MATRIX_MAP[key_id]
            self.send_cmd(bytes([col, row]))
            print(f"[Keypad] Key '{key_id}' pressed -> Col {col}, Row {row}")
            self.auto_release_timer.start(250)

    def on_key_release(self):
        self.auto_release_timer.stop()
        self.send_cmd(bytes([255, 255]))

    @Slot(bytes, int)
    def on_frame_received(self, fb_bytes, port3_podr):
        non_zero = sum(1 for b in fb_bytes if b != 0)
        self.lcd.set_framebuffer(fb_bytes)
        
        # Update LED0 / LED1 indicators from Port 3 only when state changes
        led0_on = (port3_podr & (1 << 2)) != 0
        if led0_on != self.last_led0_state:
            self.last_led0_state = led0_on
            self.led0_dot.setStyleSheet(
                f"font-weight: bold; color: {'#00FF66' if led0_on else '#444'};"
            )

        led1_on = (port3_podr & (1 << 3)) != 0
        if led1_on != self.last_led1_state:
            self.last_led1_state = led1_on
            self.led1_dot.setStyleSheet(
                f"font-weight: bold; color: {'#FFAA00' if led1_on else '#444'};"
            )

        if '--test-capture' in sys.argv and non_zero > 100 and not hasattr(self, '_captured'):
            self._captured = True
            print(f"[lcd_gui_visualizer] Received populated frame with {non_zero} non-zero bytes from Bus Decoder! Capturing...")
            QTimer.singleShot(600, self.auto_capture_and_exit)

        if '--test-capture-error' in sys.argv and non_zero > 100 and not hasattr(self, '_error_injected'):
            self._error_injected = True
            print(f"[lcd_gui_visualizer] Populated frame received ({non_zero} non-zero bytes). Injecting test invalid opcode 0x55...")
            self.inject_test_invalid_cmd()

        if '--test-keypad-capture' in sys.argv and non_zero > 100 and not hasattr(self, '_keypad_test_started'):
            self._keypad_test_started = True
            print(f"[lcd_gui_visualizer] Populated frame received ({non_zero} non-zero bytes). Starting keypad test sequence in 800ms...")
            QTimer.singleShot(800, self.auto_keypad_step1_press_f1)

    @Slot(dict)
    def on_telemetry_received(self, telem):
        if getattr(self, '_last_telem_writes', None) != telem['data_writes']:
            self._last_telem_writes = telem['data_writes']
            self.strobes_lbl.setText(f"STROBES: {telem['strobes']:,}")
            self.cmds_lbl.setText(f"CMDS: {telem['cmds']:,}")
            self.data_lbl.setText(f"DATA: {telem['data_writes']:,}")
            self.addr_lbl.setText(f"ADDR: P{telem['page']:02d}:C{telem['col']:03d}")

        if 'disp_ver' in telem:
            self.ver_lbl.setText(f"VER: {telem['disp_ver']}")
        if 'seq_num' in telem:
            self.seq_lbl.setText(f"SEQ: {telem['seq_num']}")

        violations = telem['violations']
        if violations != self.last_violations:
            self.last_violations = violations
            if violations == 0:
                self.proto_status.setText("● PROTOCOL: VALIDATED (0 ERRORS)")
                self.proto_status.setStyleSheet("color: #00FF66; font-weight: bold; font-size: 11px;")
                self.alert_banner.setText("STATUS: All bus writes conform to UC1608 hardware specification.")
                self.alert_banner.setStyleSheet("color: #4C566A; font-size: 10px; font-style: italic; padding-left: 4px;")
            else:
                self.proto_status.setText(f"⚠ PROTOCOL ALERT: {violations} VIOLATION(S) DETECTED")
                self.proto_status.setStyleSheet("color: #FF3344; font-weight: bold; font-size: 11px;")
                self.alert_banner.setText(f"VIOLATION ALERT: {telem['last_msg']}")
                self.alert_banner.setStyleSheet("color: #FF5555; font-weight: bold; font-size: 10px; padding-left: 4px;")

            if '--test-capture-error' in sys.argv and not hasattr(self, '_error_captured'):
                self._error_captured = True
                print(f"[lcd_gui_visualizer] Violation received in telemetry: {telem['last_msg']}! Capturing error screenshot...")
                QTimer.singleShot(250, self.save_error_screenshot_and_quit)

    @Slot(float)
    def on_fps_updated(self, fps):
        if fps > 0.1:
            self.fps_label.setText(f"BUS: {fps:.1f} evts/s | Event-Driven")
            self.fps_label.setStyleSheet("color: #00ADB5; font-size: 12px; font-weight: bold;")
        else:
            self.fps_label.setText("BUS: Standby (0% Bus CPU) | Event-Driven")
            self.fps_label.setStyleSheet("color: #9E9E9E; font-size: 12px;")

    def on_theme_changed(self, theme_name):
        self.lcd.set_theme(theme_name)

    def keyPressEvent(self, event):
        key = event.key()
        if key == Qt.Key_F1:     self.on_key_press("F1")
        elif key == Qt.Key_F2:   self.on_key_press("F2")
        elif key == Qt.Key_F3:   self.on_key_press("F3")
        elif key == Qt.Key_F4:   self.on_key_press("F4")
        elif key == Qt.Key_M:    self.on_key_press("MENU")
        elif key == Qt.Key_D:    self.on_key_press("DFST")
        elif key == Qt.Key_S:    self.on_key_press("SS/CONT")
        elif key == Qt.Key_A:    self.on_key_press("ALARM")
        elif key == Qt.Key_Down: self.on_key_press("DOWN")
        elif key == Qt.Key_Up:   self.on_key_press("UP")
        elif key in (Qt.Key_Return, Qt.Key_Enter, Qt.Key_Equal): self.on_key_press("EQUAL")
        else:
            super().keyPressEvent(event)

    def keyReleaseEvent(self, event):
        self.on_key_release()
        super().keyReleaseEvent(event)

    def closeEvent(self, event):
        self.is_closing = True
        if self.receiver:
            self.receiver.stop()
        if self.cmd_sock:
            try:
                self.cmd_sock.close()
            except Exception:
                pass
        super().closeEvent(event)

def main():
    app = QApplication(sys.argv)
    window = MainWindow()
    window.show()
    sys.exit(app.exec())

if __name__ == "__main__":
    main()
