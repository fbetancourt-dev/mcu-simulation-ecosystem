#!/usr/bin/env python3
"""
run_sysctrl_negative_controls.py - Isolated SYSCTRL Negative Controls Runner for QEMU
"""

import subprocess
import sys
import time
from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent
REPO_DIR = BASE_DIR.parent.parent
QEMU_BIN = REPO_DIR / "simulators/qemu/build/qemu-system-arm"
LD_SCRIPT = BASE_DIR / "samd20.ld"
SRC_FILE = BASE_DIR / "verify_sysctrl_negative_cases.c"
ELF_BIN = BASE_DIR / "verify_sysctrl_negative_cases.elf"
BIN_FILE = BASE_DIR / "verify_sysctrl_negative_cases.bin"

CASES = [
    {
        "id": 1,
        "name": "PCLKSR read-only immutability",
        "expected": "[PASS] NC-CASE-1: PCLKSR is strictly read-only",
        "forbidden": "[FAIL]"
    },
    {
        "id": 2,
        "name": "Reserved bits clipping in SYSCTRL registers",
        "expected": "[PASS] NC-CASE-2: Reserved bits correctly clipped on out-of-bounds writes",
        "forbidden": "[FAIL]"
    },
    {
        "id": 3,
        "name": "Strict W1C semantics on INTFLAG",
        "expected": "[PASS] NC-CASE-3: Strict W1C semantics verified",
        "forbidden": "[FAIL]"
    },
    {
        "id": 4,
        "name": "Disabled interrupts do not fire NVIC",
        "expected": "[PASS] NC-CASE-4: Flag asserted while masked did NOT trigger NVIC",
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
    out = ""
    start = time.time()
    try:
        while time.time() - start < 3.0:
            if proc.poll() is not None:
                break
            line = proc.stdout.readline()
            if line:
                out += line
                if case["expected"] in out or case["forbidden"] in out:
                    break
            else:
                time.sleep(0.01)
    finally:
        proc.kill()
        proc.wait()

    passed = (case["expected"] in out) and (case["forbidden"] not in out)
    return passed, out

def main():
    print("=" * 60)
    print("  ATSAMD20E18A SYSCTRL Negative Controls Qualification Gate")
    print("=" * 60)
    all_passed = True
    for case in CASES:
        passed, log = run_case(case)
        status = "\033[92mPASS\033[0m" if passed else "\033[91mFAIL\033[0m"
        cid = case["id"]
        cname = case["name"]
        print(f"Case {cid}: {cname} -> {status}")
        if not passed:
            print("--- Output ---")
            print(log)
            print("--------------")
            all_passed = False

    print("=" * 60)
    if all_passed:
        print("\033[92mALL NEGATIVE CONTROL GATES PASSED DETERMINISTICALLY\033[0m")
        sys.exit(0)
    else:
        print("\033[91mNEGATIVE CONTROL GATE FAILURE DETECTED\033[0m")
        sys.exit(1)

if __name__ == "__main__":
    main()
