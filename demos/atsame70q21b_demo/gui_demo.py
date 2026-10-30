#!/usr/bin/env python3
"""
Interactive Virtual Hardware GUI Dashboard for Microchip ATSAME70Q21B Simulation
Supports Dual-Engine (QEMU 11.1.3 & Renode v1.17.0), Real-Time Oscilloscope Waveform,
Virtual LED (PA5), Physical Button SW0 (PA11), PWM0 Channel 0 Telemetry,
and Live UART0 Serial Console.

Copyright (c) 2026 Francisco Betancourt
"""

import tkinter as tk
from tkinter import ttk, scrolledtext
import subprocess
import threading
import time
import os
import socket
import re

class ATSAME70Dashboard:
    def __init__(self, root):
        self.root = root
        self.root.title("Microchip ATSAME70Q21B - Hardware Simulation Dashboard (QEMU 11.1.3 / Renode v1.17.0)")
        self.root.geometry("1080x840")
        self.root.configure(bg="#181825")

        self.backend = tk.StringVar(value="qemu")
        self.proc = None
        self.renode_socket = None
        self.running = False

        self.led_state = False
        self.current_duty = 25.0

        self.setup_ui()
        self.start_backend()

    def setup_ui(self):
        style = ttk.Style()
        style.theme_use("clam")

        # 1. Top Title Header
        title_frame = tk.Frame(self.root, bg="#11111b", pady=10, padx=20)
        title_frame.pack(fill=tk.X)

        title_lbl = tk.Label(
            title_frame,
            text="Microchip ATSAME70Q21B (ARM Cortex-M7 @ 300MHz)",
            font=("Helvetica", 16, "bold"),
            fg="#cdd6f4",
            bg="#11111b"
        )
        title_lbl.pack(side=tk.LEFT)

        # Simulator Backend Selector in Header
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
        hw_frame = tk.Frame(self.root, bg="#181825", padx=15, pady=8)
        hw_frame.pack(fill=tk.X)

        # 2.1 User LED (PA5) Card
        led_card = tk.LabelFrame(
            hw_frame, text=" User LED (PA5) ",
            font=("Helvetica", 10, "bold"), fg="#89b4fa", bg="#1e1e2e", padx=12, pady=10
        )
        led_card.grid(row=0, column=0, padx=6, sticky="nsew")

        led_canvas_frame = tk.Frame(led_card, bg="#1e1e2e")
        led_canvas_frame.pack(pady=4)

        self.led_canvas = tk.Canvas(led_canvas_frame, width=44, height=44, bg="#1e1e2e", highlightthickness=0)
        self.led_canvas.pack()
        self.led_circle = self.led_canvas.create_oval(4, 4, 40, 40, fill="#313244", outline="#45475a", width=2)

        self.led_status_lbl = tk.Label(led_card, text="LED OFF (Level 1)", font=("Helvetica", 9, "bold"), fg="#f38ba8", bg="#1e1e2e")
        self.led_status_lbl.pack(pady=3)

        tk.Button(
            led_card, text="Toggle LED ('t')", bg="#89b4fa", fg="#11111b", font=("Helvetica", 8, "bold"),
            command=lambda: self.send_uart("t\n")
        ).pack(pady=2)

        # 2.2 User Push-Button (SW0 / PA11) Card
        btn_card = tk.LabelFrame(
            hw_frame, text=" User Button (SW0 / PA11) ",
            font=("Helvetica", 10, "bold"), fg="#a6e3a1", bg="#1e1e2e", padx=12, pady=10
        )
        btn_card.grid(row=0, column=1, padx=6, sticky="nsew")

        self.sw0_btn = tk.Button(
            btn_card, text="🔘 PRESS SW0 (PA11)\n[Advances PWM +25%]", font=("Helvetica", 9, "bold"),
            bg="#313244", fg="#cdd6f4", activebackground="#a6e3a1", activeforeground="#11111b",
            relief=tk.RAISED, bd=3, width=20, height=2,
            command=lambda: self.send_uart("b\n")
        )
        self.sw0_btn.pack(pady=4)

        tk.Label(btn_card, text="Active Low with Internal Pull-Up", font=("Helvetica", 8), fg="#6c7086", bg="#1e1e2e").pack()

        # 2.3 PWM0 Channel 0 Virtual Oscilloscope Card
        pwm_card = tk.LabelFrame(
            hw_frame, text=" PWM0 Channel 0 (PWM Scope) ",
            font=("Helvetica", 10, "bold"), fg="#fab387", bg="#1e1e2e", padx=12, pady=8
        )
        pwm_card.grid(row=0, column=2, padx=6, sticky="nsew")

        duty_header = tk.Frame(pwm_card, bg="#1e1e2e")
        duty_header.pack(fill=tk.X)
        self.pwm_lbl = tk.Label(duty_header, text="Duty: 25.0%", font=("Monospace", 10, "bold"), fg="#fab387", bg="#1e1e2e")
        self.pwm_lbl.pack(side=tk.LEFT)

        pwm_ctrl_frame = tk.Frame(duty_header, bg="#1e1e2e")
        pwm_ctrl_frame.pack(side=tk.RIGHT)
        tk.Button(pwm_ctrl_frame, text="+25% (+)", font=("Helvetica", 8, "bold"), bg="#f9e2af", fg="#11111b", command=lambda: self.send_uart("+\n")).pack(side=tk.LEFT, padx=2)
        tk.Button(pwm_ctrl_frame, text="-25% (-)", font=("Helvetica", 8, "bold"), bg="#fab387", fg="#11111b", command=lambda: self.send_uart("-\n")).pack(side=tk.LEFT, padx=2)

        self.scope_canvas = tk.Canvas(pwm_card, width=240, height=54, bg="#11111b", highlightthickness=1, highlightbackground="#313244")
        self.scope_canvas.pack(pady=4)
        self.draw_pwm_waveform(25.0)

        
        # 2.4 Advanced Peripherals & Protocol Test Panel
        proto_card = tk.LabelFrame(
            self.root, text=" Advanced Peripherals & Bus Protocols (Hardware Emulation) ",
            font=("Helvetica", 10, "bold"), fg="#f5c2e7", bg="#1e1e2e", padx=12, pady=8
        )
        proto_card.pack(fill=tk.X, padx=15, pady=4)

        proto_btn_frame = tk.Frame(proto_card, bg="#1e1e2e")
        proto_btn_frame.pack(fill=tk.X)

        tk.Button(proto_btn_frame, text="📡 SPI [x]", font=("Helvetica", 8, "bold"), bg="#89b4fa", fg="#11111b", padx=6, command=lambda: self.send_uart("x\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="⚡ TWIHS [i]", font=("Helvetica", 8, "bold"), bg="#f9e2af", fg="#11111b", padx=6, command=lambda: self.send_uart("i\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="🚗 MCAN [c]", font=("Helvetica", 8, "bold"), bg="#a6e3a1", fg="#11111b", padx=6, command=lambda: self.send_uart("c\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="📟 LIN [l]", font=("Helvetica", 8, "bold"), bg="#94e2d5", fg="#11111b", padx=6, command=lambda: self.send_uart("l\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="🔌 RS-485 [r]", font=("Helvetica", 8, "bold"), bg="#fab387", fg="#11111b", padx=6, command=lambda: self.send_uart("r\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="💻 USBHS [u]", font=("Helvetica", 8, "bold"), bg="#cba6f7", fg="#11111b", padx=6, command=lambda: self.send_uart("u\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="💾 FatFs [f]", font=("Helvetica", 8, "bold"), bg="#f38ba8", fg="#11111b", padx=6, command=lambda: self.send_uart("f\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="⚡ Run All Tests", font=("Helvetica", 8, "bold"), bg="#cdd6f4", fg="#11111b", padx=8, command=self.run_all_protocol_tests).pack(side=tk.RIGHT, padx=4)

        # Status Badges
        badge_frame = tk.Frame(proto_card, bg="#1e1e2e")
        badge_frame.pack(fill=tk.X, pady=6)

        self.proto_badges = {}
        for proto in ["SPI", "TWIHS", "MCAN", "LIN", "RS485", "USBHS", "FatFs"]:
            b = tk.Label(badge_frame, text=f"{proto}: Ready", font=("Helvetica", 8, "bold"), bg="#313244", fg="#a6adc8", padx=8, pady=3, relief=tk.RIDGE)
            b.pack(side=tk.LEFT, padx=4)
            self.proto_badges[proto] = b

        # 3. Interactive UART Serial Console
        term_frame = tk.LabelFrame(
            self.root, text=" Interactive UART0 / USART1 Serial Console (115200 8N1) ",
            font=("Helvetica", 10, "bold"), fg="#f9e2af", bg="#1e1e2e", padx=12, pady=10
        )
        term_frame.pack(fill=tk.BOTH, expand=True, padx=15, pady=10)

        self.term_text = scrolledtext.ScrolledText(
            term_frame, bg="#11111b", fg="#a6adc8", font=("Consolas", 10),
            insertbackground="#cdd6f4", relief=tk.FLAT
        )
        self.term_text.pack(fill=tk.BOTH, expand=True, pady=4)

        self.term_text.tag_config("banner", foreground="#89b4fa", font=("Consolas", 10, "bold"))
        self.term_text.tag_config("prompt", foreground="#a6e3a1", font=("Consolas", 10, "bold"))
        self.term_text.tag_config("telemetry", foreground="#fab387")
        self.term_text.tag_config("led_on", foreground="#a6e3a1", font=("Consolas", 10, "bold"))
        self.term_text.tag_config("led_off", foreground="#f38ba8")

        # Command entry bar
        cmd_bar = tk.Frame(term_frame, bg="#1e1e2e")
        cmd_bar.pack(fill=tk.X, pady=4)

        tk.Label(cmd_bar, text="Send Command:", font=("Helvetica", 9, "bold"), fg="#cdd6f4", bg="#1e1e2e").pack(side=tk.LEFT, padx=4)
        self.cmd_entry = tk.Entry(cmd_bar, bg="#11111b", fg="#cdd6f4", font=("Consolas", 10), insertbackground="#cdd6f4")
        self.cmd_entry.pack(side=tk.LEFT, fill=tk.X, expand=True, padx=4)
        self.cmd_entry.bind("<Return>", lambda e: self.send_entry_cmd())

        send_btn = tk.Button(cmd_bar, text="Send", font=("Helvetica", 9, "bold"), bg="#89b4fa", fg="#11111b", command=self.send_entry_cmd)
        send_btn.pack(side=tk.LEFT, padx=4)

        # 4. Status Bar
        self.status_bar = tk.Label(
            self.root, text="Engine: QEMU 11.1.3 | Target: ATSAME70Q21B | Status: Initializing...",
            font=("Helvetica", 9), fg="#6c7086", bg="#11111b", anchor=tk.W, padx=15, pady=4
        )
        self.status_bar.pack(fill=tk.X, side=tk.BOTTOM)

    def draw_pwm_waveform(self, duty_pct):
        self.scope_canvas.delete("all")
        self.scope_canvas.create_line(0, 10, 240, 10, fill="#181825", dash=(2, 2))
        self.scope_canvas.create_line(0, 44, 240, 44, fill="#181825", dash=(2, 2))

        period_width = 80
        high_width = int(period_width * (duty_pct / 100.0))
        y_high = 12
        y_low = 42

        points = []
        for i in range(3):
            x_start = i * period_width
            points.extend([x_start, y_low, x_start, y_high, x_start + high_width, y_high, x_start + high_width, y_low, x_start + period_width, y_low])

        self.scope_canvas.create_line(points, fill="#fab387", width=2)
        self.pwm_lbl.config(text=f"Duty: {duty_pct:.1f}%")

    def update_led_ui(self, on):
        self.led_state = on
        if on:
            self.led_canvas.itemconfig(self.led_circle, fill="#a6e3a1", outline="#a6e3a1")
            self.led_status_lbl.config(text="LED ON (Active Low)", fg="#a6e3a1")
        else:
            self.led_canvas.itemconfig(self.led_circle, fill="#313244", outline="#45475a")
            self.led_status_lbl.config(text="LED OFF (Level 1)", fg="#f38ba8")

    def send_entry_cmd(self):
        text = self.cmd_entry.get().strip()
        if text:
            self.send_uart(text + "\n")
            self.cmd_entry.delete(0, tk.END)

    def switch_backend(self):
        self.stop_backend()
        self.start_backend()

    def start_backend(self):
        self.running = True
        backend_type = self.backend.get()
        if backend_type == "qemu":
            self.status_bar.config(text="Engine: QEMU 11.1.3 | Target: ATSAME70Q21B | Status: Running")
            thread = threading.Thread(target=self.run_qemu, daemon=True)
            thread.start()
        else:
            self.status_bar.config(text="Engine: Renode v1.17.0 | Target: ATSAME70Q21B | Status: Connecting...")
            thread = threading.Thread(target=self.run_renode, daemon=True)
            thread.start()

    def run_qemu(self):
        qemu_bin = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/simulators/qemu/build/qemu-system-arm"
        kernel_elf = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf"

        cmd = [qemu_bin, "-M", "sam-e70-xplained", "-kernel", kernel_elf, "-nographic"]
        self.proc = subprocess.Popen(
            cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, bufsize=1
        )

        def reader():
            while self.running and self.proc and self.proc.poll() is None:
                line = self.proc.stdout.readline()
                if line:
                    self.parse_line(line)
        t = threading.Thread(target=reader, daemon=True)
        t.start()

    def run_renode(self):
        port = 12368
        resc = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/atsame70q21b_demo.resc"
        cmd = [
            "/home/fbetancourt/Applications/renode/renode",
            "--disable-gui", "--plain", "--port", str(port),
            "-e", f"s @{resc}; emulation CreateServerUartSocket 12369 sysbus.uart0; start"
        ]
        self.proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

        time.sleep(2.0)
        try:
            self.renode_socket = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            self.renode_socket.connect(("127.0.0.1", 12369))
            self.status_bar.config(text="Engine: Renode v1.17.0 | Target: ATSAME70Q21B | Connected to UART Socket 12369")
            while self.running:
                data = self.renode_socket.recv(1024).decode("utf-8", errors="ignore")
                if data:
                    self.parse_line(data)
        except Exception as e:
            self.append_terminal(f"\n[Renode Bridge Error] {e}\n", "telemetry")

    def parse_line(self, text):
        
        # Parse Protocol Verification Results
        if "[SPI0] All Tests Completed: PASS" in text:
            self.root.after(0, lambda: self.proto_badges["SPI"].config(text="SPI: PASS", bg="#a6e3a1", fg="#11111b"))
        if "[TWIHS0] Sensor Identification: PASS" in text:
            self.root.after(0, lambda: self.proto_badges["TWIHS"].config(text="TWIHS: PASS", bg="#a6e3a1", fg="#11111b"))
        if "[MCAN0] Loopback & FIFO0 Reception: PASS" in text:
            self.root.after(0, lambda: self.proto_badges["MCAN"].config(text="MCAN: PASS", bg="#a6e3a1", fg="#11111b"))
        if "[LIN] Hardware Frame Transmission: PASS" in text:
            self.root.after(0, lambda: self.proto_badges["LIN"].config(text="LIN: PASS", bg="#a6e3a1", fg="#11111b"))
        if "[RS-485] Hardware Auto-Direction Control: PASS" in text:
            self.root.after(0, lambda: self.proto_badges["RS485"].config(text="RS-485: PASS", bg="#a6e3a1", fg="#11111b"))
        if "[USBHS] High-Speed Enumeration: PASS" in text:
            self.root.after(0, lambda: self.proto_badges["USBHS"].config(text="USBHS: PASS", bg="#a6e3a1", fg="#11111b"))
        if "[FatFs] Volume Mount & Validation: PASS" in text:
            self.root.after(0, lambda: self.proto_badges["FatFs"].config(text="FatFs: PASS", bg="#a6e3a1", fg="#11111b"))

        if "User LED (Pin 5)" in text:
            if "ON" in text:
                self.root.after(0, lambda: self.update_led_ui(True))
            elif "OFF" in text:
                self.root.after(0, lambda: self.update_led_ui(False))

        m = re.search(r"Duty:\s*([\d\.]+)%", text)
        if not m:
            m = re.search(r"Duty Cycle.*?(\d+)%", text)
        if m:
            self.current_duty = float(m.group(1))
            self.root.after(0, lambda: self.draw_pwm_waveform(self.current_duty))

        tag = "telemetry" if ">>>" in text or "Telemetry" in text else "normal"
        if "ATSAME70" in text:
            tag = "banner"
        self.root.after(0, lambda: self.append_terminal(text, tag))

    def append_terminal(self, text, tag="normal"):
        self.term_text.insert(tk.END, text, tag)
        self.term_text.see(tk.END)

    def send_uart(self, text):
        if self.backend.get() == "qemu" and self.proc and self.proc.stdin:
            try:
                self.proc.stdin.write(text)
                self.proc.stdin.flush()
            except Exception:
                pass
        elif self.backend.get() == "renode" and self.renode_socket:
            try:
                self.renode_socket.sendall(text.encode("utf-8"))
            except Exception:
                pass

    
    def run_all_protocol_tests(self):
        def _runner():
            for p in self.proto_badges.values():
                self.root.after(0, lambda b=p: b.config(text=b.cget("text").split(":")[0] + ": Running...", bg="#fab387", fg="#11111b"))
            for c in ["x", "i", "c", "l", "r", "u", "f"]:
                self.send_uart(c + "\n")
                time.sleep(0.2)
        threading.Thread(target=_runner, daemon=True).start()

    def capture_snapshot(self):
        out_png = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/dashboard_atsame70.png"
        os.system(f"gnome-screenshot -f {out_png}")
        self.status_bar.config(text=f"Snapshot saved: {out_png}")

    def stop_backend(self):
        self.running = False
        if self.renode_socket:
            try:
                self.renode_socket.close()
            except Exception:
                pass
            self.renode_socket = None
        if self.proc:
            try:
                self.proc.kill()
            except Exception:
                pass
            self.proc = None

    def on_closing(self):
        self.stop_backend()
        self.root.destroy()

if __name__ == "__main__":
    root = tk.Tk()
    app = ATSAME70Dashboard(root)
    root.protocol("WM_DELETE_WINDOW", app.on_closing)
    root.mainloop()
