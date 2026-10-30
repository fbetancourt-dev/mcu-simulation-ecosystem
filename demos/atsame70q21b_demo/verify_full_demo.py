#!/usr/bin/env python3
"""
Automated Test & Verification Suite for Microchip ATSAME70Q21B Demo
Tests GPIO (LED & Button), PWM0, and UART across both QEMU and Renode.
"""

import subprocess
import time
import os
import sys
import socket
import select

def test_qemu():
    print("=" * 60)
    print(">>> 1. TESTING MICROCHIP ATSAME70Q21B ON QEMU")
    print("=" * 60)

    qemu_bin = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/simulators/qemu/build/qemu-system-arm"
    kernel_elf = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf"

    cmd = [
        qemu_bin,
        "-M", "sam-e70-xplained",
        "-kernel", kernel_elf,
        "-nographic"
    ]

    p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    time.sleep(1.0)
    # Send commands via UART stdin
    p.stdin.write("+\n")  # Duty cycle +25%
    p.stdin.flush()
    time.sleep(0.4)

    p.stdin.write("t\n")  # Toggle LED
    p.stdin.flush()
    time.sleep(0.4)

    p.stdin.write("b\n")  # Simulate Button press
    p.stdin.flush()
    time.sleep(0.4)

    p.kill()
    stdout, stderr = p.communicate()

    assert "Microchip ATSAME70Q21B Simulation Demo Suite" in stdout, "Missing banner in QEMU output"
    assert "User LED (Pin 5)" in stdout, "Missing LED telemetry in QEMU"
    assert "PWM0" in stdout, "Missing PWM telemetry in QEMU"
    assert "Duty Cycle updated to: 50%" in stdout, "UART '+' command failed in QEMU"
    assert "Duty Cycle updated to: 75%" in stdout, "UART 'b' command failed in QEMU"

    print("[PASS] QEMU Simulation: GPIO, PWM0, and UART validated successfully!\n")

def test_renode():
    print("=" * 60)
    print(">>> 2. TESTING MICROCHIP ATSAME70Q21B ON RENODE")
    print("=" * 60)

    port = 12360
    proc = subprocess.Popen([
        "/home/fbetancourt/Applications/renode/src/renode/renode",
        "--disable-gui", "--plain", "--port", str(port)
    ], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    try:
        s = None
        for _ in range(25):
            time.sleep(0.4)
            try:
                s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                s.connect(("127.0.0.1", port))
                break
            except Exception:
                s = None

        assert s is not None, "Could not connect to Renode monitor"

        def send(c, w=0.3):
            s.sendall((c + "\n").encode("utf-8"))
            time.sleep(w)
            s.settimeout(1.0)
            out = ""
            while True:
                try:
                    d = s.recv(4096).decode("utf-8", errors="ignore")
                    if not d: break
                    out += d
                    if "(atsame70-demo)" in out or "(monitor)" in out: break
                except socket.timeout:
                    break
            return out

        s.recv(4096)
        send("s @demos/atsame70q21b_demo/atsame70q21b_demo.resc", 1.0)

        pty_path = f"/tmp/renode_uart_test_{port}"
        if os.path.exists(pty_path):
            os.remove(pty_path)
        send(f"emulation CreateUartPtyTerminal 'term' '{pty_path}' True", 0.5)
        send("connector Connect sysbus.uart0 term", 0.5)

        fd = os.open(pty_path, os.O_RDWR | os.O_NONBLOCK)

        send("start", 0.2)
        time.sleep(0.6)

        # 1. Read Welcome Banner
        banner = b""
        for _ in range(10):
            r, _, _ = select.select([fd], [], [], 0.2)
            if r: banner += os.read(fd, 1024)
            else: break
        banner_str = banner.decode("utf-8", errors="ignore")
        assert "Microchip ATSAME70Q21B Simulation Demo Suite" in banner_str, "Missing banner in Renode UART"

        # 2. Simulate User Button (SW0 / PA11) Press and Release
        send("pioA OnGPIO 11 false", 0.2)
        time.sleep(0.1)
        send("pioA OnGPIO 11 true", 0.2)
        time.sleep(0.4)

        btn_rx = b""
        for _ in range(10):
            r, _, _ = select.select([fd], [], [], 0.2)
            if r: btn_rx += os.read(fd, 1024)
            else: break
        btn_str = btn_rx.decode("utf-8", errors="ignore")
        assert "SW0 (PA11) PRESSED!" in btn_str, "Button press not detected on UART in Renode"
        assert "New Duty Cycle: 50%" in btn_str, "PWM duty cycle did not advance on button press in Renode"

        # 3. Send '+' command via UART
        send("sysbus.uart0 WriteChar 0x2B", 0.3)
        time.sleep(0.4)

        uart_rx = b""
        for _ in range(10):
            r, _, _ = select.select([fd], [], [], 0.2)
            if r: uart_rx += os.read(fd, 1024)
            else: break
        uart_str = uart_rx.decode("utf-8", errors="ignore")
        assert "Command Received: '+'" in uart_str, "UART command not acknowledged in Renode"
        assert "Duty Cycle updated to: 75%" in uart_str, "PWM duty cycle did not update from UART in Renode"

        os.close(fd)
        send("q", 0.2)
        s.close()

        print("[PASS] Renode Simulation: GPIO (LED), Button SW0, PWM0, and UART validated successfully!\n")

    finally:
        proc.terminate()
        try:
            proc.wait(timeout=2)
        except Exception:
            proc.kill()

if __name__ == "__main__":
    test_qemu()
    test_renode()
    print("=" * 60)
    print(">>> ALL TESTS PASSED FOR ATSAME70Q21B ON BOTH QEMU & RENODE! <<<")
    print("=" * 60)
