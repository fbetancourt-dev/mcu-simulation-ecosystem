#!/usr/bin/env python3
"""
Interactive Virtual Hardware GUI Dashboard for STMicroelectronics STR710RZ Simulation
Dual-Engine Virtual Platform (QEMU 11.1.3 & Renode v1.17.0)
Architecture: ARM7TDMI / ARMv4T @ 66 MHz, 256 KB Flash, 64 KB SRAM

Features:
- Dual-Engine Selector (QEMU 11.1.3 & Renode v1.17.0)
- Real-Time TIM0 PWM Oscilloscope Scope
- 3x RGB Virtual LEDs (P0.8 Green, P0.9 Red, P0.10 Blue)
- 2x Hardware Pushbutton Simulators (SW0 P0.12, SW1 P0.13)
- Peripheral Protocol Test Suite & Live Status Badges:
  * BSPI0 (Loopback & Winbond W25Q128 JEDEC ID)
  * I2C0 (FXOS8700CQ Accelerometer WHO_AM_I 0xC7)
  * Bosch C_CAN (Loopback & Message Objects)
  * LIN (Break Field, Sync 0x55, Protected ID)
  * RS-485 (Transceiver Driver Enable DE/RE)
  * USB0 Full-Speed (Controller Reset & EP0 BDT)
  * FatFs (FAT32 Volume Geometry & Mounting)
- Interactive UART0 Terminal Console (115200 8N1)
- Snapshot Capture Engine

Copyright (c) 2026 Francisco Betancourt
"""

import tkinter as tk
from tkinter import ttk, scrolledtext
import subprocess
import threading
import time
import os
import sys
import socket
import re

DEMO_DIR = os.path.abspath(os.path.dirname(__file__))
ELF_PATH = os.path.join(DEMO_DIR, "build", "str710_demo.elf")
RESC_PATH = os.path.join(DEMO_DIR, "str710_demo.resc")
QEMU_BIN = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/simulators/qemu/build/qemu-system-arm"
RENODE_BIN = "/home/fbetancourt/Applications/renode/renode"

