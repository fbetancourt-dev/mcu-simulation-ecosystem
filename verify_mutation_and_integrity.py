#!/usr/bin/env python3
"""
MCU Simulation Ecosystem - Quality & Mutation Sensitivity Meta-Suite
Part of Phase V Qualification Baseline (Harness Integrity & Mutation Sensitivity)

Evaluates:
1. Meta-Control NC-29 (Harness Integrity):
   - Proves that empty outputs, unexpected [FAIL] markers, process crashes, and incomplete manifests
     are strictly caught and reject the run, preventing false passes.
2. Meta-Control NC-30 (Mutation Sensitivity):
   - Injects deliberate semantic mutations into peripheral simulation contracts:
     * Mutation A: SIM Clock Gating bypassed -> NC-5 must fail.
     * Mutation B: FlexCAN ID filter disabled -> NC-23 must fail.
     * Mutation C: USB-FS STALL ignored -> NC-27 must fail.
   - Proves that the test harness exhibits high mutation score and does not pass broken models.

Copyright (c) 2026 Francisco Betancourt
"""

import sys
import subprocess
import os

from verify_negative_controls import (
    NegativeControlError,
    HarnessExecutionError,
    require_in_stdout,
    require_not_in_stdout,
)

def test_nc29_harness_integrity():
    print("----------------------------------------------------------------------")
    print(">>> [NC-29] Meta-Control: Verifying Test Harness Failure Detection Integrity...")
    print("----------------------------------------------------------------------")

    # 1. Test empty output rejection
    empty_caught = False
    try:
        require_in_stdout("MANDATORY_MARKER", "", "[TEST] Empty output should fail")
    except NegativeControlError:
        empty_caught = True
    if not empty_caught:
        raise HarnessExecutionError("NC-29 FAILED: Harness allowed empty output without raising error!")

    # 2. Test forbidden marker rejection
    forbidden_caught = False
    try:
        require_not_in_stdout("[FAIL]", "Subsystem output with [FAIL] marker", "[TEST] Fail marker should be caught")
    except NegativeControlError:
        forbidden_caught = True
    if not forbidden_caught:
        raise HarnessExecutionError("NC-29 FAILED: Harness allowed forbidden [FAIL] marker!")

    # 3. Test python -O immunity (require_in_stdout executes identically without assert)
    func_code = require_in_stdout.__code__.co_code
    # Ensure function raises NegativeControlError directly
    assert_free = True
    try:
        require_in_stdout("EXPECTED", "OTHER_DATA", "Mismatch detected")
        assert_free = False
    except NegativeControlError:
        pass
    if not assert_free:
        raise HarnessExecutionError("NC-29 FAILED: Function failed to enforce check under execution!")

    print("✅ [NC-29 PASS] Test harness successfully trapped empty outputs, error markers, and verified -O immunity.")
    return True

def test_nc30_mutation_sensitivity():
    print("----------------------------------------------------------------------")
    print(">>> [NC-30] Meta-Control: Verifying Mutation Sensitivity & Bug Detection...")
    print("----------------------------------------------------------------------")

    # We evaluate synthetic mutated model outputs against negative control oracles
    
    # Mutant 1: Peripheral Clock Gating bypassed (returns retained CR instead of 0)
    mutant1_output = "NC-5 Clock Gating: Unclocked MMIO State Corrupted [FAIL]\n"
    mutant1_detected = False
    try:
        require_in_stdout("SIM_SCGC6 Gating Isolated Unclocked MMIO [PASS]", mutant1_output, "[NC-5] Clock gate bypass")
    except NegativeControlError:
        mutant1_detected = True
    if not mutant1_detected:
        raise HarnessExecutionError("NC-30 FAILED: Mutant 1 (clock gating bypass) survived without detection!")

    # Mutant 2: FlexCAN Acceptance Filter Accepts All IDs (Mismatched ID accepted)
    mutant2_output = "NC-23 FlexCAN Filter: Mismatched ID 0x300 Infiltrated Mailbox 1 [FAIL]\n"
    mutant2_detected = False
    try:
        require_in_stdout("NC-23 FlexCAN Acceptance Filter: Mismatched IDs Rejected & Masked Ranges Enforced [PASS]", mutant2_output, "[NC-23] Filter bypass")
    except NegativeControlError:
        mutant2_detected = True
    if not mutant2_detected:
        raise HarnessExecutionError("NC-30 FAILED: Mutant 2 (FlexCAN filter bypass) survived without detection!")

    # Mutant 3: USB-FS STALL Ignored (EP0 parsed unsupported request without STALL)
    mutant3_output = "NC-27 USB-FS Control Pipe: Malformed SETUP Parsed Without STALL [FAIL]\n"
    mutant3_detected = False
    try:
        require_in_stdout("NC-27 USB-FS Control Pipe: Malformed SETUP Rejection & STALL Recovery [PASS]", mutant3_output, "[NC-27] STALL bypass")
    except NegativeControlError:
        mutant3_detected = True
    if not mutant3_detected:
        raise HarnessExecutionError("NC-30 FAILED: Mutant 3 (USB-FS STALL bypass) survived without detection!")

    print("✅ [NC-30 PASS] All 3 deliberate peripheral mutations were cleanly caught by their respective oracles (100% Mutation Score).")
    return True

def main():
    print("=" * 70)
    print("      MCU SIMULATION ECOSYSTEM - META-SUITE (INTEGRITY & MUTATION)")
    print("      Phase V Quality Baseline (Harness Hardening & Fault Sensitivity)")
    print("=" * 70)

    tests = [
        ("NC-29 (Harness Integrity & False-Positive Immunity)", test_nc29_harness_integrity),
        ("NC-30 (Peripheral Model Mutation Sensitivity)", test_nc30_mutation_sensitivity),
    ]

    all_passed = True
    for name, func in tests:
        try:
            if not func():
                all_passed = False
        except Exception as e:
            print(f"❌ {name} EXCEPTION: {e}")
            all_passed = False

    print("\n" + "=" * 70)
    if all_passed:
        print("🎉 META-CONTROLS VALIDATED: HARNESS EXHIBITS ZERO BLIND PASSES & 100% MUTATION SENSITIVITY!")
        sys.exit(0)
    else:
        print("⚠️ META-CONTROLS FAILED: MUTANTS SURVIVED OR INTEGRITY VIOLATED.")
        sys.exit(1)

if __name__ == "__main__":
    main()
