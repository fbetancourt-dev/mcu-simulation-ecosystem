#!/usr/bin/env python3
"""
MCU Simulation Ecosystem - Quantum Sensitivity & Snapshot Resilience Suite
Phase IV (Part 4 Qualification - Virtual Time & VM Serialization)

Tests:
1. Renode Global Time Quantum Sweeps (0.0001s, 0.001s, 0.01s):
   - Sweeps virtual time quanta to verify invariant CPU progression and absence of deadlocks.
2. QEMU Deterministic Execution (-icount shift=auto):
   - Asserts that instruction-counting virtual clock delivers 100% test completion.
3. Renode VM State Snapshot & Restore:
   - Saves machine state to disk, reloads it, and verifies register & memory continuity.

Copyright (c) 2026 Francisco Betancourt
"""

import subprocess
import socket
import time
import sys
import os

RENODE_BIN = "/home/fbetancourt/Applications/renode/renode"
QEMU_ARM   = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/simulators/qemu/build/qemu-system-arm"
REPO_ROOT  = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem"

def connect_renode(port=12395):
    for _ in range(40):
        time.sleep(0.2)
        try:
            s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            s.connect(("127.0.0.1", port))
            return s
        except Exception:
            pass
    return None

def send_renode_cmd(s, cmd_str, wait_sec=0.3, expected_prompt=None, socket_timeout=12.0):
    # Drain any leftover prompt or echo before sending the command
    s.settimeout(0.05)
    while True:
        try:
            junk = s.recv(4096)
            if not junk:
                break
        except socket.timeout:
            break

    s.sendall((cmd_str + "\n").encode("utf-8"))
    time.sleep(wait_sec)
    out = ""
    s.settimeout(socket_timeout)
    while True:
        try:
            data = s.recv(4096).decode("utf-8", errors="ignore")
            if not data:
                break
            out += data
            stripped_lines = [ln.strip() for ln in out.replace("\r", "").split("\n") if ln.strip()]
            if expected_prompt:
                if expected_prompt in out and (
                    not expected_prompt.startswith("(")
                    or (len(stripped_lines) >= 2 and stripped_lines[-1] == expected_prompt)
                ):
                    break
            elif len(stripped_lines) >= 2 and stripped_lines[-1] in ["(str710)", "(atsame70-demo)", "(frdm-k64f)", "(monitor)"]:
                break
        except socket.timeout:
            break
    return out

