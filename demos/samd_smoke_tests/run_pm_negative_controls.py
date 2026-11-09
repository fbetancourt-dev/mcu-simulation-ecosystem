#!/usr/bin/env python3
"""
run_pm_negative_controls.py - Isolated PM Negative Controls Runner for QEMU
"""

import subprocess
import sys
import time
from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent
REPO_DIR = BASE_DIR.parent.parent
QEMU_BIN = REPO_DIR / "simulators/qemu/build/qemu-system-arm"
LD_SCRIPT = BASE_DIR / "samd20.ld"
SRC_FILE = BASE_DIR / "verify_pm_negative_cases.c"
ELF_BIN = BASE_DIR / "verify_pm_negative_cases.elf"
BIN_FILE = BASE_DIR / "verify_pm_negative_cases.bin"

CASES = [
    {
        "id": 1,
        "name": "Out-of-bounds prescaler reserved bits masking",
        "expected": "[PASS] NC-CASE-1: Out-of-bounds prescaler reserved bits clipped cleanly",
        "forbidden": "[FAIL]"
    },
    {
        "id": 2,
        "name": "RCAUSE read-only immutability",
        "expected": "[PASS] NC-CASE-2: RCAUSE is strictly read-only and write attempts are ignored",
        "forbidden": "[FAIL]"
    },
    {
        "id": 3,
        "name": "W1C semantics on INTFLAG.CKRDY",
        "expected": "[PASS] NC-CASE-3: INTFLAG adheres strictly to W1C semantics (0 preserves, 1 clears)",
        "forbidden": "[FAIL]"
    },
    {
        "id": 4,
        "name": "Mask registers reserved bit clipping (0xFFFFFFFF)",
        "expected": "[PASS] NC-CASE-4: All reserved bits in mask registers clipped cleanly",
        "forbidden": "[FAIL]"
    }
]

def compile_case(case_id: int):
    cmd = [
        "arm-none-eabi-gcc",
        "-mcpu=cortex-m0plus",
        "-mthumb",
        "-O2",
        "-nostartfiles",
        "-Wall",
        "-Wextra",
        f"-DCASE_ID={case_id}",
        "-T", str(LD_SCRIPT),
        str(SRC_FILE),
        "-o", str(ELF_BIN)
    ]
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", str(ELF_BIN), str(BIN_FILE)], check=True)

def run_case(case):
    compile_case(case["id"])
    cmd = [
        str(QEMU_BIN),
        "-M", "atsamd20e18a",
        "-nographic",
        "-no-reboot",
        "-kernel", str(BIN_FILE)
    ]
    try:
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        out, err = proc.communicate(timeout=5)
    except subprocess.TimeoutExpired:
        proc.kill()
        out, err = proc.communicate()
        out += "\n[TIMEOUT]"

    output = out + err
    print(f"--- [NC-CASE-{case['id']}] {case['name']} ---")
    print(output.strip())

    if case["expected"] in output and case["forbidden"] not in output:
        print(f"==> RESULT: PASS\n")
        return True
    else:
        print(f"==> RESULT: FAIL\n")
        return False

def main():
    if not QEMU_BIN.exists():
        print(f"Error: QEMU binary not found at {QEMU_BIN}")
        sys.exit(1)

    print("==================================================")
    print("  ATSAMD20 PM NEGATIVE CONTROLS SUITE (QEMU)     ")
    print("==================================================")

    passed = 0
    for case in CASES:
        if run_case(case):
            passed += 1

    print(f"Summary: {passed}/{len(CASES)} Negative Control Cases Passed")
    if passed == len(CASES):
        print("ALL NEGATIVE CONTROLS PASSED (100% DETERMINISTIC)")
        sys.exit(0)
    else:
        print("NEGATIVE CONTROLS FAILED")
        sys.exit(1)

if __name__ == "__main__":
    main()
