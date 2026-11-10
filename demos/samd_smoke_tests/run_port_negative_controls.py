#!/usr/bin/env python3
"""
run_port_negative_controls.py - Isolated PORT Negative Controls Runner for QEMU
"""

import subprocess
import sys
import time
from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent
REPO_DIR = BASE_DIR.parent.parent
QEMU_BIN = REPO_DIR / "simulators/qemu/build/qemu-system-arm"
LD_SCRIPT = BASE_DIR / "samd20.ld"
SRC_FILE = BASE_DIR / "verify_port_negative_cases.c"
ELF_BIN = BASE_DIR / "verify_port_negative_cases.elf"
BIN_FILE = BASE_DIR / "verify_port_negative_cases.bin"

CASES = [
    {
        "id": 1,
        "name": "IN register read-only protection",
        "expected": "[PASS] NC-PORT-01: IN register write ignored successfully",
        "forbidden": "[FAIL]"
    },
    {
        "id": 2,
        "name": "PINCFG reserved bit clipping (0x47 mask)",
        "expected": "[PASS] NC-PORT-02: PINCFG strictly clipped to 0x47",
        "forbidden": "[FAIL]"
    },
    {
        "id": 3,
        "name": "Unimplemented Port C/D isolation (return 0 & drop writes)",
        "expected": "[PASS] NC-PORT-03: Unimplemented Port C/D safely return 0 and drop writes",
        "forbidden": "[FAIL]"
    },
    {
        "id": 4,
        "name": "WRCONFIG write-only & sub-word rejection",
        "expected": "[PASS] NC-PORT-04: WRCONFIG read returned 0 and sub-word write rejected",
        "forbidden": "[FAIL]"
    },
    {
        "id": 5,
        "name": "Atomic Alias registers are Write-Only per Table 21-4",
        "expected": "[PASS] NC-PORT-05: All atomic alias registers read strictly as zero",
        "forbidden": "[FAIL]"
    },
    {
        "id": 6,
        "name": "Boundary multi-byte array read safety (OOB guard)",
        "expected": "[PASS] NC-PORT-06: Boundary array reads execute safely without OOB crash",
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
    print("  ATSAMD20E18A PORT Negative Controls Qualification Gate")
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
