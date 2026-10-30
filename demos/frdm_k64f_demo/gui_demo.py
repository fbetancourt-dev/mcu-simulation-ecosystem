#!/usr/bin/env python3
"""
Interactive Virtual Hardware GUI Dashboard for NXP FRDM-K64F Simulation
Supports Dual-Engine (QEMU 11.1.3 & Renode v1.17), Real-Time Oscilloscope Waveform,
Additive RGB LED Blending (PTB22, PTB21, PTE26), Tactile Push-Buttons (SW2 & SW3),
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

class FRDMK64FDashboard:
    def __init__(self, root):
        self.root = root
        self.root.title("NXP FRDM-K64F - Hardware Simulation Dashboard")
        self.root.geometry("1080x840")
        self.root.configure(bg="#181825")

        self.backend = tk.StringVar(value="qemu")
        self.proc = None
        self.renode_socket = None
        self.running = False

        self.red_state = False
        self.blue_state = False
        self.green_state = False
        self.current_duty = 50.0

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
            text="NXP Freedom FRDM-K64F (ARM Cortex-M4F @ 120MHz)",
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
            backend_frame, text="Renode v1.17", variable=self.backend, value="renode",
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

        # 2.1 RGB LED Card with Additive Blending
        led_card = tk.LabelFrame(
            hw_frame, text=" RGB LED (PTB22 / PTE26 / PTB21) ",
            font=("Helvetica", 10, "bold"), fg="#89b4fa", bg="#1e1e2e", padx=12, pady=10
        )
        led_card.grid(row=0, column=0, padx=6, sticky="nsew")

        led_canvas_frame = tk.Frame(led_card, bg="#1e1e2e")
        led_canvas_frame.pack(pady=4)

        # Red Indicator
        self.red_canvas = tk.Canvas(led_canvas_frame, width=44, height=44, bg="#1e1e2e", highlightthickness=0)
        self.red_canvas.grid(row=0, column=0, padx=3)
        self.red_circle = self.red_canvas.create_oval(4, 4, 40, 40, fill="#313244", outline="#f38ba8", width=2)
        tk.Label(led_canvas_frame, text="RED\nPTB22", font=("Helvetica", 8, "bold"), fg="#f38ba8", bg="#1e1e2e").grid(row=1, column=0)

        # Green Indicator
        self.green_canvas = tk.Canvas(led_canvas_frame, width=44, height=44, bg="#1e1e2e", highlightthickness=0)
        self.green_canvas.grid(row=0, column=1, padx=3)
        self.green_circle = self.green_canvas.create_oval(4, 4, 40, 40, fill="#313244", outline="#a6e3a1", width=2)
        tk.Label(led_canvas_frame, text="GREEN\nPTE26", font=("Helvetica", 8, "bold"), fg="#a6e3a1", bg="#1e1e2e").grid(row=1, column=1)

        # Blue Indicator
        self.blue_canvas = tk.Canvas(led_canvas_frame, width=44, height=44, bg="#1e1e2e", highlightthickness=0)
        self.blue_canvas.grid(row=0, column=2, padx=3)
        self.blue_circle = self.blue_canvas.create_oval(4, 4, 40, 40, fill="#313244", outline="#89b4fa", width=2)
        tk.Label(led_canvas_frame, text="BLUE\nPTB21", font=("Helvetica", 8, "bold"), fg="#89b4fa", bg="#1e1e2e").grid(row=1, column=2)

        # Blended Result Indicator
        self.blend_canvas = tk.Canvas(led_canvas_frame, width=44, height=44, bg="#1e1e2e", highlightthickness=0)
        self.blend_canvas.grid(row=0, column=3, padx=6)
        self.blend_circle = self.blend_canvas.create_oval(4, 4, 40, 40, fill="#11111b", outline="#cdd6f4", width=2)
        tk.Label(led_canvas_frame, text="BLENDED\nCOLOR", font=("Helvetica", 8, "bold"), fg="#cdd6f4", bg="#1e1e2e").grid(row=1, column=3)

        btn_led_frame = tk.Frame(led_card, bg="#1e1e2e")
        btn_led_frame.pack(pady=6)
        tk.Button(btn_led_frame, text="R [1]", font=("Helvetica", 8, "bold"), bg="#f38ba8", fg="#11111b", command=lambda: self.send_cmd("1\n")).pack(side=tk.LEFT, padx=2)
        tk.Button(btn_led_frame, text="G [2]", font=("Helvetica", 8, "bold"), bg="#a6e3a1", fg="#11111b", command=lambda: self.send_cmd("2\n")).pack(side=tk.LEFT, padx=2)
        tk.Button(btn_led_frame, text="B [3]", font=("Helvetica", 8, "bold"), bg="#89b4fa", fg="#11111b", command=lambda: self.send_cmd("3\n")).pack(side=tk.LEFT, padx=2)

        # 2.2 Tactile Push Buttons Card
        btn_card = tk.LabelFrame(
            hw_frame, text=" Tactile Push Buttons ",
            font=("Helvetica", 10, "bold"), fg="#a6e3a1", bg="#1e1e2e", padx=12, pady=10
        )
        btn_card.grid(row=0, column=1, padx=6, sticky="nsew")

        self.sw2_btn = tk.Button(
            btn_card, text="🔘 PRESS SW2 (PTC6)", font=("Helvetica", 9, "bold"),
            bg="#a6e3a1", fg="#11111b", activebackground="#94e2d5",
            padx=12, pady=6, relief=tk.RAISED, cursor="hand2"
        )
        self.sw2_btn.pack(pady=3, fill=tk.X)
        self.sw2_btn.bind("<ButtonPress-1>", lambda e: self.on_btn_down("SW2", "b\n"))
        self.sw2_btn.bind("<ButtonRelease-1>", lambda e: self.on_btn_up("SW2"))

        self.sw3_btn = tk.Button(
            btn_card, text="🔘 PRESS SW3 (PTA4/NMI)", font=("Helvetica", 9, "bold"),
            bg="#fab387", fg="#11111b", activebackground="#f9e2af",
            padx=12, pady=6, relief=tk.RAISED, cursor="hand2"
        )
        self.sw3_btn.pack(pady=3, fill=tk.X)
        self.sw3_btn.bind("<ButtonPress-1>", lambda e: self.on_btn_down("SW3", "b\n"))
        self.sw3_btn.bind("<ButtonRelease-1>", lambda e: self.on_btn_up("SW3"))

        self.btn_status_lbl = tk.Label(btn_card, text="SW2: Released | SW3: Released", font=("Helvetica", 9), fg="#bac2de", bg="#1e1e2e")
        self.btn_status_lbl.pack(pady=4)

        # 2.3 FlexTimer FTM0 Oscilloscope & Gauge Card
        pwm_card = tk.LabelFrame(
            hw_frame, text=" FlexTimer FTM0 PWM (0x40038000) ",
            font=("Helvetica", 10, "bold"), fg="#f9e2af", bg="#1e1e2e", padx=12, pady=10
        )
        pwm_card.grid(row=0, column=2, padx=6, sticky="nsew")

        pwm_top_frame = tk.Frame(pwm_card, bg="#1e1e2e")
        pwm_top_frame.pack(fill=tk.X)

        self.pwm_val_lbl = tk.Label(pwm_top_frame, text="50.0%", font=("Helvetica", 18, "bold"), fg="#f9e2af", bg="#1e1e2e")
        self.pwm_val_lbl.pack(side=tk.LEFT, padx=5)

        tk.Button(pwm_top_frame, text="⚡ Cycle [p]", font=("Helvetica", 8, "bold"), bg="#f9e2af", fg="#11111b", command=lambda: self.send_cmd("p\n")).pack(side=tk.RIGHT, padx=3)
        tk.Button(pwm_top_frame, text="📊 Status [s]", font=("Helvetica", 8, "bold"), bg="#cba6f7", fg="#11111b", command=lambda: self.send_cmd("s\n")).pack(side=tk.RIGHT, padx=3)

        # Mini PWM Oscilloscope Canvas
        self.scope_canvas = tk.Canvas(pwm_card, width=220, height=48, bg="#11111b", highlightthickness=1, highlightbackground="#45475a")
        self.scope_canvas.pack(pady=5)
        self.draw_pwm_waveform(50.0)

        
        # 2.4 Advanced Peripherals & Protocol Test Panel
        proto_card = tk.LabelFrame(
            self.root, text=" Advanced Peripherals & Bus Protocols (Hardware Emulation) ",
            font=("Helvetica", 10, "bold"), fg="#f5c2e7", bg="#1e1e2e", padx=12, pady=8
        )
        proto_card.pack(fill=tk.X, padx=15, pady=4)

        proto_btn_frame = tk.Frame(proto_card, bg="#1e1e2e")
        proto_btn_frame.pack(fill=tk.X)

        tk.Button(proto_btn_frame, text="📡 SPI [x]", font=("Helvetica", 8, "bold"), bg="#89b4fa", fg="#11111b", padx=6, command=lambda: self.send_cmd("x\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="⚡ I2C [i]", font=("Helvetica", 8, "bold"), bg="#f9e2af", fg="#11111b", padx=6, command=lambda: self.send_cmd("i\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="🚗 CAN [c]", font=("Helvetica", 8, "bold"), bg="#a6e3a1", fg="#11111b", padx=6, command=lambda: self.send_cmd("c\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="📟 LIN [l]", font=("Helvetica", 8, "bold"), bg="#94e2d5", fg="#11111b", padx=6, command=lambda: self.send_cmd("l\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="🔌 RS-485 [r]", font=("Helvetica", 8, "bold"), bg="#fab387", fg="#11111b", padx=6, command=lambda: self.send_cmd("r\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="💻 USB [u]", font=("Helvetica", 8, "bold"), bg="#cba6f7", fg="#11111b", padx=6, command=lambda: self.send_cmd("u\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="💾 FatFs [f]", font=("Helvetica", 8, "bold"), bg="#f38ba8", fg="#11111b", padx=6, command=lambda: self.send_cmd("f\n")).pack(side=tk.LEFT, padx=3)
        tk.Button(proto_btn_frame, text="⚡ Run All Tests", font=("Helvetica", 8, "bold"), bg="#cdd6f4", fg="#11111b", padx=8, command=self.run_all_protocol_tests).pack(side=tk.RIGHT, padx=4)

        # Status Badges
        badge_frame = tk.Frame(proto_card, bg="#1e1e2e")
        badge_frame.pack(fill=tk.X, pady=6)

        self.proto_badges = {}
        for proto in ["SPI", "I2C", "CAN", "LIN", "RS485", "USB", "FatFs"]:
            b = tk.Label(badge_frame, text=f"{proto}: Ready", font=("Helvetica", 8, "bold"), bg="#313244", fg="#a6adc8", padx=8, pady=3, relief=tk.RIDGE)
            b.pack(side=tk.LEFT, padx=4)
            self.proto_badges[proto] = b

        # 3. UART0 Terminal Console
        console_frame = tk.LabelFrame(
            self.root, text=" UART0 Serial Console (115200 8N1) ",
            font=("Helvetica", 10, "bold"), fg="#cdd6f4", bg="#11111b", padx=15, pady=8
        )
        console_frame.pack(fill=tk.BOTH, expand=True, padx=15, pady=6)

        self.terminal = scrolledtext.ScrolledText(
            console_frame, bg="#11111b", fg="#a6e3a1", insertbackground="#cdd6f4",
            font=("Courier", 10), state=tk.NORMAL
        )
        self.terminal.pack(fill=tk.BOTH, expand=True, pady=4)

        # Entry Bar
        entry_frame = tk.Frame(console_frame, bg="#11111b")
        entry_frame.pack(fill=tk.X, pady=4)

        tk.Label(entry_frame, text="TX >", font=("Courier", 11, "bold"), fg="#89b4fa", bg="#11111b").pack(side=tk.LEFT, padx=4)

        self.cmd_entry = tk.Entry(entry_frame, font=("Courier", 11), bg="#1e1e2e", fg="#cdd6f4", insertbackground="#cdd6f4")
        self.cmd_entry.pack(side=tk.LEFT, fill=tk.X, expand=True, padx=4)
        self.cmd_entry.bind("<Return>", lambda event: self.send_entry())

        tk.Button(entry_frame, text="Send", font=("Helvetica", 9, "bold"), bg="#89b4fa", fg="#11111b", command=self.send_entry).pack(side=tk.LEFT, padx=4)
        tk.Button(entry_frame, text="Clear", font=("Helvetica", 9), bg="#45475a", fg="#cdd6f4", command=self.clear_terminal).pack(side=tk.LEFT, padx=4)

        # 4. Status Bar
        self.status_bar = tk.Label(
            self.root, text="Engine: QEMU 11.1.3 | Target: NXP FRDM-K64F | Status: Ready",
            font=("Helvetica", 9), fg="#a6adc8", bg="#11111b", anchor="w", padx=15, pady=4
        )
        self.status_bar.pack(side=tk.BOTTOM, fill=tk.X)

    def draw_pwm_waveform(self, duty_pct):
        self.scope_canvas.delete("all")
        w, h = 220, 48
        # Draw background grid
        for x in range(0, w, 22):
            self.scope_canvas.create_line(x, 0, x, h, fill="#181825")
        for y in range(0, h, 12):
            self.scope_canvas.create_line(0, y, w, y, fill="#181825")

        # Draw 3 periods of square wave
        high_y = 10
        low_y = 38
        period_w = 70.0
        high_w = (duty_pct / 100.0) * period_w

        pts = []
        cur_x = 5.0
        for _ in range(3):
            pts.extend([cur_x, low_y, cur_x, high_y])
            cur_x += high_w
            pts.extend([cur_x, high_y, cur_x, low_y])
            cur_x += (period_w - high_w)
            pts.extend([cur_x, low_y])

        self.scope_canvas.create_line(pts, fill="#f9e2af", width=2)
        self.scope_canvas.create_text(w - 35, 12, text=f"{duty_pct:.0f}%", fill="#f9e2af", font=("Helvetica", 8, "bold"))

    def update_led_color(self):
        # Update individual circles
        self.red_canvas.itemconfig(self.red_circle, fill="#f38ba8" if self.red_state else "#313244")
        self.green_canvas.itemconfig(self.green_circle, fill="#a6e3a1" if self.green_state else "#313244")
        self.blue_canvas.itemconfig(self.blue_circle, fill="#89b4fa" if self.blue_state else "#313244")

        # Compute additive blended RGB
        r = 255 if self.red_state else 25
        g = 255 if self.green_state else 25
        b = 255 if self.blue_state else 25
        blend_hex = f"#{r:02x}{g:02x}{b:02x}"
        self.blend_canvas.itemconfig(self.blend_circle, fill=blend_hex)

    def on_btn_down(self, btn_name, cmd):
        self.btn_status_lbl.config(text=f"{btn_name}: PRESSED (Level 0)", fg="#f38ba8")
        self.send_cmd(cmd)

    def on_btn_up(self, btn_name):
        self.btn_status_lbl.config(text="SW2: Released | SW3: Released", fg="#bac2de")

    def switch_backend(self):
        engine = self.backend.get()
        self.terminal.insert(tk.END, f"\n>>> [SYSTEM] Switching simulation engine to {engine.upper()}...\n")
        self.stop_current_backend()
        if engine == "qemu":
            self.start_qemu()
            self.status_bar.config(text="Engine: QEMU 11.1.3 | Target: NXP FRDM-K64F | Active")
        else:
            self.start_renode()
            self.status_bar.config(text="Engine: Renode v1.17 | Target: NXP FRDM-K64F | Active")

    def start_backend(self):
        if self.backend.get() == "qemu":
            self.start_qemu()
        else:
            self.start_renode()

    def start_qemu(self):
        qemu_bin = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/simulators/qemu/build/qemu-system-arm"
        kernel_elf = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf"

        cmd = [
            qemu_bin,
            "-M", "frdm-k64f",
            "-kernel", kernel_elf,
            "-nographic"
        ]

        try:
            self.proc = subprocess.Popen(
                cmd,
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                bufsize=1
            )
            self.running = True
            threading.Thread(target=self.read_qemu_stdout, daemon=True).start()
        except Exception as e:
            self.terminal.insert(tk.END, f"Failed to start QEMU: {e}\n")

    def start_renode(self):
        port = 12365
        cmd = [
            "/home/fbetancourt/Applications/renode/renode",
            "--disable-gui", "--plain", "--port", str(port)
        ]
        try:
            self.proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            self.running = True

            def connect_renode():
                for _ in range(25):
                    time.sleep(0.3)
                    try:
                        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                        s.connect(("127.0.0.1", port))
                        self.renode_socket = s
                        break
                    except Exception:
                        pass
                if self.renode_socket:
                    time.sleep(0.4)
                    self.renode_socket.recv(4096)
                    self.renode_send("s @demos/frdm_k64f_demo/frdm_k64f_demo.resc\nstart\n")
                    self.terminal.insert(tk.END, ">>> [RENODE] Platform loaded and CPU started successfully.\n")

            threading.Thread(target=connect_renode, daemon=True).start()
            threading.Thread(target=self.read_qemu_stdout, daemon=True).start()
        except Exception as e:
            self.terminal.insert(tk.END, f"Failed to start Renode: {e}\n")

    def renode_send(self, cmd_str):
        if self.renode_socket:
            try:
                self.renode_socket.sendall(cmd_str.encode("utf-8"))
            except Exception:
                pass

    def stop_current_backend(self):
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

    def read_qemu_stdout(self):
        while self.running and self.proc and self.proc.poll() is None:
            line = self.proc.stdout.readline()
            if line:
                self.root.after(0, self.process_output_line, line)

    def process_output_line(self, line):
        self.terminal.insert(tk.END, line)
        self.terminal.see(tk.END)

        # Parse RED LED Telemetry
        if "RED LED (PTB22) ->" in line:
            self.red_state = "ON" in line
            self.update_led_color()

        # Parse GREEN LED Telemetry
        if "GREEN LED (PTE26) ->" in line:
            self.green_state = "ON" in line
            self.update_led_color()

        # Parse BLUE LED Telemetry
        if "BLUE LED (PTB21) ->" in line:
            self.blue_state = "ON" in line
            self.update_led_color()

        # Parse FTM0 PWM Telemetry
        m_pwm = re.search(r"PWM Duty Cycle (?:->|updated ->) (\d+)%", line)
        if m_pwm:
            duty = float(m_pwm.group(1))
            self.current_duty = duty
            self.pwm_val_lbl.config(text=f"{duty:.1f}%")
            self.draw_pwm_waveform(duty)
        # Parse Protocol Verification Results
        if "[SPI0] All Tests Completed: PASS" in line:
            self.proto_badges["SPI"].config(text="SPI: PASS", bg="#a6e3a1", fg="#11111b")
        if "[I2C0] FXOS8700CQ Identification: PASS" in line:
            self.proto_badges["I2C"].config(text="I2C: PASS", bg="#a6e3a1", fg="#11111b")
        if "[FlexCAN0] Loopback & ISR Delivery: PASS" in line:
            self.proto_badges["CAN"].config(text="CAN: PASS", bg="#a6e3a1", fg="#11111b")
        if "[LIN] Bus Timing & Frame Syntax: PASS" in line:
            self.proto_badges["LIN"].config(text="LIN: PASS", bg="#a6e3a1", fg="#11111b")
        if "[RS-485] Half-Duplex Driver Handshake: PASS" in line:
            self.proto_badges["RS485"].config(text="RS-485: PASS", bg="#a6e3a1", fg="#11111b")
        if "[USB0] Enumeration & BDT Setup: PASS" in line:
            self.proto_badges["USB"].config(text="USB: PASS", bg="#a6e3a1", fg="#11111b")
        if "[FatFs] Volume Mount & Validation: PASS" in line:
            self.proto_badges["FatFs"].config(text="FatFs: PASS", bg="#a6e3a1", fg="#11111b")


    def send_cmd(self, cmd_text):
        if self.backend.get() == "qemu" and self.proc and self.proc.stdin:
            try:
                self.proc.stdin.write(cmd_text)
                self.proc.stdin.flush()
            except Exception as e:
                self.terminal.insert(tk.END, f"Error sending to QEMU: {e}\n")
        elif self.backend.get() == "renode" and self.renode_socket:
            # Map command character to Renode sysbus.uart0
            ch = cmd_text.strip()
            if len(ch) == 1:
                self.renode_send(f"sysbus.uart0 WriteChar 0x{ord(ch):02X}\n")

    def send_entry(self):
        cmd = self.cmd_entry.get().strip()
        if cmd:
            self.send_cmd(cmd + "\n")
            self.cmd_entry.delete(0, tk.END)

    def clear_terminal(self):
        self.terminal.delete('1.0', tk.END)

    
    def run_all_protocol_tests(self):
        def _runner():
            for p in self.proto_badges.values():
                p.config(text=p.cget("text").split(":")[0] + ": Running...", bg="#fab387", fg="#11111b")
            for c in ["x", "i", "c", "l", "r", "u", "f", "s"]:
                self.send_cmd(c + "\n")
                time.sleep(0.2)
        threading.Thread(target=_runner, daemon=True).start()

    def capture_snapshot(self):
        dest_png = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/dashboard_frdm_k64f.png"
        artifact_png = "/home/fbetancourt/.gemini/antigravity/brain/0b538069-6a00-428c-b8d6-106fee0512c7/dashboard_frdm_k64f.png"
        try:
            env = os.environ.copy()
            env["DISPLAY"] = ":0"
            subprocess.run(["gnome-screenshot", "-f", dest_png], env=env)
            if os.path.exists(dest_png) and os.path.getsize(dest_png) > 0:
                subprocess.run(["convert", dest_png, "-resize", "1280x", "-quality", "85", dest_png])
                import shutil
                shutil.copyfile(dest_png, artifact_png)
                self.status_bar.config(text=f"📸 Snapshot saved successfully ({os.path.getsize(dest_png)} bytes)")
        except Exception as e:
            self.status_bar.config(text=f"Snapshot error: {e}")

    def on_closing(self):
        self.stop_current_backend()
        self.root.destroy()

def main():
    root = tk.Tk()
    app = FRDMK64FDashboard(root)
    root.protocol("WM_DELETE_WINDOW", app.on_closing)
    root.mainloop()

if __name__ == "__main__":
    main()
