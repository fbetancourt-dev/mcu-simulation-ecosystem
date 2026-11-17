#!/usr/bin/env python3
"""
MCU Simulation Ecosystem - Automated Silicon Mutation Testing Meta-Suite
Phase V Qualification Baseline

Systematically injects deliberate semantic hardware defects into C peripheral
models across all architectures, recompiles incrementally, and verifies that the
corresponding negative control oracles reliably trip and detect the faults
(targeting 100% Mutation Score / 0 surviving mutants).
"""

import os
import sys
import subprocess
import shutil

ECOSYSTEM_ROOT = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem"
BUILD_DIR = os.path.join(ECOSYSTEM_ROOT, "simulators/qemu/build")

MUTANTS = [
    {
        "id": "MUT-01",
        "name": "ATSAME70 AFEC WPKEY Validation Bypass",
        "target_file": "simulators/qemu/hw/arm/sam_afec.c",
        "target_pattern": "        if (key == AFEC_WPKEY) {",
        "mutant_replacement": "        if (1) { /* Bypass WPKEY validation */",
        "oracle_func": "test_nc68_same70_afec_wpmr_ro",
        "oracle_id": "NC-68",
        "description": "Bypasses WPKEY 0x414443 validation, allowing unauthorized changes to AFEC WPEN."
    },
    {
        "id": "MUT-02",
        "name": "NXP K64F PDB0 SC w0c Inversion",
        "target_file": "simulators/qemu/hw/arm/kinetis_adc.c",
        "target_pattern": "        if (!write_bit6) {",
        "mutant_replacement": "        if (write_bit6) { /* Inverted to w1c */",
        "oracle_func": "test_nc70_k64f_pdb_w0c_gating",
        "oracle_id": "NC-70",
        "description": "Inverts PDBIF w0c rule, requiring writing 1 to clear instead of writing 0."
    },
    {
        "id": "MUT-03",
        "name": "ST STR710 I2C0 PE Gating Bypass",
        "target_file": "simulators/qemu/hw/arm/str71x_soc.c",
        "target_pattern": "            bool enabled = (s->i2c0_cr & ((1U << 5) | (1U << 0))) != 0;\n            if (!enabled) {\n                return;\n            }",
        "mutant_replacement": "            bool enabled = (s->i2c0_cr & ((1U << 5) | (1U << 0))) != 0;\n            if (0) {\n                return;\n            }",
        "oracle_func": "test_nc71_str710_i2c0_pe_gating",
        "oracle_id": "NC-71",
        "description": "Bypasses PE peripheral enable check on DR writes, allowing data transmission while disabled."
    },
    {
        "id": "MUT-04",
        "name": "Renesas RX66N SCI0 RDR Read-Only Contract Violation",
        "target_file": "simulators/qemu/hw/char/renesas_sci.c",
        "target_pattern": "    case A_RDR:\n        qemu_log_mask(LOG_GUEST_ERROR, \"renesas_sci: RDR is read only.\\n\");\n        break;",
        "mutant_replacement": "    case A_RDR:\n        sci->rdr = val; /* Mutated: violate read-only contract */\n        break;",
        "oracle_func": "test_nc72_rx66n_sci0_error_gating",
        "oracle_id": "NC-72",
        "description": "Allows software writes to overwrite read-only RDR, violating receive buffer contract."
    },
    {
        "id": "MUT-05",
        "name": "PIC32CX SERCOM I2C BUSSTATE Gating Bypass",
        "target_file": "simulators/qemu/hw/arm/samd_sercom.c",
        "target_pattern": "            if (busstate == I2C_BUSSTATE_UNKNOWN) {",
        "mutant_replacement": "            if (0) { /* Bypass BUSSTATE==UNKNOWN rejection */",
        "oracle_func": "test_nc73_pic32cx_sercom_i2c_busstate_gating",
        "oracle_id": "NC-73",
        "description": "Allows writing address and taking bus ownership while BUSSTATE is UNKNOWN."
    },
    {
        "id": "MUT-06",
        "name": "NXP K64F MPU Word0 Atomic Invalidation Bypass",
        "target_file": "simulators/qemu/hw/arm/kinetis_mpu.c",
        "target_pattern": "            s->regions[reg].word0 = val32 & ~0x1FU;\n            s->regions[reg].word3 &= ~1U;",
        "mutant_replacement": "            s->regions[reg].word0 = val32 & ~0x1FU;\n            /* Mutated: preserve VLD */",
        "oracle_func": "test_nc84_k64f_mpu_invariants",
        "oracle_id": "NC-84",
        "description": "Fails to clear Word3.VLD when Word0 is modified, allowing inconsistent boundary matching."
    },
    {
        "id": "MUT-07",
        "name": "NXP K64F MPU SPERR W1C Inversion",
        "target_file": "simulators/qemu/hw/arm/kinetis_mpu.c",
        "target_pattern": "        s->cesr &= ~w1c_mask;",
        "mutant_replacement": "        s->cesr |= w1c_mask; /* Invert W1C clearing */",
        "oracle_func": "test_nc84_k64f_mpu_invariants",
        "oracle_id": "NC-84",
        "description": "Inverts W1C clearing, leaving SPERR sticky or set on write-1."
    },
    {
        "id": "MUT-08",
        "name": "NXP K64F MPU First-Error-Holds Latch Bypass",
        "target_file": "simulators/qemu/hw/arm/kinetis_mpu.c",
        "target_pattern": "        uint32_t sperr_bit = 1U << (MPU_CESR_SPERR_SHIFT + slave);\n        if (!(s->cesr & sperr_bit)) {",
        "mutant_replacement": "        uint32_t sperr_bit = 1U << (MPU_CESR_SPERR_SHIFT + slave);\n        if (1) { /* Overwrite latched EAR/EDR */",
        "oracle_func": "test_nc84_k64f_mpu_invariants",
        "oracle_id": "NC-84",
        "description": "Overwrites already-captured fault addresses in EARx instead of enforcing First-Error-Holds."
    },
    {
        "id": "MUT-09",
        "name": "Microchip PIC32CX PAC Permanent LOCK Bypass",
        "target_file": "simulators/qemu/hw/arm/pic32cx_sg_soc.c",
        "target_pattern": "                if (!(s->pac_locked[bank] & (1U << bit))) {",
        "mutant_replacement": "                if (1) { /* Bypass permanent lock check */",
        "oracle_func": "test_nc63_pic32cx_pac_wrctrl_lock",
        "oracle_id": "NC-63",
        "description": "Allows CLEAR key to unlock peripheral even after PERMLOCK is asserted."
    },
    {
        "id": "MUT-10",
        "name": "NXP K64F LPTMR0 PSR Gating Bypass",
        "target_file": "simulators/qemu/hw/arm/kinetis_k6x_soc.c",
        "target_pattern": "    case LPTMR_PSR_OFF:\n        /*\n         * Reference Manual §42.3.2:\n         * PSR can only be written when the LPTMR is disabled (CSR[TEN]=0).\n         * Writes to this register when the LPTMR is enabled are ignored.\n         */\n        if (!(s->lptmr_csr & 0x01)) {",
        "mutant_replacement": "    case LPTMR_PSR_OFF:\n        /*\n         * Reference Manual §42.3.2:\n         * PSR can only be written when the LPTMR is disabled (CSR[TEN]=0).\n         * Writes to this register when the LPTMR is enabled are ignored.\n         */\n        if (1) { /* Allow writing PSR while TEN=1 */",
        "oracle_func": "test_nc64_k64f_lptmr_gating",
        "oracle_id": "NC-64",
        "description": "Permits modifying prescaler settings while timer is enabled (CSR.TEN=1)."
    }
]

