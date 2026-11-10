#!/usr/bin/env python3
import subprocess
import sys
import os

ELF_PATH = "demos/samd_smoke_tests/verify_eic_negative_cases.elf"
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
print("    ATSAMD20E18A EIC Negative Controls Qualification Gate   ")
print("============================================================")

try:
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    stdout, stderr = proc.communicate(timeout=5)
except subprocess.TimeoutExpired:
    proc.kill()
    stdout, stderr = proc.communicate()

cases = {
    "NC_CASE1": "Write-Lockout on EVCTRL while ENABLE=1 (mutation rejected per §22.6.5)",
    "NC_CASE2": "Write-Lockout on CONFIG0 and CONFIG1 while ENABLE=1 (mutation rejected per §22.6.5)",
    "NC_CASE3": "Write-Lockout on NMICTRL while ENABLE=1 (byte and 32-bit word writes rejected)",
    "NC_CASE4": "STATUS register read-only immutability (direct write rejected)",
    "NC_CASE5": "Edge suppression on SENSE=NONE (zero spurious triggers across pin toggles)",
    "NC_CASE6": "Negative level sense gating (HIGH on LOW / LOW on HIGH produce zero triggers)",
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
    print("ALL EIC NEGATIVE CONTROL GATES PASSED DETERMINISTICALLY")
    sys.exit(0)
else:
    print("EIC NEGATIVE CONTROL GATE FAILED")
    print("Stdout output:")
    print(stdout)
    sys.exit(1)
