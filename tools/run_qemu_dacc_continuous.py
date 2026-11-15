#!/usr/bin/env python3
"""
Launcher for ATSAME70 Continuous DACC Generator on QEMU.
Starts QEMU and sends '~' command to activate live analog streaming.
"""
import os
import sys
import time
import subprocess
import signal

QEMU_BIN = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/simulators/qemu/build/qemu-system-arm"
KERNEL_ELF = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf"

def main():
    if not os.path.exists(QEMU_BIN):
        print(f"Error: QEMU binary not found at {QEMU_BIN}", file=sys.stderr)
        sys.exit(1)
    if not os.path.exists(KERNEL_ELF):
        print(f"Error: Kernel ELF not found at {KERNEL_ELF}", file=sys.stderr)
        sys.exit(1)

    cmd = [
        QEMU_BIN,
        "-M", "sam-e70-xplained",
        "-kernel", KERNEL_ELF,
        "-nographic"
    ]

    print(">>> [Runner] Launching Microchip ATSAME70 on QEMU 11.1.3...")
    proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    # Wait for ATSAME70 boot and banner
    time.sleep(1.0)
    print(">>> [Runner] Activating Continuous DACC Mode ('~')...")
    proc.stdin.write("~\n")
    proc.stdin.flush()
    print(">>> [Runner] ATSAME70 is now continuously streaming analog signals to /tmp/qemu_dac_out.")

    def handle_sig(sig, frame):
        print("\n>>> [Runner] Terminating QEMU...")
        proc.terminate()
        try:
            proc.wait(timeout=2.0)
        except Exception:
            proc.kill()
        sys.exit(0)

    signal.signal(signal.SIGINT, handle_sig)
    signal.signal(signal.SIGTERM, handle_sig)

    # Keep running while QEMU lives
    try:
        while proc.poll() is None:
            time.sleep(1.0)
    except KeyboardInterrupt:
        handle_sig(None, None)

if __name__ == "__main__":
    main()
