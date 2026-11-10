#!/usr/bin/env python3
import subprocess
import sys
import os

ELF_PATH = "demos/samd_smoke_tests/verify_nvmctrl_negative_cases.elf"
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
print("  ATSAMD20E18A NVMCTRL Negative Controls Qualification Gate")
print("============================================================")

try:
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    stdout, stderr = proc.communicate(timeout=5)
except subprocess.TimeoutExpired:
    proc.kill()
    stdout, stderr = proc.communicate()

cases = {
    "NC_CASE1": "CMDEX security key guard (commands without 0xA5 abort & assert STATUS.PROGE/INTFLAG.ERROR)",
    "NC_CASE2": "Region Lock protection on Row Erase (asserts STATUS.LOCKE & INTFLAG.ERROR)",
    "NC_CASE3": "Region Lock protection on Page Write (asserts STATUS.LOCKE & INTFLAG.ERROR)",
    "NC_CASE4": "Invalid/unsupported command code execution (asserts STATUS.PROGE & INTFLAG.ERROR)",
    "NC_CASE5": "PARAM register read-only immutability",
    "NC_CASE6": "LOCK register read-only immutability (direct write rejected per §20.8.8)",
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