class STR710Dashboard:
    def __init__(self, root):
        self.root = root
        self.root.title("STMicroelectronics STR710RZ - Simulation Dashboard (QEMU 11.1.3 & Renode v1.17.0)")
        self.root.geometry("1100x870")
        self.root.configure(bg="#181825")

        self.backend = tk.StringVar(value="qemu")
        self.proc = None
        self.renode_socket = None
        self.running = False

        # Peripheral states
        self.led_red = False
        self.led_green = False
        self.led_blue = False
        self.current_duty = 50.0

        self.setup_ui()
        self.start_backend()

    def setup_ui(self):
        style = ttk.Style()
        style.theme_use("clam")

        # 1. Header
        title_frame = tk.Frame(self.root, bg="#11111b", pady=10, padx=20)
        title_frame.pack(fill=tk.X)

        title_lbl = tk.Label(
            title_frame,
            text="STMicroelectronics STR710RZ (ARM7TDMI / ARMv4T @ 66MHz)",
            font=("Helvetica", 15, "bold"),
            fg="#cba6f7",
            bg="#11111b"
        )
        title_lbl.pack(side=tk.LEFT)

        backend_frame = tk.Frame(title_frame, bg="#11111b")
        backend_frame.pack(side=tk.RIGHT)

        tk.Label(backend_frame, text="Engine:", font=("Helvetica", 10, "bold"), fg="#a6adc8", bg="#11111b").pack(side=tk.LEFT, padx=5)

        qemu_rb = tk.Radiobutton(
            backend_frame, text="QEMU 11.1.3", variable=self.backend, value="qemu",
            font=("Helvetica", 9, "bold"), fg="#89b4fa", bg="#11111b", selectcolor="#181825",
            activebackground="#11111b", activeforeground="#89b4fa", command=self.switch_backend
        )
        qemu_rb.pack(side=tk.LEFT, padx=4)

        renode_rb = tk.Radiobutton(
            backend_frame, text="Renode v1.17.0", variable=self.backend, value="renode",
            font=("Helvetica", 9, "bold"), fg="#a6e3a1", bg="#11111b", selectcolor="#181825",
            activebackground="#11111b", activeforeground="#a6e3a1", command=self.switch_backend
        )
        renode_rb.pack(side=tk.LEFT, padx=4)

        snap_btn = tk.Button(
            backend_frame, text="📸 Snapshot", font=("Helvetica", 9, "bold"),
            bg="#fab387", fg="#11111b", activebackground="#f9e2af", padx=8, pady=2,
            command=self.capture_snapshot
        )
        snap_btn.pack(side=tk.LEFT, padx=8)

        # 2. Main Hardware Panel
        hw_frame = tk.Frame(self.root, bg="#181825", padx=15, pady=6)
        hw_frame.pack(fill=tk.X)

        # 2.1 IOPORT0 RGB LEDs Card
        led_card = tk.LabelFrame(
            hw_frame, text=" IOPORT0 RGB LEDs (P0.8, P0.9, P0.10) ",
            font=("Helvetica", 10, "bold"), fg="#89b4fa", bg="#1e1e2e", padx=12, pady=8
        )
        led_card.grid(row=0, column=0, padx=6, sticky="nsew")

        leds_canvas_frame = tk.Frame(led_card, bg="#1e1e2e")
        leds_canvas_frame.pack(pady=4)

        self.led_canvas = tk.Canvas(leds_canvas_frame, width=150, height=44, bg="#1e1e2e", highlightthickness=0)
        self.led_canvas.pack()

        # Red, Green, Blue circles
        self.c_red = self.led_canvas.create_oval(10, 4, 46, 40, fill="#313244", outline="#45475a", width=2)
        self.c_green = self.led_canvas.create_oval(58, 4, 94, 40, fill="#313244", outline="#45475a", width=2)
        self.c_blue = self.led_canvas.create_oval(106, 4, 142, 40, fill="#313244", outline="#45475a", width=2)

        led_btn_frame = tk.Frame(led_card, bg="#1e1e2e")
        led_btn_frame.pack(pady=4)

        tk.Button(led_btn_frame, text="🔴 Red [1]", font=("Helvetica", 8, "bold"), bg="#f38ba8", fg="#11111b", command=lambda: self.send_cmd("1\n")).pack(side=tk.LEFT, padx=2)
        tk.Button(led_btn_frame, text="🟢 Green [2]", font=("Helvetica", 8, "bold"), bg="#a6e3a1", fg="#11111b", command=lambda: self.send_cmd("2\n")).pack(side=tk.LEFT, padx=2)
        tk.Button(led_btn_frame, text="🔵 Blue [3]", font=("Helvetica", 8, "bold"), bg="#89b4fa", fg="#11111b", command=lambda: self.send_cmd("3\n")).pack(side=tk.LEFT, padx=2)

        # 2.2 Pushbuttons Card (SW0 P0.12, SW1 P0.13)
        btn_card = tk.LabelFrame(
            hw_frame, text=" Pushbuttons (SW0 & SW1) ",
            font=("Helvetica", 10, "bold"), fg="#a6e3a1", bg="#1e1e2e", padx=12, pady=8
        )
        btn_card.grid(row=0, column=1, padx=6, sticky="nsew")

        btn_box = tk.Frame(btn_card, bg="#1e1e2e")
        btn_box.pack(pady=6)

        self.sw0_btn = tk.Button(btn_box, text="🔘 SW0 (P0.12)", font=("Helvetica", 9, "bold"), bg="#45475a", fg="#cdd6f4", activebackground="#a6e3a1", padx=6, pady=4)
        self.sw0_btn.pack(side=tk.LEFT, padx=4)
        self.sw0_btn.bind("<ButtonPress-1>", lambda e: self.on_btn_down("SW0", "b\n"))
        self.sw0_btn.bind("<ButtonRelease-1>", lambda e: self.on_btn_up("SW0"))

        self.sw1_btn = tk.Button(btn_box, text="🔘 SW1 (P0.13)", font=("Helvetica", 9, "bold"), bg="#45475a", fg="#cdd6f4", activebackground="#a6e3a1", padx=6, pady=4)
        self.sw1_btn.pack(side=tk.LEFT, padx=4)
        self.sw1_btn.bind("<ButtonPress-1>", lambda e: self.on_btn_down("SW1", "b\n"))
        self.sw1_btn.bind("<ButtonRelease-1>", lambda e: self.on_btn_up("SW1"))

        self.btn_status_lbl = tk.Label(btn_card, text="SW0: Released | SW1: Released", font=("Helvetica", 9), fg="#bac2de", bg="#1e1e2e")
        self.btn_status_lbl.pack(pady=4)

        # 2.3 TIM0 PWM Oscilloscope Scope
        pwm_card = tk.LabelFrame(
            hw_frame, text=" TIM0 PWM Scope (0xE0009000) ",
            font=("Helvetica", 10, "bold"), fg="#f9e2af", bg="#1e1e2e", padx=12, pady=8
        )
        pwm_card.grid(row=0, column=2, padx=6, sticky="nsew")

        pwm_top_frame = tk.Frame(pwm_card, bg="#1e1e2e")
        pwm_top_frame.pack(fill=tk.X)

        self.pwm_val_lbl = tk.Label(pwm_top_frame, text="50.0%", font=("Helvetica", 16, "bold"), fg="#f9e2af", bg="#1e1e2e")
        self.pwm_val_lbl.pack(side=tk.LEFT, padx=5)

        tk.Button(pwm_top_frame, text="⚡ Cycle [p]", font=("Helvetica", 8, "bold"), bg="#f9e2af", fg="#11111b", command=lambda: self.send_cmd("p\n")).pack(side=tk.RIGHT, padx=3)
        tk.Button(pwm_top_frame, text="📊 Status [s]", font=("Helvetica", 8, "bold"), bg="#cba6f7", fg="#11111b", command=lambda: self.send_cmd("s\n")).pack(side=tk.RIGHT, padx=3)

        self.scope_canvas = tk.Canvas(pwm_card, width=220, height=44, bg="#11111b", highlightthickness=1, highlightbackground="#45475a")
        self.scope_canvas.pack(pady=4)
        self.draw_pwm_waveform(50.0)

        # 2.4 Advanced Peripherals & Bus Protocols Test Panel
        proto_card = tk.LabelFrame(
            self.root, text=" Advanced Peripherals & Bus Protocols (Hardware Emulation) ",
            font=("Helvetica", 10, "bold"), fg="#f5c2e7", bg="#1e1e2e", padx=12, pady=6
        )
        proto_card.pack(fill=tk.X, padx=15, pady=4)

        proto_btn_frame = tk.Frame(proto_card, bg="#1e1e2e")
        proto_btn_frame.pack(fill=tk.X)

        tk.Button(proto_btn_frame, text="📡 BSPI0 [x]", font=("Helvetica", 8, "bold"), bg="#89b4fa", fg="#11111b", padx=6, command=lambda: self.send_cmd("x\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="⚡ I2C0 [i]", font=("Helvetica", 8, "bold"), bg="#f9e2af", fg="#11111b", padx=6, command=lambda: self.send_cmd("i\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="🚗 CAN [c]", font=("Helvetica", 8, "bold"), bg="#a6e3a1", fg="#11111b", padx=6, command=lambda: self.send_cmd("c\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="📟 LIN [l]", font=("Helvetica", 8, "bold"), bg="#94e2d5", fg="#11111b", padx=6, command=lambda: self.send_cmd("l\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="🔌 RS-485 [r]", font=("Helvetica", 8, "bold"), bg="#fab387", fg="#11111b", padx=6, command=lambda: self.send_cmd("r\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="💻 USB0 [u]", font=("Helvetica", 8, "bold"), bg="#cba6f7", fg="#11111b", padx=6, command=lambda: self.send_cmd("u\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="💾 FatFs [f]", font=("Helvetica", 8, "bold"), bg="#f38ba8", fg="#11111b", padx=6, command=lambda: self.send_cmd("f\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="⚡ Run All Tests", font=("Helvetica", 8, "bold"), bg="#cdd6f4", fg="#11111b", padx=8, command=self.run_all_protocol_tests).pack(side=tk.RIGHT, padx=4)

        # Status Badges
        badge_frame = tk.Frame(proto_card, bg="#1e1e2e")
        badge_frame.pack(fill=tk.X, pady=6)

        self.proto_badges = {}
        for proto in ["BSPI0", "I2C0", "CAN", "LIN", "RS485", "USB", "FatFs"]:
            b = tk.Label(badge_frame, text=f"{proto}: Ready", font=("Helvetica", 8, "bold"), bg="#313244", fg="#a6adc8", padx=8, pady=3, relief=tk.RIDGE)
            b.pack(side=tk.LEFT, padx=4)
            self.proto_badges[proto] = b

        # 3. UART0 Terminal Console
        console_frame = tk.LabelFrame(
            self.root, text=" UART0 Serial Console (115200 8N1 @ 0xC0004000) ",
            font=("Helvetica", 10, "bold"), fg="#cdd6f4", bg="#11111b", padx=15, pady=6
        )
        console_frame.pack(fill=tk.BOTH, expand=True, padx=15, pady=6)

        self.terminal = scrolledtext.ScrolledText(
            console_frame, bg="#11111b", fg="#a6e3a1", insertbackground="#cdd6f4",
            font=("Courier", 10), state=tk.NORMAL
        )
        self.terminal.pack(fill=tk.BOTH, expand=True, pady=4)

        # Entry Bar
        cmd_bar = tk.Frame(console_frame, bg="#11111b")
        cmd_bar.pack(fill=tk.X, pady=3)

        tk.Label(cmd_bar, text="Command:", font=("Helvetica", 9, "bold"), fg="#cdd6f4", bg="#11111b").pack(side=tk.LEFT, padx=4)
        self.cmd_entry = tk.Entry(cmd_bar, font=("Courier", 10), bg="#1e1e2e", fg="#cdd6f4", insertbackground="#cdd6f4")
        self.cmd_entry.pack(side=tk.LEFT, fill=tk.X, expand=True, padx=5)
        self.cmd_entry.bind("<Return>", lambda e: self.submit_cmd())

        tk.Button(cmd_bar, text="Send", font=("Helvetica", 9, "bold"), bg="#89b4fa", fg="#11111b", command=self.submit_cmd).pack(side=tk.RIGHT, padx=4)
        tk.Button(cmd_bar, text="Clear", font=("Helvetica", 9), bg="#45475a", fg="#cdd6f4", command=self.clear_terminal).pack(side=tk.RIGHT, padx=4)

    def draw_pwm_waveform(self, duty):
        self.scope_canvas.delete("all")
        w, h = 220, 44
        y_low = h - 8
        y_high = 8

        # Draw grid
        for x in range(0, w, 22):
            self.scope_canvas.create_line(x, 0, x, h, fill="#1e1e2e", dash=(1, 3))
        self.scope_canvas.create_line(0, h//2, w, h//2, fill="#1e1e2e", dash=(1, 3))

        # 3 cycles of PWM
        pts = []
        cycle_w = w / 3.0
        hi_w = cycle_w * (duty / 100.0)

        for c in range(3):
            x_start = c * cycle_w
            pts.extend([x_start, y_low, x_start, y_high, x_start + hi_w, y_high, x_start + hi_w, y_low, x_start + cycle_w, y_low])

        self.scope_canvas.create_line(pts, fill="#f9e2af", width=2)

    def on_btn_down(self, btn_name, cmd_to_send):
        if btn_name == "SW0":
            self.sw0_btn.configure(bg="#f9e2af", fg="#11111b")
        else:
            self.sw1_btn.configure(bg="#f9e2af", fg="#11111b")
        self.btn_status_lbl.configure(text=f"{btn_name}: PRESSED (Level 0)")
        self.send_cmd(cmd_to_send)

    def on_btn_up(self, btn_name):
        if btn_name == "SW0":
            self.sw0_btn.configure(bg="#45475a", fg="#cdd6f4")
        else:
            self.sw1_btn.configure(bg="#45475a", fg="#cdd6f4")
        self.btn_status_lbl.configure(text=f"{btn_name}: RELEASED (Level 1)")

    def submit_cmd(self):
        cmd = self.cmd_entry.get().strip()
        if cmd:
            self.send_cmd(cmd + "\n")
            self.cmd_entry.delete(0, tk.END)

    def send_cmd(self, cmd_str):
        if self.backend.get() == "qemu" and self.proc and self.proc.stdin:
            try:
                self.proc.stdin.write(cmd_str)
                self.proc.stdin.flush()
            except Exception as e:
                self.append_terminal(f"\n[ERR] QEMU write error: {e}\n")
        elif self.backend.get() == "renode" and self.renode_socket:
            try:
                self.renode_socket.sendall(cmd_str.encode("utf-8"))
            except Exception as e:
                self.append_terminal(f"\n[ERR] Renode socket error: {e}\n")

    def run_all_protocol_tests(self):
        tests = ["x\n", "i\n", "c\n", "l\n", "r\n", "u\n", "f\n"]
        def worker():
            for t in tests:
                self.send_cmd(t)
                time.sleep(0.18)
        threading.Thread(target=worker, daemon=True).start()

    def start_backend(self):
        self.stop_backend()
        self.running = True

        if self.backend.get() == "qemu":
            self.append_terminal(">>> Launching QEMU 11.1.3 (Machine: str710-eval)...\n")
            cmd = [
                QEMU_BIN,
                "-M", "str710-eval",
                "-kernel", ELF_PATH,
                "-nographic"
            ]
            try:
                self.proc = subprocess.Popen(
                    cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1
                )
                threading.Thread(target=self.reader_thread, daemon=True).start()
            except Exception as e:
                self.append_terminal(f"[ERROR] Failed to start QEMU: {e}\n")
        else:
            self.append_terminal(">>> Launching Renode v1.17.0 (Platform: str710_demo.resc)...\n")
            port = 12380
            cmd = [
                RENODE_BIN,
                "--disable-gui", "--plain", "--port", str(port)
            ]
            try:
                self.proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
                threading.Thread(target=self.renode_loader_thread, args=(port,), daemon=True).start()
            except Exception as e:
                self.append_terminal(f"[ERROR] Failed to start Renode: {e}\n")

    def renode_loader_thread(self, port):
        time.sleep(1.2)
        s = None
        for _ in range(25):
            try:
                s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                s.connect(("127.0.0.1", port))
                break
            except Exception:
                time.sleep(0.3)
        if not s:
            self.append_terminal("[ERROR] Could not connect to Renode Telnet monitor.\n")
            return

        self.renode_socket = s
        try:
            s.sendall(f"s @{RESC_PATH}\n".encode("utf-8"))
            time.sleep(0.5)
            s.sendall("start\n".encode("utf-8"))
            self.append_terminal("[RENODE] Platform script loaded and simulation started!\n")
            threading.Thread(target=self.renode_reader_thread, daemon=True).start()
        except Exception as e:
            self.append_terminal(f"[ERROR] Renode setup failed: {e}\n")

    def renode_reader_thread(self):
        while self.running and self.renode_socket:
            try:
                data = self.renode_socket.recv(4096)
                if not data:
                    break
                text = data.decode("utf-8", errors="ignore")
                self.append_terminal(text)
                self.parse_telemetry(text)
            except Exception:
                break

    def reader_thread(self):
        while self.running and self.proc and self.proc.stdout:
            line = self.proc.stdout.readline()
            if not line:
                break
            self.append_terminal(line)
            self.parse_telemetry(line)

    def parse_telemetry(self, text):
        # LEDs
        if "[LED] RED LED:" in text:
            self.led_red = "ON" in text
            fill = "#f38ba8" if self.led_red else "#313244"
            self.led_canvas.itemconfig(self.c_red, fill=fill)
        if "[LED] GREEN LED:" in text:
            self.led_green = "ON" in text
            fill = "#a6e3a1" if self.led_green else "#313244"
            self.led_canvas.itemconfig(self.c_green, fill=fill)
        if "[LED] BLUE LED:" in text:
            self.led_blue = "ON" in text
            fill = "#89b4fa" if self.led_blue else "#313244"
            self.led_canvas.itemconfig(self.c_blue, fill=fill)

        # PWM Duty Cycle
        m = re.search(r"Duty Cycle updated: (\d+)%", text)
        if m:
            self.current_duty = float(m.group(1))
            self.pwm_val_lbl.configure(text=f"{self.current_duty:.1f}%")
            self.draw_pwm_waveform(self.current_duty)

        # Protocol Badges
        if "[BSPI0] All Tests Completed: PASS" in text:
            self.proto_badges["BSPI0"].configure(text="BSPI0: PASS", bg="#a6e3a1", fg="#11111b")
        if "[I2C0] Sensor Identification: PASS" in text:
            self.proto_badges["I2C0"].configure(text="I2C0: PASS", bg="#a6e3a1", fg="#11111b")
        if "[CAN] Loopback & Object Delivery: PASS" in text:
            self.proto_badges["CAN"].configure(text="CAN: PASS", bg="#a6e3a1", fg="#11111b")
        if "[LIN] Bus Timing & Frame Syntax: PASS" in text:
            self.proto_badges["LIN"].configure(text="LIN: PASS", bg="#94e2d5", fg="#11111b")
        if "[RS-485] Half-Duplex Driver Handshake: PASS" in text:
            self.proto_badges["RS485"].configure(text="RS485: PASS", bg="#fab387", fg="#11111b")
        if "[USB0] Enumeration & BDT Setup: PASS" in text:
            self.proto_badges["USB"].configure(text="USB: PASS", bg="#cba6f7", fg="#11111b")
        if "[FatFs] Volume Mount & Validation: PASS" in text:
            self.proto_badges["FatFs"].configure(text="FatFs: PASS", bg="#f38ba8", fg="#11111b")

    def append_terminal(self, text):
        def _insert():
            self.terminal.insert(tk.END, text)
            self.terminal.see(tk.END)
        self.root.after(0, _insert)

    def clear_terminal(self):
        self.terminal.delete(1.0, tk.END)

    def switch_backend(self):
        self.start_backend()

    def capture_snapshot(self):
        out_path = os.path.join(DEMO_DIR, "dashboard_str710.png")
        try:
            cmd = ["import", "-window", "root", out_path]
            subprocess.run(cmd, timeout=3)
            self.append_terminal(f"\n[INFO] Snapshot saved to {out_path}\n")
        except Exception:
            try:
                subprocess.run(["scrot", out_path], timeout=3)
                self.append_terminal(f"\n[INFO] Snapshot saved to {out_path} via scrot\n")
            except Exception as e:
                self.append_terminal(f"\n[WARN] Could not capture screenshot: {e}\n")

    def stop_backend(self):
        self.running = False
        if self.proc:
            try:
                self.proc.terminate()
                self.proc.wait(timeout=1.0)
            except Exception:
                self.proc.kill()
            self.proc = None
        if self.renode_socket:
            try:
                self.renode_socket.close()
            except Exception:
                pass
            self.renode_socket = None

    def on_close(self):
        self.stop_backend()
        self.root.destroy()

def main():
    root = tk.Tk()
    app = STR710Dashboard(root)
    root.protocol("WM_DELETE_WINDOW", app.on_close)
    root.mainloop()

if __name__ == "__main__":
    main()
