#!/usr/bin/env python3
import subprocess
import sys
import os

ELF_PATH = "demos/samd_smoke_tests/verify_gclk_negative_cases.elf"
QEMU_BIN = "simulators/qemu/build/qemu-system-arm"

if not os.path.exists(ELF_PATH):
    print(f"Error: {ELF_PATH} not found.")
    sys.exit(1)

if not os.path.exists(QEMU_BIN):
    print(f"Error: {QEMU_BIN} not found.")
    sys.exit(1)

cmd = [
    QEMU_BIN,
    "-M", "atsamd20e18a",
    "-kernel", ELF_PATH,
    "-nographic",
    "-display", "none"
]

print("============================================================")
print("   ATSAMD20E18A GCLK v1 Negative Controls Qualification Gate")
print("============================================================")

try:
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    stdout, stderr = proc.communicate(timeout=5)
except subprocess.TimeoutExpired:
    proc.kill()
    stdout, stderr = proc.communicate()

cases = {
    "NC_CASE1": "Write-Lockout on CLKCTRL via WRTLOCK (bit 15) mutation rejected per §14.8.3",
    "NC_CASE2": "STATUS register read-only immutability (direct write rejected)",
    "NC_CASE3": "8-bit partial write to CLKCTRL (offset 0x02) latches ID without high-byte corruption",
    "NC_CASE4": "WRTLOCK survives SWRST (channel mutability remains locked per §15.6.3.4)",
}

all_pass = True
for code, desc in cases.items():
    if f"{code}_PASS" in stdout:
        print(f"Case {code[-1]}: {desc} -> PASS")
    else:
        print(f"Case {code[-1]}: {desc} -> FAIL")
        all_pass = False

print("============================================================")
if all_pass:
    print("ALL GCLK NEGATIVE CONTROL GATES PASSED DETERMINISTICALLY")
    sys.exit(0)
else:
    print("GCLK NEGATIVE CONTROL GATE FAILED")
    print("Stdout output:")
    print(stdout)
    sys.exit(1)
