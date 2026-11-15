#!/usr/bin/env python3
"""
Real-Time Terminal Oscilloscope & Voltage Meter for QEMU Analog Signals.
Reads /tmp/qemu_dac_out and displays live voltage levels, register codes,
and visual analog waveforms in Ubuntu.

Copyright (c) 2026 Francisco Betancourt
"""

import os
import sys
import time

FIFO_PATH = "/tmp/qemu_dac_out"
BAR_WIDTH = 40

def render_sample(line: str):
    # Format: CH0:2048,1.650V
    line = line.strip()
    if not line or ":" not in line or "," not in line:
        return
    try:
        ch_raw, volt_str = line.split(",")
        ch, raw = ch_raw.split(":")
        raw = int(raw)
        volts = float(volt_str.rstrip("V"))
        fraction = max(0.0, min(1.0, volts / 3.3))
        bar_len = int(fraction * BAR_WIDTH)
        bar = "█" * bar_len + "░" * (BAR_WIDTH - bar_len)
        print(f"[{ch}] {volts:5.3f}V |{bar}| (raw=0x{raw:03X} / {raw:4d})", flush=True)
    except Exception:
        pass

def main():
    print("=======================================================")
    print("   QEMU Analog Output Monitor & Oscilloscope (Ubuntu)  ")
    print(f"   Listening on FIFO: {FIFO_PATH}                      ")
    print("=======================================================")

    if not os.path.exists(FIFO_PATH):
        print(f"Waiting for QEMU to create {FIFO_PATH}...")
        while not os.path.exists(FIFO_PATH):
            time.sleep(0.2)

    fd = os.open(FIFO_PATH, os.O_RDONLY | os.O_NONBLOCK)
    print("Connected to QEMU DAC stream! Ready for analog events.\n")

    buf = ""
    try:
        while True:
            try:
                chunk = os.read(fd, 1024)
                if chunk:
                    buf += chunk.decode("utf-8", errors="ignore")
                    while "\n" in buf:
                        line, buf = buf.split("\n", 1)
                        render_sample(line)
                else:
                    time.sleep(0.01)
            except BlockingIOError:
                time.sleep(0.01)
    except KeyboardInterrupt:
        print("\nOscilloscope closed.")
    finally:
        os.close(fd)

if __name__ == "__main__":
    main()
