#!/usr/bin/env python3
"""
Interactive Virtual Hardware GUI Dashboard for NXP FRDM-K64F Simulation
Real-time UART Serial Console, Virtual RGB LED (PTB22, PTB21, PTE26),
Physical Buttons SW2 & SW3, and FlexTimer FTM0 PWM Telemetry for QEMU & Renode.

Copyright (c) 2026 Francisco Betancourt
"""

import tkinter as tk
from tkinter import ttk, scrolledtext
import subprocess
import threading
import time
import os
import re

class FRDMK64FDashboard:
    def __init__(self, root):
        self.root = root
        self.root.title("NXP FRDM-K64F - Hardware Simulation Dashboard")
        self.root.geometry("920x720")
        self.root.configure(bg="#1e1e2e")

        self.proc = None
        self.running = False

        self.red_state = False
        self.blue_state = False
        self.green_state = False
        self.current_duty = 50.0

        self.setup_ui()
        self.start_qemu()

    def setup_ui(self):
        style = ttk.Style()
        style.theme_use("clam")

        # Top Title Header
        title_frame = tk.Frame(self.root, bg="#181825", pady=10)
        title_frame.pack(fill=tk.X)

        title_lbl = tk.Label(
            title_frame,
            text="NXP Freedom FRDM-K64F (Cortex-M4F @ 120MHz)",
            font=("Helvetica", 16, "bold"),
            fg="#cdd6f4",
            bg="#181825"
        )
        title_lbl.pack()

        subtitle_lbl = tk.Label(
            title_frame,
            text="Interactive Virtual Hardware Testbench • QEMU 11.1.3 & Renode Multi-Emulator",
            font=("Helvetica", 10),
            fg="#a6adc8",
            bg="#181825"
        )
        subtitle_lbl.pack()

        # Middle Dashboard Frame (Hardware Peripherals)
        hw_frame = tk.Frame(self.root, bg="#1e1e2e", padx=15, pady=10)
        hw_frame.pack(fill=tk.X)

        # 1. RGB LED Indicator Card
        led_card = tk.LabelFrame(
            hw_frame, text=" RGB LED (PTB22, PTE26, PTB21) ",
            font=("Helvetica", 11, "bold"), fg="#89b4fa", bg="#313244", padx=10, pady=10
        )
        led_card.grid(row=0, column=0, padx=6, sticky="nsew")

        led_canvas_frame = tk.Frame(led_card, bg="#313244")
        led_canvas_frame.pack(pady=5)

        # Red circle
        self.red_canvas = tk.Canvas(led_canvas_frame, width=50, height=50, bg="#313244", highlightthickness=0)
        self.red_canvas.grid(row=0, column=0, padx=4)
        self.red_circle = self.red_canvas.create_oval(5, 5, 45, 45, fill="#45475a", outline="#f38ba8", width=2)
        tk.Label(led_canvas_frame, text="RED\nPTB22", font=("Helvetica", 8, "bold"), fg="#f38ba8", bg="#313244").grid(row=1, column=0)

        # Green circle
        self.green_canvas = tk.Canvas(led_canvas_frame, width=50, height=50, bg="#313244", highlightthickness=0)
        self.green_canvas.grid(row=0, column=1, padx=4)
        self.green_circle = self.green_canvas.create_oval(5, 5, 45, 45, fill="#45475a", outline="#a6e3a1", width=2)
        tk.Label(led_canvas_frame, text="GREEN\nPTE26", font=("Helvetica", 8, "bold"), fg="#a6e3a1", bg="#313244").grid(row=1, column=1)

        # Blue circle
        self.blue_canvas = tk.Canvas(led_canvas_frame, width=50, height=50, bg="#313244", highlightthickness=0)
        self.blue_canvas.grid(row=0, column=2, padx=4)
        self.blue_circle = self.blue_canvas.create_oval(5, 5, 45, 45, fill="#45475a", outline="#89b4fa", width=2)
        tk.Label(led_canvas_frame, text="BLUE\nPTB21", font=("Helvetica", 8, "bold"), fg="#89b4fa", bg="#313244").grid(row=1, column=2)

        # Quick LED toggle buttons
        btn_led_frame = tk.Frame(led_card, bg="#313244")
        btn_led_frame.pack(pady=6)
        tk.Button(btn_led_frame, text="Toggle R", font=("Helvetica", 8, "bold"), bg="#f38ba8", fg="#11111b", command=lambda: self.send_cmd("1\n")).pack(side=tk.LEFT, padx=2)
        tk.Button(btn_led_frame, text="Toggle G", font=("Helvetica", 8, "bold"), bg="#a6e3a1", fg="#11111b", command=lambda: self.send_cmd("2\n")).pack(side=tk.LEFT, padx=2)
        tk.Button(btn_led_frame, text="Toggle B", font=("Helvetica", 8, "bold"), bg="#89b4fa", fg="#11111b", command=lambda: self.send_cmd("3\n")).pack(side=tk.LEFT, padx=2)

        # 2. Push Buttons Card
        btn_card = tk.LabelFrame(
            hw_frame, text=" Push Buttons (SW2 & SW3) ",
            font=("Helvetica", 11, "bold"), fg="#a6e3a1", bg="#313244", padx=10, pady=10
        )
        btn_card.grid(row=0, column=1, padx=6, sticky="nsew")

        self.sw2_btn = tk.Button(
            btn_card, text="🔘 PRESS SW2 (PTC6)", font=("Helvetica", 9, "bold"),
            bg="#a6e3a1", fg="#11111b", activebackground="#94e2d5",
            padx=10, pady=6, relief=tk.RAISED, cursor="hand2",
            command=lambda: self.send_cmd("b\n")
        )
        self.sw2_btn.pack(pady=4, fill=tk.X)

        self.sw3_btn = tk.Button(
            btn_card, text="🔘 PRESS SW3 (PTA4/NMI)", font=("Helvetica", 9, "bold"),
            bg="#fab387", fg="#11111b", activebackground="#f9e2af",
            padx=10, pady=6, relief=tk.RAISED, cursor="hand2",
            command=lambda: self.send_cmd("b\n")
        )
        self.sw3_btn.pack(pady=4, fill=tk.X)

        self.btn_status_lbl = tk.Label(btn_card, text="SW2: Released | SW3: Released", font=("Helvetica", 9), fg="#bac2de", bg="#313244")
        self.btn_status_lbl.pack(pady=4)

        # 3. FlexTimer FTM0 PWM Gauge Card
        pwm_card = tk.LabelFrame(
            hw_frame, text=" FlexTimer FTM0 PWM ",
            font=("Helvetica", 11, "bold"), fg="#f9e2af", bg="#313244", padx=10, pady=10
        )
        pwm_card.grid(row=0, column=2, padx=6, sticky="nsew")

        self.pwm_val_lbl = tk.Label(pwm_card, text="50.0%", font=("Helvetica", 20, "bold"), fg="#f9e2af", bg="#313244")
        self.pwm_val_lbl.pack(pady=2)

        self.pwm_bar = ttk.Progressbar(pwm_card, orient=tk.HORIZONTAL, length=180, mode='determinate')
        self.pwm_bar.pack(pady=6)
        self.pwm_bar['value'] = 50.0

        pwm_ctrl_frame = tk.Frame(pwm_card, bg="#313244")
        pwm_ctrl_frame.pack(pady=4)
        tk.Button(pwm_ctrl_frame, text="⚡ Cycle PWM [p]", font=("Helvetica", 9, "bold"), bg="#f9e2af", fg="#11111b", command=lambda: self.send_cmd("p\n")).pack(side=tk.LEFT, padx=4)
        tk.Button(pwm_ctrl_frame, text="📊 Status [s]", font=("Helvetica", 9, "bold"), bg="#cba6f7", fg="#11111b", command=lambda: self.send_cmd("s\n")).pack(side=tk.LEFT, padx=4)

        # Lower Terminal & Serial Console
        console_frame = tk.LabelFrame(
            self.root, text=" UART0 Serial Console (115200 8N1) ",
            font=("Helvetica", 11, "bold"), fg="#cdd6f4", bg="#181825", padx=15, pady=10
        )
        console_frame.pack(fill=tk.BOTH, expand=True, padx=20, pady=10)

        self.terminal = scrolledtext.ScrolledText(
            console_frame, bg="#11111b", fg="#a6e3a1", insertbackground="#cdd6f4",
            font=("Courier", 10), state=tk.NORMAL
        )
        self.terminal.pack(fill=tk.BOTH, expand=True, pady=5)

        # Command entry bar
        entry_frame = tk.Frame(console_frame, bg="#181825")
        entry_frame.pack(fill=tk.X, pady=5)

        prompt_lbl = tk.Label(entry_frame, text="Command:", font=("Helvetica", 10, "bold"), fg="#cdd6f4", bg="#181825")
        prompt_lbl.pack(side=tk.LEFT, padx=5)

        self.cmd_entry = tk.Entry(entry_frame, font=("Courier", 11), bg="#313244", fg="#cdd6f4", insertbackground="#cdd6f4")
        self.cmd_entry.pack(side=tk.LEFT, fill=tk.X, expand=True, padx=5)
        self.cmd_entry.bind("<Return>", lambda event: self.send_entry())

        send_btn = tk.Button(entry_frame, text="Send", font=("Helvetica", 10, "bold"), bg="#89b4fa", fg="#11111b", command=self.send_entry)
        send_btn.pack(side=tk.LEFT, padx=5)

        clear_btn = tk.Button(entry_frame, text="Clear", font=("Helvetica", 10), bg="#45475a", fg="#cdd6f4", command=self.clear_terminal)
        clear_btn.pack(side=tk.LEFT, padx=5)

        # Bottom Status Bar
        self.status_bar = tk.Label(
            self.root, text="QEMU 11.1.3 Running | Target: NXP FRDM-K64F | Ready",
            font=("Helvetica", 9), fg="#6c7086", bg="#181825", anchor="w", padx=10, pady=3
        )
        self.status_bar.pack(side=tk.BOTTOM, fill=tk.X)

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
            if "ON" in line:
                self.red_state = True
                self.red_canvas.itemconfig(self.red_circle, fill="#f38ba8")
            else:
                self.red_state = False
                self.red_canvas.itemconfig(self.red_circle, fill="#45475a")

        # Parse GREEN LED Telemetry
        if "GREEN LED (PTE26) ->" in line:
            if "ON" in line:
                self.green_state = True
                self.green_canvas.itemconfig(self.green_circle, fill="#a6e3a1")
            else:
                self.green_state = False
                self.green_canvas.itemconfig(self.green_circle, fill="#45475a")

        # Parse BLUE LED Telemetry
        if "BLUE LED (PTB21) ->" in line:
            if "ON" in line:
                self.blue_state = True
                self.blue_canvas.itemconfig(self.blue_circle, fill="#89b4fa")
            else:
                self.blue_state = False
                self.blue_canvas.itemconfig(self.blue_circle, fill="#45475a")

        # Parse FTM0 PWM Telemetry
        m_pwm = re.search(r"PWM Duty Cycle (?:->|updated ->) (\d+)%", line)
        if m_pwm:
            duty = float(m_pwm.group(1))
            self.current_duty = duty
            self.pwm_bar['value'] = duty
            self.pwm_val_lbl.config(text=f"{duty:.1f}%")

    def send_cmd(self, cmd_text):
        if self.proc and self.proc.stdin:
            try:
                self.proc.stdin.write(cmd_text)
                self.proc.stdin.flush()
            except Exception as e:
                self.terminal.insert(tk.END, f"Error sending command: {e}\n")

    def send_entry(self):
        cmd = self.cmd_entry.get().strip()
        if cmd:
            self.send_cmd(cmd + "\n")
            self.cmd_entry.delete(0, tk.END)

    def clear_terminal(self):
        self.terminal.delete('1.0', tk.END)

    def on_closing(self):
        self.running = False
        if self.proc:
            try:
                self.proc.kill()
            except Exception:
                pass
        self.root.destroy()

def main():
    root = tk.Tk()
    app = FRDMK64FDashboard(root)
    root.protocol("WM_DELETE_WINDOW", app.on_closing)
    root.mainloop()

if __name__ == "__main__":
    main()
