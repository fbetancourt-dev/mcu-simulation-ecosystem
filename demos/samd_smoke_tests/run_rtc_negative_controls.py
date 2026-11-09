#!/usr/bin/env python3
"""
run_rtc_negative_controls.py - Isolated RTC Negative Controls Runner for QEMU
"""

import subprocess
import sys
import time
from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent
REPO_DIR = BASE_DIR.parent.parent
QEMU_BIN = REPO_DIR / "simulators/qemu/build/qemu-system-arm"
LD_SCRIPT = BASE_DIR / "samd20.ld"
SRC_FILE = BASE_DIR / "verify_rtc_negative_cases.c"
ELF_BIN = BASE_DIR / "verify_rtc_negative_cases.elf"
BIN_FILE = BASE_DIR / "verify_rtc_negative_cases.bin"

CASES = [
    {
        "id": 1,
        "name": "Enable-Protection Lockout on CTRL (MODE/PRESCALER)",
        "expected": "[PASS] NC-CASE-1: Mutation discarded cleanly without HardFault",
        "forbidden": "[FAIL]"
    },
    {
        "id": 2,
        "name": "COUNT Write-Synchronization while ENABLE=1",
        "expected": "[PASS] NC-CASE-2: Write-Synchronized COUNT accepted and SYNCRDY asserted",
        "forbidden": "[FAIL]"
    },
    {
        "id": 3,
        "name": "SYNCBUSY Deterministic Clearing & SYNCRDY Assertion",
        "expected": "[PASS] NC-CASE-3: SYNCBUSY is 0 and SYNCRDY asserted deterministically",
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
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    try:
        out, _ = proc.communicate(timeout=1.5)
    except subprocess.TimeoutExpired:
        proc.kill()
        out, _ = proc.communicate()

    passed = (case["expected"] in out) and (case["forbidden"] not in out)
    status_str = "PASS" if passed else "FAIL"
    print(f"[{status_str}] Case {case['id']}: {case['name']}")
    if not passed:
        print(f"       Expected: {case['expected']}")
        print(f"       Output snippet:\n{out[:500]}")
    return passed

def main():
    print("=== RUNNING ATSAMD20 RTC NEGATIVE CONTROLS SUITE ===")
    all_passed = True
    for c in CASES:
        if not run_case(c):
            all_passed = False

    print("====================================================")
    if all_passed:
        print("ALL RTC NEGATIVE CONTROL CASES PASSED (100% DETERMINISTIC)")
        return 0
    else:
        print("FAILURES DETECTED IN RTC NEGATIVE CONTROLS")
        return 1

if __name__ == "__main__":
    sys.exit(main())