def run_build():
    res = subprocess.run(["ninja", "-C", BUILD_DIR, "qemu-system-arm", "qemu-system-rx"],
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    return res.returncode == 0

def revert_file(rel_path):
    subprocess.run(["git", "checkout", "--", os.path.join(ECOSYSTEM_ROOT, rel_path)],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)

def apply_mutation(rel_path, pattern, replacement):
    full_path = os.path.join(ECOSYSTEM_ROOT, rel_path)
    with open(full_path, "r", encoding="utf-8") as f:
        content = f.read()
    if pattern not in content:
        raise ValueError(f"Target pattern not found in {rel_path}!")
    mutated = content.replace(pattern, replacement, 1)
    with open(full_path, "w", encoding="utf-8") as f:
        f.write(mutated)

def main():
    print("=" * 75)
    print("      MCU SIMULATION ECOSYSTEM - SILICON MUTATION TESTING META-SUITE")
    print("      Phase V Qualification Baseline (Rigorous Defect Containment)")
    print("=" * 75)

    # 1. Baseline Verification: Ensure tree is clean
    git_status = subprocess.run(["git", "status", "--porcelain"], cwd=ECOSYSTEM_ROOT,
                                stdout=subprocess.PIPE, text=True).stdout.strip()
    # Filter out untracked files and test scripts
    modified = [line for line in git_status.splitlines() 
                if not line.startswith("??") and "verify_silicon_mutations.py" not in line and "verify_quantum_and_snapshots.py" not in line and "verify_full_demo.py" not in line]
    if modified:
        print("⚠️ Git working tree is dirty. Stashing or cleaning required before mutation run.")
        for m in modified:
            print("  ", m)
        sys.exit(1)

    print("[*] Step 1: Validating Baseline Build & Baseline Oracles...")
    if not run_build():
        print("❌ Baseline build failed! Fix compilation before running mutation tests.")
        sys.exit(1)

    # Import test functions from verify_negative_controls
    sys.path.insert(0, ECOSYSTEM_ROOT)
    import verify_negative_controls as vnc

    results = []
    total_mutants = len(MUTANTS)
    killed_count = 0

    print(f"[*] Step 2: Executing Silicon Mutation Battery ({total_mutants} Target Defects)...\n")

    for idx, m in enumerate(MUTANTS, 1):
        mid = m["id"]
        name = m["name"]
        oracle_func_name = m["oracle_func"]
        oracle_id = m["oracle_id"]
        target_file = m["target_file"]

        print(f"-----------------------------------------------------------------------")
        print(f"[{idx}/{total_mutants}] Injecting {mid}: {name}")
        print(f"    Target File: {target_file}")
        print(f"    Oracle:      {oracle_id} ({oracle_func_name})")
        print(f"    Semantics:   {m['description']}")

        outcome = "UNKNOWN"
        try:
            apply_mutation(target_file, m["target_pattern"], m["mutant_replacement"])

            # Fast incremental build
            build_ok = run_build()
            if not build_ok:
                outcome = "COMPILE_ERROR"
                print("    Build Result: COMPILE_ERROR (Mutant invalid)")
            else:
                # Reset any cached simulator outputs in verify_negative_controls
                vnc._rx66n_output_cache = None

                # Run oracle
                oracle_func = getattr(vnc, oracle_func_name)
                try:
                    passed = oracle_func()
                    if passed:
                        outcome = "SURVIVED"
                        print(f"    Oracle Result: ⚠️ SURVIVED (Oracle failed to detect mutant!)")
                    else:
                        outcome = "KILLED"
                        print(f"    Oracle Result: ✅ KILLED (Oracle detected fault)")
                        killed_count += 1
                except Exception as e:
                    # NegativeControlError / HarnessError / Exception -> Mutant trapped!
                    outcome = "KILLED"
                    print(f"    Oracle Result: ✅ KILLED (Caught via {type(e).__name__})")
                    killed_count += 1
        finally:
            revert_file(target_file)
            run_build() # Recompile back to clean state immediately
            vnc._rx66n_output_cache = None

        results.append((mid, name, oracle_id, outcome))
        print(f"    Status: {outcome}")

    # Final targeted restoration verification
    for m in MUTANTS:
        revert_file(m["target_file"])
    run_build()

    print("\n" + "=" * 75)
    print("📊 SILICON MUTATION TESTING SUMMARY REPORT:")
    print("=" * 75)
    print(f"{'ID':<8} {'Defect Name':<42} {'Oracle':<8} {'Outcome'}")
    print("-" * 75)
    for mid, name, oracle_id, outcome in results:
        status_icon = "✅" if outcome == "KILLED" else "❌"
        print(f"{mid:<8} {name:<42} {oracle_id:<8} {status_icon} {outcome}")
    print("=" * 75)

    mutation_score = (killed_count / total_mutants) * 100.0
    print(f"Total Mutants Injected:   {total_mutants}")
    print(f"Mutants Killed:           {killed_count}")
    print(f"Mutants Survived:         {total_mutants - killed_count}")
    print(f"Silicon Mutation Score:   {mutation_score:.1f}%")
    print("=" * 75)

    if mutation_score == 100.0:
        print("🎉 100% MUTATION SCORE ACHIEVED: ZERO SURVIVING MUTANTS!")
        print("   All negative control oracles proven non-tautological and sensitive to hardware defects.")
        sys.exit(0)
    else:
        print(f"⚠️ QUALIFICATION GATE FAILED: {total_mutants - killed_count} mutant(s) survived.")
        sys.exit(1)

if __name__ == "__main__":
    main()
