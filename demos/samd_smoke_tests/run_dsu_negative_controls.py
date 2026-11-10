#!/usr/bin/env python3
import subprocess
import sys
import os

ELF_PATH = "demos/samd_smoke_tests/verify_dsu_negative_cases.elf"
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
print("  ATSAMD20E18A DSU Negative Controls Qualification Gate")
print("============================================================")

try:
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    stdout, stderr = proc.communicate(timeout=5)
except subprocess.TimeoutExpired:
    proc.kill()
    stdout, stderr = proc.communicate()

cases = {
    "NC_CASE1": "DID register read-only protection",
    "NC_CASE2": "STATUSB register read-only protection",
    "NC_CASE3": "CTRL register write-only behavior (reads return 0)",
    "NC_CASE4": "Word-alignment truncation on ADDR and LENGTH (bits [1:0] forced to 0)",
    "NC_CASE5": "Bus Error detection (STATUSA.BERR) on unmapped address space CRC",
    "NC_CASE6": "CoreSight ROM table read-only protection",
    "NC_CASE7": "DSU register block CRC protection (STATUSA.BERR per DS60001504 §12.11.3)",
    "NC_CASE8": "STATUSA.DONE status gating and W1C integrity (DS60001504 §12.11.1)",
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
    print("ALL NEGATIVE CONTROL GATES PASSED DETERMINISTICALLY")
    sys.exit(0)
else:
    print("NEGATIVE CONTROL GATE FAILED")
    print("Stdout output:")
    print(stdout)
    sys.exit(1)
