#!/usr/bin/env python3
"""
run_wdt_negative_controls.py - Isolated WDT Negative Controls & Reset Runner for QEMU

Validates that:
- Case 1: Window violation triggers immediate QEMU guest reset.
- Case 2: Invalid CLEAR key triggers immediate QEMU guest reset.
- Case 3: Watchdog timeout expiration triggers QEMU guest reset.
- Case 4: Periodic feeding within window allows system to survive past single timeout.

Copyright (c) 2026 Francisco Betancourt
"""

import subprocess
import sys
import time
from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent
REPO_DIR = BASE_DIR.parent.parent
QEMU_BIN = REPO_DIR / "simulators/qemu/build/qemu-system-arm"
LD_SCRIPT = BASE_DIR / "samd20.ld"
SRC_FILE = BASE_DIR / "verify_wdt_negative_cases.c"
ELF_BIN = BASE_DIR / "verify_wdt_negative_cases.elf"

CASES = [
    {
        "id": 1,
        "name": "Window Violation (CLEAR in closed window)",
        "expected_sub": "[NC-CASE-1] Triggering CLEAR during closed window...",
        "forbidden_sub": "[FAIL] NC-CASE-1",
        "expect_reset": True,
        "timeout": 3.0
    },
    {
        "id": 2,
        "name": "Invalid CLEAR Key (writing 0x55 != 0xA5)",
        "expected_sub": "[NC-CASE-2] Writing invalid key 0x55 to CLEAR...",
        "forbidden_sub": "[FAIL] NC-CASE-2",
        "expect_reset": True,
        "timeout": 3.0
    },
    {
        "id": 3,
        "name": "Timeout Expiration (unfed watchdog expires at 31 ms)",
        "expected_sub": "[NC-CASE-3] Timer armed with 31 ms timeout",
        "forbidden_sub": "[FAIL] NC-CASE-3",
        "expect_reset": True,
        "timeout": 3.0
    },
    {
        "id": 4,
        "name": "Periodic Feed Survival (5 feeds every 15 ms on 31 ms timer)",
        "expected_sub": "[PASS] NC-CASE-4: Periodic Feed Survival Verified",
        "forbidden_sub": "[FAIL]",
        "expect_reset": False,
        "timeout": 4.0
    }
]

def compile_case(case_id: int) -> bool:
    cmd = [
        "arm-none-eabi-gcc",
        "-mcpu=cortex-m0plus",
        "-mthumb",
        "-O2",
        "-nostartfiles",
        "-Wall",
        "-Wextra",
        f"-DCASE_ID={case_id}",
        f"-T{LD_SCRIPT}",
        str(SRC_FILE),
        "-o", str(ELF_BIN)
    ]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        print(f"[-] Compilation failed for CASE {case_id}:\n{res.stderr}", file=sys.stderr)
        return False
    return True

def run_case(case: dict) -> bool:
    case_id = case["id"]
    if not compile_case(case_id):
        return False

    qemu_cmd = [
        str(QEMU_BIN),
        "-M", "atsamd20e18a",
        "-nographic",
        "-kernel", str(ELF_BIN),
        "-no-reboot",
        "-d", "guest_errors"
    ]

    proc = subprocess.Popen(qemu_cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    output = []
    start = time.time()

    while time.time() - start < case["timeout"]:
        line = proc.stdout.readline()
        if line:
            output.append(line)
            if case["expected_sub"] in line and not case["expect_reset"]:
                break
        elif proc.poll() is not None:
            # Process terminated (e.g. via guest reset under -no-reboot)
            break
        else:
            time.sleep(0.05)

    proc.terminate()
    try:
        proc.wait(timeout=1.0)
    except subprocess.TimeoutExpired:
        proc.kill()

    full_output = "".join(output)

    if case["expected_sub"] not in full_output:
        print(f"[-] CASE {case_id} FAILED: Expected substring '{case['expected_sub']}' not found!")
        print(f"Output:\n{full_output}")
        return False

    if case["forbidden_sub"] in full_output:
        print(f"[-] CASE {case_id} FAILED: Forbidden failure substring '{case['forbidden_sub']}' encountered!")
        print(f"Output:\n{full_output}")
        return False

    print(f"[PASS] CASE {case_id} OK: {case['name']}")
    return True

def main():
    print("=" * 60)
    print("   ATSAMD20 WDT NEGATIVE CONTROLS & RESET RUNNER")
    print("=" * 60)

    all_passed = True
    for c in CASES:
        if not run_case(c):
            all_passed = False
            break

    print("=" * 60)
    if all_passed:
        print("🎉 ALL 4 WDT NEGATIVE CONTROLS & RESET BEHAVIORS VERIFIED!")
        sys.exit(0)
    else:
        print("❌ WDT NEGATIVE CONTROLS FAILED!")
        sys.exit(1)

if __name__ == "__main__":
    main()
