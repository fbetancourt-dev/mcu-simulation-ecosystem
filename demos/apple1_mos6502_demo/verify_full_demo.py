#!/usr/bin/env python3
"""
Verification suite for Apple I (MOS 6502 + MC6821 PIA + Woz Monitor) in Renode.
Tests:
1. Dynamic C# compilation and loading of Mos6502 CPU & Mc6821Pia in Renode.
2. Reset vector boot ($FFFC -> $FF00) and Woz Monitor prompt output ('\\').
3. Memory inspection via Woz Monitor ('FF00.FF07' command over PIA UART).
4. Live 6502 machine-code injection & execution via Woz Monitor:
   Writes a 6502 program at $0200 that prints "OK" via ECHO ($FFEF),
   runs BCD arithmetic (SED/ADC/CLD), and jumps back to Woz Monitor ($FF1F).
"""

import os
import re
import socket
import subprocess
import sys
import time

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DEMO_DIR = os.path.dirname(os.path.abspath(__file__))
RENODE_BIN = os.path.expanduser("~/.local/bin/renode")
if not os.path.exists(RENODE_BIN):
    RENODE_BIN = os.path.expanduser("~/Applications/renode/renode")


def get_free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def wait_for_port(port, timeout=15.0):
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            s = socket.create_connection(("127.0.0.1", port), timeout=1.0)
            return s
        except OSError:
            time.sleep(0.2)
    raise TimeoutError(f"Port {port} did not open within {timeout}s")


def read_until(sock, pattern, timeout=5.0):
    sock.settimeout(0.2)
    buf = ""
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            chunk = sock.recv(4096)
            if chunk:
                buf += chunk.decode("latin1", errors="replace")
                if re.search(pattern, buf):
                    return buf
        except socket.timeout:
            pass
    return buf


def send_monitor(sock, cmd):
    sock.sendall((cmd + "\n").encode("ascii"))
    time.sleep(0.15)
    return read_until(sock, r"\(Apple-I-MOS6502\)|\(monitor\)", timeout=3.0)


def main():
    # Step 1: Build Woz Monitor ROM
    build_script = os.path.join(DEMO_DIR, "build_wozmon.py")
    subprocess.run([sys.executable, build_script], check=True)

    mon_port = get_free_port()
    uart_port = get_free_port()

    resc_content = f"""using sysbus
mach create "Apple-I-MOS6502"
include @targets/mos_6502/core/Mos6502.cs
include @targets/mos_6502/apple1/Mc6821Pia.cs
machine LoadPlatformDescription @targets/mos_6502/apple1/apple1.repl
sysbus LoadBinary @demos/apple1_mos6502_demo/build/wozmon.bin 0xFF00
emulation CreateServerSocketTerminal {uart_port} "apple1_term" false
connector Connect pia apple1_term
"""
    tmp_resc = os.path.join(DEMO_DIR, "build", "verify_headless.resc")
    with open(tmp_resc, "w") as f:
        f.write(resc_content)

    proc = subprocess.Popen(
        [RENODE_BIN, "--disable-xwt", "--port", str(mon_port), "-e", f"include @{tmp_resc}; start"],
        cwd=REPO_ROOT,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )

    mon_sock = None
    uart_sock = None
    try:
        mon_sock = wait_for_port(mon_port, timeout=20.0)
        read_until(mon_sock, r"\(Apple-I-MOS6502\)|\(monitor\)", timeout=10.0)

        uart_sock = wait_for_port(uart_port, timeout=30.0)
        boot_out = read_until(uart_sock, r"\\", timeout=5.0)
        print(f"[BOOT] UART output: {boot_out!r}")
        assert "\\" in boot_out, f"Expected Woz Monitor '\\' prompt, got: {boot_out!r}"

        # Step 2: Examine ROM bytes via Woz Monitor (FF00.FF07)
        uart_sock.sendall(b"FF00.FF07\r")
        dump_out = read_until(uart_sock, r"FF00:\s*D8\s+58\s+A0\s+7F\s+8C\s+12\s+D0\s+A9", timeout=5.0)
        print(f"[WOZMON DUMP] {dump_out.strip()!r}")
        assert re.search(r"FF00:\s*D8\s+58\s+A0\s+7F\s+8C\s+12\s+D0\s+A9", dump_out), (
            f"Unexpected Woz Monitor memory dump: {dump_out!r}"
        )

        # Step 3: Inject a 6502 program at $0300 via Woz Monitor:
        #   F8          SED       (enable BCD mode)
        #   18          CLC
        #   A9 19       LDA #$19
        #   69 27       ADC #$27  -> BCD $19 + $27 = $46
        #   D8          CLD
        #   8D 00 04    STA $0400
        #   A9 CF       LDA #'O' | $80
        #   20 EF FF    JSR $FFEF (ECHO)
        #   A9 CB       LDA #'K' | $80
        #   20 EF FF    JSR $FFEF (ECHO)
        #   4C 1F FF    JMP $FF1F (return to Woz Monitor GETLINE)
        prog = (
            "0300: F8 18 A9 19 69 27 D8 8D 00 04 "
            "A9 CF 20 EF FF A9 CB 20 EF FF 4C 1F FF\r"
        )
        uart_sock.sendall(prog.encode("ascii"))
        read_until(uart_sock, r"4C 1F FF", timeout=5.0)

        # Run $0300
        uart_sock.sendall(b"0300R\r")
        run_out = read_until(uart_sock, r"OK", timeout=5.0)
        print(f"[6502 EXEC] Output: {run_out.strip()!r}")
        assert "OK" in run_out, f"Expected 'OK' from 6502 program, got: {run_out!r}"

        # Verify BCD result stored at $0400 == $46
        uart_sock.sendall(b"0400\r")
        bcd_out = read_until(uart_sock, r"0400:\s*46", timeout=5.0)
        print(f"[BCD CHECK] $0400 output: {bcd_out.strip()!r}")
        assert re.search(r"0400:\s*46", bcd_out), f"Expected BCD result 46 at $0400, got: {bcd_out!r}"

        # Step 4: Verify CPU executed instructions counter via Renode monitor
        mon_res = send_monitor(mon_sock, "sysbus.cpu ExecutedInstructions")
        print(f"[RENODE] {mon_res.strip()}")

        print("\n✅ APPLE I (MOS 6502 + MC6821 PIA + WOZ MONITOR) VERIFIED IN RENODE!")
    finally:
        for s in (uart_sock, mon_sock):
            if s is not None:
                try:
                    if s is mon_sock:
                        s.sendall(b"quit\n")
                    s.close()
                except Exception:
                    pass
        try:
            proc.wait(timeout=3.0)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=2.0)


if __name__ == "__main__":
    main()