def test_renode_quantum_sweep(target_name, resc_relpath, port=12395):
    print(f"\n>>> [RENODE-QUANTUM] Running Quantum Sensitivity Sweep on {target_name}...")
    quanta = ["0.0001", "0.001", "0.01"]
    resc_file = os.path.join(REPO_ROOT, resc_relpath)
    results = {}

    for idx, q in enumerate(quanta):
        curr_port = port + idx
        proc = subprocess.Popen([
            RENODE_BIN,
            "--disable-gui", "--plain", "--port", str(curr_port)
        ], cwd=REPO_ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

        try:
            s = connect_renode(curr_port)
            assert s is not None, f"Could not connect to Renode on port {curr_port}"
            
            # Drain banner until initial monitor prompt
            drain_t = time.time()
            s.settimeout(0.5)
            while time.time() - drain_t < 4.0:
                try:
                    b = s.recv(4096).decode("utf-8", errors="ignore")
                    if "(monitor)" in b:
                        break
                except Exception:
                    time.sleep(0.1)
            
            # Set global quantum before loading platform
            q_out = send_renode_cmd(s, f'emulation SetGlobalQuantum "{q}"', 0.2, expected_prompt="(monitor)")
            assert "error" not in q_out.lower(), f"Failed setting quantum {q}: {q_out}"

            send_renode_cmd(s, f"s @{resc_file}", 1.0, expected_prompt="Platform loaded successfully")
            time.sleep(0.2)
            
            # Record initial execution state
            out_inst1 = send_renode_cmd(s, "sysbus.cpu ExecutedInstructions", 0.4, expected_prompt="(str710)")
            import re
            m1 = re.findall(r'0x[0-9a-fA-F]+|\b\d+\b', out_inst1)
            nums1 = [int(x, 16) if x.startswith("0x") else int(x) for x in m1 if x not in [str(curr_port), str(port), "12395"]]
            assert len(nums1) > 0, f"Failed reading initial ExecutedInstructions counter from Renode: {out_inst1}"
            inst_start = nums1[-1]

            out_pc1 = send_renode_cmd(s, "sysbus.cpu PC", 0.2, expected_prompt="(str710)")
            m_pc1 = re.search(r'0x[0-9a-fA-F]+', out_pc1)
            pc_start = m_pc1.group(0) if m_pc1 else "NONE"

            # Execute normal simulation under the configured quantum
            send_renode_cmd(s, "start", 0.4, expected_prompt="(str710)")
            time.sleep(0.4)
            send_renode_cmd(s, "pause", 0.2, expected_prompt="(str710)")

            out_inst2 = send_renode_cmd(s, "sysbus.cpu ExecutedInstructions", 0.2, expected_prompt="(str710)")
            m2 = re.findall(r'0x[0-9a-fA-F]+|\b\d+\b', out_inst2)
            nums2 = [int(x, 16) if x.startswith("0x") else int(x) for x in m2 if x not in [str(curr_port), str(port), "12395"]]
            assert len(nums2) > 0, f"Failed reading final ExecutedInstructions counter from Renode: {out_inst2}"
            inst_end = nums2[-1]

            out_pc2 = send_renode_cmd(s, "sysbus.cpu PC", 0.2)
            m_pc2 = re.search(r'0x[0-9a-fA-F]+', out_pc2)
            pc_end = m_pc2.group(0) if m_pc2 else "NONE"

            # Strict Oracle: CPU must make verified instruction progress under this quantum
            delta_inst = inst_end - inst_start
            is_active = (inst_end > 0 and delta_inst > 0)
            msg = f"Executed {delta_inst} instructions" if is_active else f"Stationary CPU (start={inst_start}, end={inst_end})"

            print(f"   Quantum {q}s: {msg} [{'OK' if is_active else 'FAIL'}]")
            results[f"quantum_{q}"] = "PASSED" if is_active else "FAILED"
        finally:
            proc.kill()
            time.sleep(0.3)

    return results

def test_renode_snapshot_restore(resc_relpath, port=12396):
    print(f"\n>>> [RENODE-SNAPSHOT] Testing SaveState & Restore Continuity...")
    proc = subprocess.Popen([
        RENODE_BIN,
        "--disable-gui", "--plain", "--port", str(port)
    ], cwd=REPO_ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

    snapshot_file = "/tmp/renode_ecosystem_test.save"
    if os.path.exists(snapshot_file):
        os.remove(snapshot_file)

    resc_file = os.path.join(REPO_ROOT, resc_relpath)

    try:
        s = connect_renode(port)
        assert s is not None, f"Could not connect to Renode on port {port}"
        s.recv(4096)

        send_renode_cmd(s, f"s @{resc_file}", 1.5, expected_prompt="Platform loaded successfully")
        time.sleep(0.2)
        send_renode_cmd(s, "start", 0.5)
        time.sleep(0.5)
        send_renode_cmd(s, "pause", 0.2)

        # Write and verify a known non-zero canary in unallocated upper SRAM (0x20008000)
        # STR710 has 64KB SRAM (0x20000000 - 0x2000FFFF); stack tops at 0x20003458.
        # Address 0x20008000 is safely within SRAM and well outside all mode stacks.
        sentinel_addr = "0x20008000"
        sentinel_val = "0xDEADBEEF"
        send_renode_cmd(s, f"sysbus WriteDoubleWord {sentinel_addr} {sentinel_val}", 0.2)
        out_ram_before = send_renode_cmd(s, f"sysbus ReadDoubleWord {sentinel_addr}", 0.2)

        import re
        out_pc_before = send_renode_cmd(s, "sysbus.cpu PC", 0.2)
        out_sp_before = send_renode_cmd(s, "sysbus.cpu SP", 0.2)
        out_inst_before = send_renode_cmd(s, "sysbus.cpu ExecutedInstructions", 0.2)

        m_pc_b = re.findall(r'0x[0-9a-fA-F]+', out_pc_before)
        m_sp_b = re.findall(r'0x[0-9a-fA-F]+', out_sp_before)
        m_inst_b = re.findall(r'0x[0-9a-fA-F]+', out_inst_before)
        m_ram_b = re.findall(r'0x[0-9a-fA-F]+', out_ram_before)

        assert len(m_pc_b) > 0, f"Failed parsing pre-snapshot PC: {out_pc_before}"
        assert len(m_sp_b) > 0, f"Failed parsing pre-snapshot SP: {out_sp_before}"
        assert len(m_inst_b) > 0, f"Failed parsing pre-snapshot ExecutedInstructions: {out_inst_before}"
        assert len(m_ram_b) > 0, f"Failed reading pre-snapshot RAM canary: {out_ram_before}"

        pc_before = m_pc_b[-1]
        sp_before = m_sp_b[-1]
        inst_before = int(m_inst_b[-1], 16)
        ram_before = m_ram_b[-1]

        assert ram_before.lower() == sentinel_val.lower(), f"Failed initializing RAM sentinel before snapshot: {ram_before}"
        print(f"   Pre-Snapshot State:  PC={pc_before}, SP={sp_before}, Inst={inst_before}, RAM[{sentinel_addr}]={ram_before}")

        save_out = send_renode_cmd(s, f"Save @{snapshot_file}", 1.5)
        assert os.path.exists(snapshot_file), f"Snapshot file was not generated by Renode! Output: {save_out}"

        # Clear emulation and verify machine destruction before reloading
        clear_out = send_renode_cmd(s, "Clear", 0.5)
        # Verify machine inventory is completely empty in Renode
        mach_cleared = send_renode_cmd(s, "mach", 0.2)
        assert "No machine selected" in mach_cleared, f"Machines still active after Clear! Output: {mach_cleared}"
        check_cleared = send_renode_cmd(s, "sysbus.cpu PC", 0.2)
        assert "No such command or device" in check_cleared, \
            f"Machine peripherals still accessible after Clear! Response: {check_cleared}"

        load_out = send_renode_cmd(s, f"Load @{snapshot_file}", 1.5, expected_prompt="(str710)")
        assert "error" not in load_out.lower(), f"Failed loading snapshot file: {load_out}"

        out_pc_after = send_renode_cmd(s, "sysbus.cpu PC", 0.2)
        out_sp_after = send_renode_cmd(s, "sysbus.cpu SP", 0.2)
        out_inst_after = send_renode_cmd(s, "sysbus.cpu ExecutedInstructions", 0.2)
        out_ram_after = send_renode_cmd(s, f"sysbus ReadDoubleWord {sentinel_addr}", 0.2)

        m_pc_a = re.findall(r'0x[0-9a-fA-F]+', out_pc_after)
        m_sp_a = re.findall(r'0x[0-9a-fA-F]+', out_sp_after)
        m_inst_a = re.findall(r'0x[0-9a-fA-F]+', out_inst_after)
        m_ram_a = re.findall(r'0x[0-9a-fA-F]+', out_ram_after)

        assert len(m_pc_a) > 0, f"Failed parsing post-restore PC: {out_pc_after}"
        assert len(m_sp_a) > 0, f"Failed parsing post-restore SP: {out_sp_after}"
        assert len(m_inst_a) > 0, f"Failed parsing post-restore ExecutedInstructions: {out_inst_after}"
        assert len(m_ram_a) > 0, f"Failed reading post-restore RAM canary: {out_ram_after}"

        pc_after = m_pc_a[-1]
        sp_after = m_sp_a[-1]
        inst_after = int(m_inst_a[-1], 16)
        ram_after = m_ram_a[-1]
        print(f"   Post-Restore State:  PC={pc_after}, SP={sp_after}, Inst={inst_after}, RAM[{sentinel_addr}]={ram_after}")

        assert pc_before != "UNKNOWN" and pc_before == pc_after, f"PC mismatch: before={pc_before}, after={pc_after}"
        assert sp_before != "UNKNOWN" and sp_before == sp_after, f"SP mismatch: before={sp_before}, after={sp_after}"
        assert inst_before > 0 and inst_before == inst_after, f"Instruction counter mismatch: before={inst_before}, after={inst_after}"
        assert ram_after.lower() == sentinel_val.lower(), f"RAM sentinel corrupted after restore! Expected={sentinel_val}, Got={ram_after}"

        # Verify Normal Execution Resumption Post-Restore
        send_renode_cmd(s, "start", 0.4)
        time.sleep(0.4)
        send_renode_cmd(s, "pause", 0.2)
        out_inst_resumed = send_renode_cmd(s, "sysbus.cpu ExecutedInstructions", 0.2)
        m_inst_r = re.findall(r'0x[0-9a-fA-F]+', out_inst_resumed)
        assert len(m_inst_r) > 0, f"Failed parsing resumed ExecutedInstructions counter from Renode: {out_inst_resumed}"
        inst_resumed = int(m_inst_r[-1], 16)

        print(f"   Post-Restore Execution Resumed: Executed {inst_resumed - inst_after} new instructions")
        assert inst_resumed > inst_after, f"CPU made zero instruction progress during normal execution post-restore! Before={inst_after}, Resumed={inst_resumed}"

        print("   Snapshot Serialization, Nonzero RAM Sentinel & Normal Execution Resume: [PASSED]")
        return True
    finally:
        proc.kill()
        if os.path.exists(snapshot_file):
            os.remove(snapshot_file)
        time.sleep(0.3)

def _run_qemu_icount_instance():
    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-icount", "shift=auto,align=off",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]
    p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        time.sleep(1.2)
        # Send a sequence of peripheral diagnostic keys including 'y' (AFEC0), 'n' (GMAC) and '5' (Power-Loss)
        for c in ["+", "t", "w", "a", "m", "g", "y", "n", "z", "4", "5"]:
            p.stdin.write(c + "\n")
            p.stdin.flush()
            time.sleep(0.15)
        time.sleep(0.8)
    finally:
        p.kill()
        stdout, _ = p.communicate()
    return stdout

def test_qemu_icount_determinism():
    print("\n>>> [QEMU-ICOUNT] Testing Deterministic Execution across Repeated Runs with -icount...")
    out1 = _run_qemu_icount_instance()
    out2 = _run_qemu_icount_instance()

    # 1. Enforce strict absence of any FAIL outputs in both runs
    assert "FAIL" not in out1, f"Run 1 contained unexpected failure: {[l for l in out1.splitlines() if 'FAIL' in l]}"
    assert "FAIL" not in out2, f"Run 2 contained unexpected failure: {[l for l in out2.splitlines() if 'FAIL' in l]}"

    # 2. Enforce explicit expected test identities and milestones
    required_milestones = [
        "[GMAC-ETHERNET] GMAC 10/100 (MII/RMII), Ring Queue & Filter: PASS",
        "[POWER-LOSS-RESILIENCE] SAME70 Dual-Bank Failover & Flash Abort Resilience: PASS",
        "[PWM0-MOTOR] 3-Phase Inverter & Emergency Shutdown: PASS",
        "[AFEC0] PGA Gain Trimming & DRDY Hardware Interlock: PASS",
        "[DACC] Dual 12-bit High-Speed Conversion: PASS"
    ]
    for m in required_milestones:
        assert m in out1, f"Run 1 missing required verified milestone: {m}"
        assert m in out2, f"Run 2 missing required verified milestone: {m}"

    # 3. Extract and enforce exact 70-event manifest match between runs (including NC-18, NC-19, NC-20, NC-40, NC-52, NC-68, and DACC Handshake)
    diag1 = [l.strip() for l in out1.splitlines() if "[PASS]" in l or ": PASS" in l]
    diag2 = [l.strip() for l in out2.splitlines() if "[PASS]" in l or ": PASS" in l]
    assert len(diag1) == 71, f"Manifest count mismatch: expected 71 events, got {len(diag1)}"
    assert diag1 == diag2, f"Non-deterministic execution sequence between runs!\nDiff: {set(diag1) ^ set(diag2)}"

    # 4. Enforce fixed expected subsystem manifest coverage across both runs
    expected_subsystems = [
        "[PWM0-MOTOR]", "[AFEC0]", "[GMAC-ETHERNET]", "[POWER-LOSS-RESILIENCE]",
        "[DACC]", "MCAN0", "QSPI", "[CRYPTO-QDEC]", "[MULTI-MASTER-STRESS]", "[PACKET-FUZZING]"
    ]
    for sub in expected_subsystems:
        assert any(sub in line for line in diag1), f"Run 1 missing subsystem in manifest: {sub}"
        assert any(sub in line for line in diag2), f"Run 2 missing subsystem in manifest: {sub}"

    print(f"   Run 1 Verified Milestones: {len(diag1)} | Run 2 Verified Milestones: {len(diag2)} (100% Sequence & Content Match across 71 Events)")
    print("   QEMU -icount Deterministic Clock Progression & Output Repeatability: [PASSED]")
    return True

def main():
    print("=" * 70)
    print("      MCU SIMULATION ECOSYSTEM - QUANTUM & SNAPSHOT RESILIENCE SUITE")
    print("      Phase IV Qualification (Virtual Time & VM Serialization)")
    print("=" * 70)

    resc_same70 = "demos/atsame70q21b_demo/atsame70q21b_demo.resc"
    resc_k64f   = "demos/frdm_k64f_demo/frdm_k64f_demo.resc"
    resc_str710 = "demos/str710_demo/str710_demo.resc"

    all_passed = True
    results = {}

    # 1. Renode Quantum Sweeps (Target: STR710 with native instruction execution counter)
    try:
        r_str710 = test_renode_quantum_sweep("STR710", resc_str710, 12395)
        results["renode_quantum_str710"] = r_str710
        if any(v != "PASSED" for v in r_str710.values()):
            all_passed = False
    except Exception as e:
        print(f"❌ Renode Quantum Sweep STR710 Exception: {e}")
        all_passed = False

    # 2. Renode Snapshot Restore
    try:
        results["renode_snapshot_restore"] = "PASSED" if test_renode_snapshot_restore(resc_str710, 12397) else "FAILED"
    except Exception as e:
        print(f"❌ Renode Snapshot Exception: {e}")
        results["renode_snapshot_restore"] = f"FAILED: {e}"
        all_passed = False

    # 3. QEMU icount Determinism
    try:
        results["qemu_icount_determinism"] = "PASSED" if test_qemu_icount_determinism() else "FAILED"
    except Exception as e:
        print(f"❌ QEMU icount Exception: {e}")
        results["qemu_icount_determinism"] = f"FAILED: {e}"
        all_passed = False

    print("\n" + "=" * 70)
    print("📊 VIRTUAL TIME & SNAPSHOT RESILIENCE SUMMARY:")
    print("=" * 70)
    for test, res in results.items():
        print(f" - {test:<35}: {res}")

    print("=" * 70)
    if all_passed:
        print("🎉 ALL QUANTUM SWEEPS & SNAPSHOT RESILIENCE TESTS PASSED (TOOL QUALIFICATION BASELINE VERIFIED)!")
        sys.exit(0)
    else:
        print("⚠️ VIRTUAL TIME OR SNAPSHOT VERIFICATION FAILED.")
        sys.exit(1)

if __name__ == "__main__":
    main()
