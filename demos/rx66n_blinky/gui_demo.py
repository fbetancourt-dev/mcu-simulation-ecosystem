#!/usr/bin/env python3
"""
Interactive Virtual Hardware GUI Dashboard for Renesas Target Board RX66N Simulation
Supports Dual-Engine (QEMU 11.1.3 & Renode v1.17.0), Dual LED Visualizers (P32 & P33),
Live Port 3 Output Register Telemetry, and Execution Monitor.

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

class RX66NDashboard:
    def __init__(self, root):
        self.root = root
        self.root.title("Renesas Target Board RX66N - Hardware Simulation Dashboard (QEMU 11.1.3 / Renode v1.17.0)")
        self.root.geometry("1020x760")
        self.root.configure(bg="#181825")

        self.backend = tk.StringVar(value="qemu")
        self.proc = None
        self.renode_socket = None
        self.running = False

        self.led0_state = False
        self.led1_state = False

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
            text="Renesas Target Board RX66N (RXv3 Core @ 120MHz)",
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

        # 2.1 Dual LEDs Card (LED0 P32 / LED1 P33)
        led_card = tk.LabelFrame(
            hw_frame, text=" Target Board LEDs (PORT3: P32 / P33) ",
            font=("Helvetica", 10, "bold"), fg="#89b4fa", bg="#1e1e2e", padx=12, pady=10
        )
        led_card.grid(row=0, column=0, padx=6, sticky="nsew")

        led_canvas_frame = tk.Frame(led_card, bg="#1e1e2e")
        led_canvas_frame.pack(pady=4)

        # LED0 Indicator
        self.led0_canvas = tk.Canvas(led_canvas_frame, width=54, height=54, bg="#1e1e2e", highlightthickness=0)
        self.led0_canvas.grid(row=0, column=0, padx=8)
        self.led0_circle = self.led0_canvas.create_oval(6, 6, 48, 48, fill="#313244", outline="#45475a", width=2)
        tk.Label(led_canvas_frame, text="LED0 (P32)", font=("Helvetica", 9, "bold"), fg="#a6e3a1", bg="#1e1e2e").grid(row=1, column=0)

        # LED1 Indicator
        self.led1_canvas = tk.Canvas(led_canvas_frame, width=54, height=54, bg="#1e1e2e", highlightthickness=0)
        self.led1_canvas.grid(row=0, column=1, padx=8)
        self.led1_circle = self.led1_canvas.create_oval(6, 6, 48, 48, fill="#313244", outline="#45475a", width=2)
        tk.Label(led_canvas_frame, text="LED1 (P33)", font=("Helvetica", 9, "bold"), fg="#a6e3a1", bg="#1e1e2e").grid(row=1, column=1)

        # 2.2 Memory-Mapped Port 3 Register Telemetry Card
        reg_card = tk.LabelFrame(
            hw_frame, text=" PORT3 Hardware Registers ",
            font=("Helvetica", 10, "bold"), fg="#a6e3a1", bg="#1e1e2e", padx=12, pady=10
        )
        reg_card.grid(row=0, column=1, padx=6, sticky="nsew")

        self.reg_lbl = tk.Label(
            reg_card, text="PDR  (0x0008C003) = 0x0C (Output)\nPODR (0x0008C023) = 0x04 (P32 ON)",
            font=("Monospace", 10, "bold"), fg="#cdd6f4", bg="#1e1e2e", justify=tk.LEFT
        )
        self.reg_lbl.pack(pady=8)

        # 2.3 MCU Specs Card
        spec_card = tk.LabelFrame(
            hw_frame, text=" MCU Architecture Details ",
            font=("Helvetica", 10, "bold"), fg="#fab387", bg="#1e1e2e", padx=12, pady=10
        )
        spec_card.grid(row=0, column=2, padx=6, sticky="nsew")

        spec_text = "Target:  RTK5RX66N0C00000BJ\nCore:    Renesas RXv3 (32-bit)\nClock:   120 MHz ICLK\nFlash:   2048 KB @ 0xFFE00000\nSRAM:    512 KB @ 0x00000000"
        tk.Label(spec_card, text=spec_text, font=("Monospace", 9), fg="#fab387", bg="#1e1e2e", justify=tk.LEFT).pack(pady=4)

        # 3. Interactive Telemetry Console
        term_frame = tk.LabelFrame(
            self.root, text=" Live Execution & Register Telemetry Console ",
            font=("Helvetica", 10, "bold"), fg="#f9e2af", bg="#1e1e2e", padx=12, pady=10
        )
        term_frame.pack(fill=tk.BOTH, expand=True, padx=15, pady=10)

        self.term_text = scrolledtext.ScrolledText(
            term_frame, bg="#11111b", fg="#a6adc8", font=("Consolas", 10),
            insertbackground="#cdd6f4", relief=tk.FLAT
        )
        self.term_text.pack(fill=tk.BOTH, expand=True, pady=4)

        self.term_text.tag_config("banner", foreground="#89b4fa", font=("Consolas", 10, "bold"))
        self.term_text.tag_config("telemetry", foreground="#a6e3a1")
        self.term_text.tag_config("led_on", foreground="#a6e3a1", font=("Consolas", 10, "bold"))
        self.term_text.tag_config("led_off", foreground="#f38ba8")

        # 4. Status Bar
        self.status_bar = tk.Label(
            self.root, text="Engine: QEMU 11.1.3 | Target: Target Board RX66N | Status: Initializing...",
            font=("Helvetica", 9), fg="#6c7086", bg="#11111b", anchor=tk.W, padx=15, pady=4
        )
        self.status_bar.pack(fill=tk.X, side=tk.BOTTOM)

    def update_leds(self):
        self.led0_canvas.itemconfig(self.led0_circle, fill="#a6e3a1" if self.led0_state else "#313244")
        self.led1_canvas.itemconfig(self.led1_circle, fill="#a6e3a1" if self.led1_state else "#313244")

    def switch_backend(self):
        self.stop_backend()
        self.start_backend()

    def start_backend(self):
        self.running = True
        backend_type = self.backend.get()
        if backend_type == "qemu":
            self.status_bar.config(text="Engine: QEMU 11.1.3 | Target: Target Board RX66N | Status: Running")
            thread = threading.Thread(target=self.run_qemu, daemon=True)
            thread.start()
        else:
            self.status_bar.config(text="Engine: Renode v1.17.0 | Target: Target Board RX66N | Status: Running...")
            thread = threading.Thread(target=self.run_renode, daemon=True)
            thread.start()

    def run_qemu(self):
        qemu_bin = "qemu-system-rx"
        kernel_bin = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/rx66n_blinky/build/rx66n_blinky.bin"

        cmd = [qemu_bin, "-M", "target-board-rx66n", "-bios", kernel_bin, "-nographic"]
        self.proc = subprocess.Popen(
            cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1
        )

        while self.running and self.proc and self.proc.poll() is None:
            line = self.proc.stdout.readline()
            if line:
                self.parse_line(line)

    def run_renode(self):
        port = 12395
        resc = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/rx66n_blinky/rx66n_blinky.resc"
        renode_bin = "/home/fbetancourt/Applications/renode/src/renode/renode"
        cmd = [
            renode_bin,
            "--disable-gui", "--plain", "--port", str(port),
            "-e", f"s @{resc}; start"
        ]
        self.proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

        while self.running and self.proc and self.proc.poll() is None:
            line = self.proc.stdout.readline()
            if line:
                self.parse_line(line)

    def parse_line(self, text):
        if "LED0" in text:
            if "ON" in text:
                self.led0_state = True
            elif "OFF" in text:
                self.led0_state = False
            self.root.after(0, self.update_leds)

        if "LED1" in text:
            if "ON" in text:
                self.led1_state = True
            elif "OFF" in text:
                self.led1_state = False
            self.root.after(0, self.update_leds)

        m = re.search(r"Port3 Output:\s*(0x[0-9A-Fa-f]+)", text)
        if m:
            val_str = m.group(1)
            self.root.after(0, lambda: self.reg_lbl.config(
                text=f"PDR  (0x0008C003) = 0x0C (Output)\nPODR (0x0008C023) = {val_str}"
            ))

        tag = "telemetry" if "[RX66N GPIO]" in text or "[PORT3]" in text else "normal"
        self.root.after(0, lambda: self.append_terminal(text, tag))

    def append_terminal(self, text, tag="normal"):
        self.term_text.insert(tk.END, text, tag)
        self.term_text.see(tk.END)

    def capture_snapshot(self):
        out_png = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/rx66n_blinky/dashboard_rx66n.png"
        os.system(f"gnome-screenshot -f {out_png}")
        self.status_bar.config(text=f"Snapshot saved: {out_png}")

    def stop_backend(self):
        self.running = False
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
    app = RX66NDashboard(root)
    root.protocol("WM_DELETE_WINDOW", app.on_closing)
    root.mainloop()
