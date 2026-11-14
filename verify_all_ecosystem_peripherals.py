#!/usr/bin/env python3
"""
Comprehensive Ecosystem Peripheral Validation Suite
Validates basic and core peripherals across all supported target MCUs in both
QEMU 11.1.3 and Renode v1.17.0:

Peripherals tested:
1. Clocking & System Control (SIM, MCG, PMC)
2. Watchdog Control (WDOG, WDT disable/unlock)
3. GPIO & Pin Control (PORT PCRs, PIO, PDR/PODR/PDIR)
4. UART / Serial Communications (UART0, USART1, SCI)
5. Timers & PWM (FTM0, PWM0, SysTick, CMT)

Targets:
- NXP FRDM-K64F (ARM Cortex-M4F @ 120MHz)
- NXP FRDM-K66F (ARM Cortex-M4F @ 180MHz)
- Microchip ATSAME70Q21B (ARM Cortex-M7 @ 300MHz)
- Renesas Target Board RX66N (RXv3 CISC @ 120MHz)
- STMicroelectronics STR710RZ (ARM7TDMI / ARMv4T @ 66MHz)

Copyright (c) 2026 Francisco Betancourt
"""

import subprocess
import time
import sys
import os
import json

def run_suite(target_name, script_path):
    print("\n" + "=" * 70)
    print(f"🚀 AUDITING PERIPHERALS: {target_name}")
    print(f"   Script: {script_path}")
    print("=" * 70)
    
    start_t = time.time()
    res = subprocess.run([sys.executable, script_path], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    elapsed = time.time() - start_t

    if res.stdout:
        for line in res.stdout.splitlines():
            print(line)
        sys.stdout.flush()

    if res.returncode == 0:
        print(f"✅ [{target_name}] ALL BASIC PERIPHERALS VALIDATED IN QEMU 11.1.3 & RENODE v1.17.0 ({elapsed:.2f}s)\n")
        return {"status": "PASSED", "duration_sec": round(elapsed, 2), "exit_code": 0}
    else:
        print(f"❌ [{target_name}] VALIDATION FAILED WITH EXIT CODE {res.returncode}\n")
        return {"status": "FAILED", "duration_sec": round(elapsed, 2), "exit_code": res.returncode}

def main():
    try:
        os.set_blocking(sys.stdout.fileno(), True)
    except Exception:
        pass

    print("=" * 70)
    print("      MCU SIMULATION ECOSYSTEM - MASTER PERIPHERAL AUDIT")
    print("      Emulators: QEMU 11.1.3 & Renode v1.17.0")
    print("      Evidence Standard: CAPABILITY_MATRIX.md (Phase IV)")
    print("=" * 70)

    suites = [
        ("NXP FRDM-K64F (MK64FN1M0)", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/verify_full_demo.py"),
        ("NXP FRDM-K66F (MK66FN2M0)", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k66f_demo/verify_full_demo.py"),
        ("Microchip ATSAME70Q21B (SAM E70)", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/verify_full_demo.py"),
        ("Renesas Target Board RX66N (R5F566ND)", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/rx66n_blinky/verify_full_demo.py"),
        ("STMicroelectronics STR710RZ (STR710FZ2)", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/verify_full_demo.py"),
        ("Microchip ATSAMD20 & ATSAMD51 (SAM D20/D51)", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/samd_smoke_tests/verify_full_demo.py"),
        ("Microchip PIC32CX1025SG41128 (PIC32CX SG)", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/pic32cx_demo/verify_full_demo.py"),
    ]

    results = {}
    for name, path in suites:
        results[name] = run_suite(name, path)

    print("=" * 70)
    print("📊 MASTER PERIPHERAL VALIDATION SUMMARY:")
    print("=" * 70)
    all_passed = True
    for name, data in results.items():
        status_str = f"PASSED (100% in {data['duration_sec']}s)" if data["status"] == "PASSED" else f"FAILED (code {data['exit_code']})"
        print(f" - {name:<40}: {status_str}")
        if data["status"] != "PASSED":
            all_passed = False

    # Run Negative Controls Credibility Gate
    print("\n" + "=" * 70)
    print("🔒 RUNNING NEGATIVE CONTROLS CREDIBILITY GATE:")
    print("=" * 70)
    nc_start = time.time()
    nc_res = subprocess.run([sys.executable, "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/verify_negative_controls.py"],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    nc_elapsed = time.time() - nc_start
    nc_passed = (nc_res.returncode == 0)

    try:
        import fcntl
        flags = fcntl.fcntl(sys.stdout.fileno(), fcntl.F_GETFL)
        fcntl.fcntl(sys.stdout.fileno(), fcntl.F_SETFL, flags & ~os.O_NONBLOCK)
    except Exception:
        pass

    for line in nc_res.stdout.splitlines():
        try:
            print(line)
        except BlockingIOError:
            time.sleep(0.01)
            print(line)

    if not nc_passed:
        all_passed = False

    # Run Quantum Sensitivity & State Snapshot Resilience
    print("\n" + "=" * 70)
    print("⏱️ RUNNING VIRTUAL TIME QUANTUM & SNAPSHOT RESILIENCE SUITE:")
    print("=" * 70)
    qs_start = time.time()
    qs_res = subprocess.run([sys.executable, "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/verify_quantum_and_snapshots.py"],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    qs_elapsed = time.time() - qs_start
    qs_passed = (qs_res.returncode == 0)

    for line in qs_res.stdout.splitlines():
        try:
            print(line)
        except BlockingIOError:
            time.sleep(0.01)
            print(line)

    if not qs_passed:
        all_passed = False

    # Export evidence pack JSON
    os.makedirs("/home/fbetancourt/Gemini/mcu-simulation-ecosystem/build", exist_ok=True)
    report_file = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/build/test_evidence_report.json"
    evidence_pack = {
        "timestamp": time.strftime("%Y-%m-%d %H:%M:%SZ", time.gmtime()),
        "specification": "CAPABILITY_MATRIX.md",
        "phase": "Phase IV (Declarative Truth & Tool Qualification)",
        "emulators": {
            "qemu": "11.1.3",
            "renode": "v1.17.0"
        },
        "all_passed": all_passed,
        "positive_tests": results,
        "negative_controls": {
            "status": "PASSED" if nc_passed else "FAILED",
            "duration_sec": round(nc_elapsed, 2),
            "exit_code": nc_res.returncode
        },
        "quantum_and_snapshots": {
            "status": "PASSED" if qs_passed else "FAILED",
            "duration_sec": round(qs_elapsed, 2),
            "exit_code": qs_res.returncode
        }
    }
    with open(report_file, "w") as f:
        json.dump(evidence_pack, f, indent=2)
    print(f"\n📁 Structured Evidence Pack Generated: {report_file}")

    print("=" * 70)
    if all_passed:
        print("🎉 COMPLETE HARDENING VALIDATION PASSED: POSITIVE TESTS, NEGATIVE CONTROLS & VIRTUAL TIME SWEEPS (100% PASS)!")
        sys.exit(0)
    else:
        print("⚠️ QUALIFICATION AUDIT FAILED.")
        sys.exit(1)

if __name__ == "__main__":
    main()
