#!/usr/bin/env python3
"""
Interactive Virtual Hardware GUI Dashboard for ATSAME70Q21B Simulation
Real-time UART Serial Console, Virtual LED (PA5), Physical Button SW0 (PA11),
and PWM0 Duty Cycle Telemetry Gauge for QEMU & Renode.
"""

import tkinter as tk
from tkinter import ttk, scrolledtext
import subprocess
import threading
import time
import os
import re

class ATSAME70Dashboard:
    def __init__(self, root):
        self.root = root
        self.root.title("Microchip ATSAME70Q21B - Hardware Simulation Dashboard")
        self.root.geometry("860x650")
        self.root.configure(bg="#1e1e2e")

        self.proc = None
        self.running = False
        self.led_state = False
        self.current_duty = 25.0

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
            text="Microchip ATSAME70Q21B (Cortex-M7 @ 300MHz)",
            font=("Helvetica", 16, "bold"),
            fg="#cdd6f4",
            bg="#181825"
        )
        title_lbl.pack()

        subtitle_lbl = tk.Label(
            title_frame,
            text="Interactive Virtual Hardware Testbench • QEMU & Renode Simulator",
            font=("Helvetica", 10),
            fg="#a6adc8",
            bg="#181825"
        )
        subtitle_lbl.pack()

        # Middle Dashboard Frame (Hardware Peripherals)
        hw_frame = tk.Frame(self.root, bg="#1e1e2e", padx=20, pady=15)
        hw_frame.pack(fill=tk.X)

        # 1. LED Indicator Card
        led_card = tk.LabelFrame(
            hw_frame, text=" User LED (PA5) ",
            font=("Helvetica", 11, "bold"), fg="#89b4fa", bg="#313244", padx=15, pady=15
        )
        led_card.grid(row=0, column=0, padx=10, sticky="nsew")

        self.led_canvas = tk.Canvas(led_card, width=70, height=70, bg="#313244", highlightthickness=0)
        self.led_canvas.pack()
        self.led_circle = self.led_canvas.create_oval(10, 10, 60, 60, fill="#45475a", outline="#6c7086", width=2)
        
        self.led_status_lbl = tk.Label(led_card, text="LED OFF (Level 1)", font=("Helvetica", 10, "bold"), fg="#f38ba8", bg="#313244")
        self.led_status_lbl.pack(pady=5)

        # 2. User Button (SW0 / PA11) Card
        btn_card = tk.LabelFrame(
            hw_frame, text=" User Button (SW0 / PA11) ",
            font=("Helvetica", 11, "bold"), fg="#a6e3a1", bg="#313244", padx=15, pady=15
        )
        btn_card.grid(row=0, column=1, padx=10, sticky="nsew")

        self.sw0_btn = tk.Button(
            btn_card, text="🔘 PRESS SW0", font=("Helvetica", 11, "bold"),
            bg="#a6e3a1", fg="#11111b", activebackground="#94e2d5",
            padx=15, pady=10, relief=tk.RAISED, cursor="hand2"
        )
        self.sw0_btn.pack(pady=5)
        self.sw0_btn.bind("<ButtonPress-1>", self.on_button_press)
        self.sw0_btn.bind("<ButtonRelease-1>", self.on_button_release)

        btn_hint = tk.Label(btn_card, text="Active Low + Pull-Up\nAdvances PWM +25%", font=("Helvetica", 9), fg="#bac2de", bg="#313244")
        btn_hint.pack()

        # 3. PWM0 Channel 0 Gauge Card
        pwm_card = tk.LabelFrame(
            hw_frame, text=" PWM0 Channel 0 (0x40020000) ",
            font=("Helvetica", 11, "bold"), fg="#f9e2af", bg="#313244", padx=15, pady=15
        )
        pwm_card.grid(row=0, column=2, padx=10, sticky="nsew")

        self.pwm_lbl = tk.Label(pwm_card, text="25.0%", font=("Helvetica", 20, "bold"), fg="#f9e2af", bg="#313244")
        self.pwm_lbl.pack()

        self.pwm_progress = ttk.Progressbar(pwm_card, orient="horizontal", length=180, mode="determinate")
        self.pwm_progress.pack(pady=8)
        self.pwm_progress["value"] = 25.0

        self.pwm_detail_lbl = tk.Label(pwm_card, text="CPRD: 1000 | CDTY: 250", font=("Monospace", 9), fg="#cdd6f4", bg="#313244")
        self.pwm_detail_lbl.pack()

        hw_frame.columnconfigure(0, weight=1)
        hw_frame.columnconfigure(1, weight=1)
        hw_frame.columnconfigure(2, weight=1)

        # Quick Command Toolbar
        cmd_frame = tk.Frame(self.root, bg="#1e1e2e", padx=20, pady=5)
        cmd_frame.pack(fill=tk.X)

        tk.Label(cmd_frame, text="Quick UART Commands:", font=("Helvetica", 10, "bold"), fg="#cdd6f4", bg="#1e1e2e").pack(side=tk.LEFT, padx=5)
        
        tk.Button(cmd_frame, text="💡 Toggle LED ('t')", bg="#89b4fa", fg="#11111b", font=("Helvetica", 9, "bold"),
                  command=lambda: self.send_uart("t")).pack(side=tk.LEFT, padx=5)

        tk.Button(cmd_frame, text="➕ Duty Up ('+')", bg="#f9e2af", fg="#11111b", font=("Helvetica", 9, "bold"),
                  command=lambda: self.send_uart("+")).pack(side=tk.LEFT, padx=5)

        tk.Button(cmd_frame, text="➖ Duty Down ('-')", bg="#fab387", fg="#11111b", font=("Helvetica", 9, "bold"),
                  command=lambda: self.send_uart("-")).pack(side=tk.LEFT, padx=5)

        tk.Button(cmd_frame, text="❓ Help ('h')", bg="#cba6f7", fg="#11111b", font=("Helvetica", 9, "bold"),
                  command=lambda: self.send_uart("h")).pack(side=tk.LEFT, padx=5)

        # Bottom Frame: UART Serial Console
        console_frame = tk.LabelFrame(
            self.root, text=" Live Virtual COM Port (UART0 / USART1 @ 115200 8N1) ",
            font=("Helvetica", 11, "bold"), fg="#cdd6f4", bg="#181825", padx=10, pady=5
        )
        console_frame.pack(fill=tk.BOTH, expand=True, padx=20, pady=(5, 10))

        self.console_txt = scrolledtext.ScrolledText(
            console_frame, wrap=tk.WORD, font=("Monospace", 10),
            bg="#11111b", fg="#a6e3a1", insertbackground="#cdd6f4",
            highlightthickness=0, borderwidth=0
        )
        self.console_txt.pack(fill=tk.BOTH, expand=True, pady=(0, 5))

        # Bottom Input Bar
        input_frame = tk.Frame(console_frame, bg="#181825")
        input_frame.pack(fill=tk.X)

        self.input_entry = tk.Entry(
            input_frame, font=("Monospace", 11), bg="#313244", fg="#cdd6f4",
            insertbackground="#cdd6f4", relief=tk.FLAT
        )
        self.input_entry.pack(side=tk.LEFT, fill=tk.X, expand=True, padx=(0, 10))
        self.input_entry.bind("<Return>", self.on_enter_pressed)

        send_btn = tk.Button(
            input_frame, text="Send UART", bg="#b4befe", fg="#11111b",
            font=("Helvetica", 10, "bold"), command=self.on_send_clicked
        )
        send_btn.pack(side=tk.RIGHT)

        self.root.protocol("WM_DELETE_WINDOW", self.on_close)

    def start_qemu(self):
        qemu_bin = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/simulators/qemu/build/qemu-system-arm"
        kernel_elf = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf"

        cmd = [
            qemu_bin,
            "-M", "sam-e70-xplained",
            "-kernel", kernel_elf,
            "-nographic"
        ]

        self.proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            bufsize=1
        )
        self.running = True

        self.reader_thread = threading.Thread(target=self.qemu_stdout_worker, daemon=True)
        self.reader_thread.start()

    def qemu_stdout_worker(self):
        while self.running and self.proc and self.proc.poll() is None:
            line = self.proc.stdout.readline()
            if not line:
                break
            self.root.after(0, self.process_output_line, line)

    def process_output_line(self, line):
        # 1. Check User LED PA5 updates
        if "User LED (Pin 5) ->" in line:
            if "ON" in line:
                self.update_led_ui(True)
            elif "OFF" in line:
                self.update_led_ui(False)

        # 2. Check PWM0 updates
        pwm_match = re.search(r"CPRD=(\d+),\s*CDTY=(\d+)\s*\(Duty:\s*([\d\.]+)%\)", line)
        if pwm_match:
            cprd = int(pwm_match.group(1))
            cdty = int(pwm_match.group(2))
            pct = float(pwm_match.group(3))
            self.update_pwm_ui(cprd, cdty, pct)

        # 3. Append to serial console text
        self.console_txt.insert(tk.END, line)
        self.console_txt.see(tk.END)

    def update_led_ui(self, on):
        self.led_state = on
        if on:
            self.led_canvas.itemconfig(self.led_circle, fill="#a6e3a1", outline="#a6e3a1")
            self.led_status_lbl.config(text="LED ON (Active Low)", fg="#a6e3a1")
        else:
            self.led_canvas.itemconfig(self.led_circle, fill="#45475a", outline="#6c7086")
            self.led_status_lbl.config(text="LED OFF (Level 1)", fg="#f38ba8")

    def update_pwm_ui(self, cprd, cdty, pct):
        self.current_duty = pct
        self.pwm_lbl.config(text=f"{pct:.1f}%")
        self.pwm_progress["value"] = pct
        self.pwm_detail_lbl.config(text=f"CPRD: {cprd} | CDTY: {cdty}")

    def on_button_press(self, event):
        self.sw0_btn.config(bg="#f38ba8", text="🔻 SW0 HELD")
        self.send_uart("b")

    def on_button_release(self, event):
        self.sw0_btn.config(bg="#a6e3a1", text="🔘 PRESS SW0")

    def send_uart(self, text):
        if self.proc and self.proc.stdin and not self.proc.stdin.closed:
            try:
                self.proc.stdin.write(text + "\n")
                self.proc.stdin.flush()
            except Exception as e:
                pass

    def on_enter_pressed(self, event):
        self.on_send_clicked()

    def on_send_clicked(self):
        cmd = self.input_entry.get()
        if cmd:
            self.send_uart(cmd)
            self.input_entry.delete(0, tk.END)

    def on_close(self):
        self.running = False
        if self.proc:
            try:
                self.proc.kill()
            except Exception:
                pass
        self.root.destroy()

if __name__ == "__main__":
    root = tk.Tk()
    app = ATSAME70Dashboard(root)
    root.mainloop()
