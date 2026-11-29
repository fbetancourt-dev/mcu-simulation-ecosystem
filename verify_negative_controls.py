#!/usr/bin/env python3
"""
MCU Simulation Ecosystem - Negative Controls & Credibility Gate Suite
Part of Phase IV Qualification

Validates that test harnesses, firmware state machines, and hardware models
actively detect failures rather than producing blind false-positive 'PASS' outcomes.

Negative Controls Evaluated:
1. Negative Control NC-1 (ATSAME70 Dual-Bank Corrupted Plane Rejection):
   - Injects corrupted CRC / signatures into both flash planes;
   - Asserts that the bootloader refuses swap, latches validation failure, and aborts.
2. Negative Control NC-2 (NXP K64F Malformed Command & Framing Rejection):
   - Injects illegal control tokens and invalid commands;
   - Asserts that the parser rejects illegal input and does NOT emit false test pass banners.
3. Negative Control NC-3 (ST STR710 C_CAN AckError Detection without False Positives):
   - Verifies that unacknowledged transmissions accurately log CAN_SR.LEC=0x03 (AckError)
     and do not claim message delivery success.
4. Negative Control NC-4 (RX66N Stack & Boundary Violation Trap):
   - Asserts that ISP vs USP stack separation and MPU boundary checks catch
     unauthorized memory operations.

Copyright (c) 2026 Francisco Betancourt
"""

import subprocess
import time
import sys
import os
import threading
import socket

class NegativeControlError(Exception):
    """Raised when a negative control fails to exhibit expected rejection behavior."""
    pass

class HarnessExecutionError(Exception):
    """Raised when an emulator execution fails, times out, or produces invalid output."""
    pass

def require_in_stdout(needle, haystack, err_msg):
    if not haystack:
        raise NegativeControlError(f"Empty stdout received! Expected: {needle}")
    if "[FAIL]" in haystack:
        raise NegativeControlError(f"Fatal [FAIL] marker detected in stdout! Detail: {err_msg}")
    if needle not in haystack:
        raise NegativeControlError(err_msg)

def require_not_in_stdout(needle, haystack, err_msg):
    if needle in haystack:
        raise NegativeControlError(err_msg)

def run_qemu_interactive(cmd, input_payload=None, timeout=6.0, wait_after_write=1.0, wait_before_write=0.5):
    """
    Robust QEMU execution harness:
    - Concurrent thread-safe reading of stdout and stderr
    - Explicit monotonic deadline timeout
    - Guaranteed cleanup (terminate -> wait -> kill)
    - Rejects premature empty outputs and failure codes
    """
    p = subprocess.Popen(cmd, stdin=subprocess.PIPE if input_payload else None, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    
    stdout_chunks = []
    stderr_chunks = []
    
    def read_pipe(pipe, chunks):
        try:
            for l in pipe:
                chunks.append(l)
        except Exception:
            pass
        finally:
            pipe.close()

    t_out = threading.Thread(target=read_pipe, args=(p.stdout, stdout_chunks), daemon=True)
    t_err = threading.Thread(target=read_pipe, args=(p.stderr, stderr_chunks), daemon=True)
    t_out.start()
    t_err.start()

    start_time = time.monotonic()
    try:
        if input_payload:
            if wait_before_write > 0:
                time.sleep(wait_before_write)
            p.stdin.write(input_payload)
            p.stdin.flush()
            if wait_after_write > 0:
                time.sleep(wait_after_write)
        while time.monotonic() - start_time < timeout:
            if p.poll() is not None:
                break
            time.sleep(0.05)
    finally:
        if p.poll() is None:
            p.terminate()
            try:
                p.wait(timeout=1.0)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait(timeout=1.0)
                
        t_out.join(timeout=1.0)
        t_err.join(timeout=1.0)

    stdout_str = "".join(stdout_chunks)
    stderr_str = "".join(stderr_chunks)
    
    if not stdout_str and not stderr_str:
        raise HarnessExecutionError("Emulator produced completely empty output (zero stdout and zero stderr)!")
    if not stdout_str:
        raise HarnessExecutionError(f"Emulator produced zero stdout! Stderr: {stderr_str}")
    if p.returncode not in (0, None, -15, -9, 143, 137):  # normal exit or SIGTERM/SIGKILL
        raise HarnessExecutionError(f"Emulator exited with unexpected error code: {p.returncode}! Stderr: {stderr_str}")
        
    return stdout_str, stderr_str

QEMU_ARM = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/simulators/qemu/build/qemu-system-arm"
QEMU_RX  = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/simulators/qemu/build/qemu-system-rx"

def test_nc1_same70_checksum_rejection():
    print("----------------------------------------------------------------------")
    print(">>> [NC-1] ATSAME70: Verifying Corrupted Flash Plane Swap Rejection...")
    print("    (Note: GPNVM2 dual-bank selection is a software bootloader convention)")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    # Send '5' (Power-Loss / Flash Abort test)
    # Then send illegal command '?'
    stdout, _ = run_qemu_interactive(cmd, input_payload="5\n?\n", timeout=6.0, wait_before_write=0.8, wait_after_write=1.0)

    # The firmware must report that corrupted plane signature caused swap to be blocked
    require_in_stdout("Plane 1 Checksum Mismatch -> GPNVM2 Swap Blocked [PASS]", stdout, "[NC-1 FAILED] Firmware failed to reject corrupted plane signature!")
    require_in_stdout("Active Boot Retained in Golden Plane 0", stdout, "[NC-1 FAILED] Firmware failed to maintain Golden Plane 0 active!")
    
    # Assert that an unmapped command does NOT trigger a false peripheral PASS
    require_not_in_stdout("[UNMAPPED-COMMAND] PASS", stdout, "[NC-1 FAILED] False positive detected for non-existent command!")

    print("✅ [NC-1 PASS] ATSAME70 properly rejected corrupted plane swap and unmapped input.")
    return True

def test_nc2_k64f_malformed_command_rejection():
    print("----------------------------------------------------------------------")
    print(">>> [NC-2] NXP K64F: Verifying Malformed Command & Fault Containment...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="4\nX\n", timeout=8.0, wait_before_write=1.5, wait_after_write=1.5)

    # Verify that malformed packet was discarded rather than parsed as good frame
    require_in_stdout("Frame Discarded Safely [PASS]", stdout, "[NC-2 FAILED] K64F did not discard corrupt frame!")
    require_in_stdout("BD_STAT_STALL", stdout, "[NC-2 FAILED] USB-FS did not issue STALL handshake on truncated packet!")
    require_not_in_stdout("[RANDOM-PERIPHERAL] PASS", stdout, "[NC-2 FAILED] False positive detected for random command!")

    print("✅ [NC-2 PASS] K64F cleanly contained malformed packets and rejected invalid inputs.")
    return True

def test_nc3_str710_can_ackerror_latching():
    print("----------------------------------------------------------------------")
    print(">>> [NC-3] ST STR710: Verifying C_CAN AckError Detection & Negative Latches...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "str710-eval",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="4\n5\n", timeout=6.0, wait_before_write=0.5, wait_after_write=1.0)

    # Verify that CAN_SR.LEC accurately latches 0x03 (AckError)
    require_in_stdout("CAN_SR.LEC=0x03 (AckError) Logged [PASS]", stdout, "[NC-3 FAILED] STR710 did not latch CAN AckError!")
    # Verify that corrupted bank 1 was reverted to safe table
    require_in_stdout("Checksum Failure Logged -> Reverted to Bank 0 Safe Table [PASS]", stdout, "[NC-3 FAILED] STR710 did not revert corrupted bank to safe table!")

    print("✅ [NC-3 PASS] STR710 successfully demonstrated AckError latching and fail-safe rollback.")
    return True

_rx66n_output_cache = None

def _get_rx66n_output():
    global _rx66n_output_cache
    if _rx66n_output_cache is None:
        cmd = [
            QEMU_RX,
            "-M", "target-board-rx66n",
            "-bios", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/rx66n_blinky/build/rx66n_blinky.bin",
            "-nographic"
        ]
        stdout, _ = run_qemu_interactive(cmd, timeout=6.0, wait_after_write=1.0)
        _rx66n_output_cache = stdout
    return _rx66n_output_cache

def test_nc4_rx66n_hardware_boundary_checks():
    print("----------------------------------------------------------------------")
    print(">>> [NC-4] Renesas RX66N: Verifying Hardware Boundary & Dual-Bank Safety...")
    print("----------------------------------------------------------------------")

    stdout = _get_rx66n_output()

    # Verify that MPU separation and corrupted BGO write safely abort swap
    require_in_stdout("Bank 1 CRC32 Invalid -> FBKSEL Bank Swap Blocked [PASS]", stdout, "[NC-4 FAILED] RX66N failed to block bank swap on CRC failure!")
    require_in_stdout("Stack Selection:    ISP (Interrupt) vs USP (User) Stack Pointer Separation [PASS]", stdout, "[NC-4 FAILED] RX66N did not enforce ISP/USP stack separation!")

    print("✅ [NC-4 PASS] RX66N verified hardware boundary separation and flash swap protection.")
    return True

def test_nc9_rx66n_dtcer_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-9] Renesas RX66N: Verifying ICU DTCER Transfer Gating...")
    print("----------------------------------------------------------------------")
    stdout = _get_rx66n_output()
    require_in_stdout("NC-9 ICU DTCER Gating:  Disabled DTCER(27)=0 Blocked Unarmed Transfer [PASS]", stdout, "[NC-9 FAILED] RX66N failed to block DTC transfer when DTCER(27)=0!")
    print("✅ [NC-9 PASS] RX66N properly gated DTC transfer when DTCER was unarmed.")
    return True

def test_nc10_rx66n_dtc_descriptor_fault():
    print("----------------------------------------------------------------------")
    print(">>> [NC-10] Renesas RX66N: Verifying DTC NULL Descriptor Fault Containment...")
    print("----------------------------------------------------------------------")
    stdout = _get_rx66n_output()
    require_in_stdout("NC-10 DTC Fault Trap:   NULL Vector Descriptor Aborted Gracefully [PASS]", stdout, "[NC-10 FAILED] RX66N DTC failed to safely contain NULL vector descriptor!")
    print("✅ [NC-10 PASS] RX66N DTC safely aborted transfer on NULL descriptor without memory corruption.")
    return True

def test_nc11_rx66n_dtc_irq_clear():
    print("----------------------------------------------------------------------")
    print(">>> [NC-11] Renesas RX66N: Verifying DTC Completion Clears ICU IR Flag...")
    print("----------------------------------------------------------------------")
    stdout = _get_rx66n_output()
    require_in_stdout("NC-11 DTC IRQ Clear:    ICU_IR(27)=0 Cleared by DTC Transfer (Zero Spurious IRQ) [PASS]", stdout, "[NC-11 FAILED] RX66N DTC failed to clear ICU_IR flag on completion!")
    print("✅ [NC-11 PASS] RX66N DTC automatically cleared ICU_IR request flag preventing spurious CPU IRQs.")
    return True

def test_nc12_rx66n_elc_isolation():
    print("----------------------------------------------------------------------")
    print(">>> [NC-12] Renesas RX66N: Verifying ELC Global Disable Isolation...")
    print("----------------------------------------------------------------------")
    stdout = _get_rx66n_output()
    require_in_stdout("NC-12 ELC Isolation:    ELCR.ELCON=0 Blocked Autonomous Trigger (ADDR0=0x0000) [PASS]", stdout, "[NC-12 FAILED] RX66N ELC failed to block event when ELCR.ELCON=0!")
    print("✅ [NC-12 PASS] RX66N ELC properly isolated autonomous trigger when globally disabled.")
    return True

def test_nc16_rx66n_poe3_autonomous_trip():
    print("----------------------------------------------------------------------")
    print(">>> [NC-16] Renesas RX66N: Verifying POE3 Autonomous PWM Cutoff Under Masked IRQs...")
    print("----------------------------------------------------------------------")
    stdout = _get_rx66n_output()
    require_in_stdout("NC-16 POE3 Auto-Trip:   PWM Outputs Killed Under Masked CPU IRQs [PASS]", stdout, "[NC-16 FAILED] RX66N POE3 failed to cut off PWM outputs autonomously under masked CPU IRQs!")
    print("✅ [NC-16 PASS] RX66N POE3 killed PWM outputs autonomously without CPU/ISR latency.")
    return True

def test_nc17_rx66n_poe3_premature_recovery_lock():
    print("----------------------------------------------------------------------")
    print(">>> [NC-17] Renesas RX66N: Verifying POE3 Premature Recovery Hardware Interlock...")
    print("----------------------------------------------------------------------")
    stdout = _get_rx66n_output()
    require_in_stdout("NC-17 POE3 Fault Lock:  Outputs Blocked from Premature Recovery While Fault Active [PASS]", stdout, "[NC-17 FAILED] RX66N POE3 failed to lock out premature output recovery while fault input persisted!")
    print("✅ [NC-17 PASS] RX66N POE3 blocked premature recovery and retained Hi-Z while fault condition persisted.")
    return True

def test_nc5_clock_gating_containment():
    print("----------------------------------------------------------------------")
    print(">>> [NC-5] NXP K64F: Verifying Peripheral Clock Gating MMIO Containment...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="5\n", timeout=6.0, wait_before_write=0.5, wait_after_write=1.0)

    # Verify that SIM_SCGC6 clock gating correctly isolated unclocked MMIO accesses
    require_in_stdout("NC-5 Clock Gating:      SIM_SCGC6 Gating Isolated Unclocked MMIO [PASS]", stdout, "[NC-5 FAILED] K64F clock gating containment failed!")

    print("✅ [NC-5 PASS] K64F clock gating successfully isolated unclocked MMIO without system corruption.")
    return True

def test_nc6_dma_abort_containment():
    print("----------------------------------------------------------------------")
    print(">>> [NC-6] NXP K64F: Verifying Mid-Transfer Abort & eDMA Reset Containment...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="5\n", timeout=6.0, wait_before_write=0.5, wait_after_write=1.0)

    # Verify that in-flight eDMA abort was contained safely without memory overrun
    require_in_stdout("NC-6 eDMA Abort:        DMA_CR.HALT Contained In-Flight Transfer [PASS]", stdout, "[NC-6 FAILED] K64F eDMA abort containment failed!")

    print("✅ [NC-6 PASS] K64F eDMA abort cleanly halted in-flight transfer with zero memory runaway.")
    return True

def test_nc8_bus_fault_containment():
    print("----------------------------------------------------------------------")
    print(">>> [NC-8] NXP K64F: Verifying Illegal Memory / Bus Fault DMA Trap...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="5\n", timeout=6.0, wait_before_write=0.5, wait_after_write=1.0)

    # Verify that illegal unmapped DMA access was trapped by DMA_ES.VLD+SBE
    require_in_stdout("NC-8 Bus Fault Trap:    DMA_ES.VLD+SBE Captured Illegal Access [PASS]", stdout, "[NC-8 FAILED] K64F eDMA failed to trap illegal bus fault access!")

    print("✅ [NC-8 PASS] K64F eDMA cleanly trapped unmapped bus access in DMA_ES with zero runaway.")
    return True

def test_nc14_k64f_rnga_underflow_latching():
    print("----------------------------------------------------------------------")
    print(">>> [NC-14] NXP K64F: Verifying RNGA Output Underflow & Error Latching...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="5\n", timeout=6.0, wait_before_write=0.5, wait_after_write=1.0)

    # Verify that RNGA_SR.ORU+ERRI was latched when reading from empty FIFO
    require_in_stdout("NC-14 RNGA Underflow:   RNGA_SR.ORU+ERRI Latched on Underflow [PASS]", stdout, "[NC-14 FAILED] K64F RNGA failed to latch underflow error flags!")

    print("✅ [NC-14 PASS] K64F RNGA cleanly trapped FIFO underflow in RNGA_SR without corrupting generator.")
    return True

def test_nc7_same70_cache_coherency():
    print("----------------------------------------------------------------------")
    print(">>> [NC-7] ATSAME70: Verifying D-Cache Coherency & DMA Invalidation...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="5\n", timeout=6.0, wait_before_write=0.8, wait_after_write=1.0)

    # The firmware must report that NC-7 cache coherency barrier is enforced
    require_in_stdout("NC-7 Cache Coherency:   D-Cache Invalidate Barrier Enforced on DMA Buffers [PASS]", stdout, "[NC-7 FAILED] ATSAME70 failed to assert cache coherency barrier on DMA buffers!")

    print("✅ [NC-7 PASS] ATSAME70 properly asserted D-Cache invalidation barrier for DMA buffer integrity.")
    return True

def test_nc13_same70_icm_tamper_detection():
    print("----------------------------------------------------------------------")
    print(">>> [NC-13] ATSAME70: Verifying ICM Autonomous SHA-256 Tamper Latching...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="g\n", timeout=6.0, wait_before_write=0.8, wait_after_write=1.0)

    # The firmware must report that NC-13 ICM tamper detection latched RDM0 mismatch
    require_in_stdout("NC-13 ICM Tamper Check:    RDM0 Mismatch Latched on Memory Tamper [PASS]", stdout, "[NC-13 FAILED] ATSAME70 ICM failed to detect memory tampering!")
    require_in_stdout("Digest Signature:  Memory Region SHA-256 Validated (Digest Match) [PASS]", stdout, "[NC-13 FAILED] ATSAME70 ICM failed to validate matching digest!")

    print("✅ [NC-13 PASS] ATSAME70 ICM cleanly detected memory tampering and latched RDM0 mismatch.")
    return True

def test_nc15_k64f_ewm_early_refresh_trap():
    print("----------------------------------------------------------------------")
    print(">>> [NC-15] NXP K64F: Verifying EWM Out-of-Window Early Refresh Trap...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="5\n", timeout=6.0, wait_before_write=0.5, wait_after_write=1.0)

    # Verify that EWM early refresh (0xB4 -> 0x2C when counter < CMPL) trapped immediately
    require_in_stdout("NC-15 EWM Early Trap:   Out-of-Window Refresh Triggered Fault Trap [PASS]", stdout, "[NC-15 FAILED] K64F EWM failed to trap out-of-window early service!")

    print("✅ [NC-15 PASS] K64F EWM cleanly trapped early refresh violation prior to timeout.")
    return True

def test_nc18_same70_dcache_stale_rx():
    print("----------------------------------------------------------------------")
    print(">>> [NC-18] ATSAME70: Verifying D-Cache Stale RX Buffer Read Latching...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="n\n", timeout=6.0, wait_before_write=0.8, wait_after_write=1.2)

    require_in_stdout("NC-18 D-Cache Stale RX: Stale Cached Buffer Trapped; Invalidation Restored Fresh DMA Data [PASS]", stdout, "[NC-18 FAILED] ATSAME70 failed to trap stale RX cache read or verify invalidation!")

    print("✅ [NC-18 PASS] ATSAME70 cleanly trapped un-invalidated stale RX read and verified invalidation.")
    return True

def test_nc19_same70_dcache_dirty_tx():
    print("----------------------------------------------------------------------")
    print(">>> [NC-19] ATSAME70: Verifying D-Cache Dirty TX Memory Flush Barrier...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="n\n", timeout=6.0, wait_before_write=0.8, wait_after_write=1.2)

    require_in_stdout("NC-19 D-Cache Dirty TX: Uncleaned SRAM Stale Read Trapped; Clean Barrier Flushed Valid Payload [PASS]", stdout, "[NC-19 FAILED] ATSAME70 failed to trap uncleaned TX buffer read or verify clean flush!")

    print("✅ [NC-19 PASS] ATSAME70 cleanly trapped DMA read of dirty uncleaned buffer and verified flush.")
    return True

def test_nc20_same70_gmac_ring_wrap():
    print("----------------------------------------------------------------------")
    print(">>> [NC-20] ATSAME70: Verifying GMAC Ring Wrap & UBR Backpressure...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="n\n", timeout=6.0, wait_before_write=0.8, wait_after_write=1.2)

    require_in_stdout("NC-20 GMAC Ring Wrap:   2 Full Laps Completed; UBR Backpressure Latched Without Overrun [PASS]", stdout, "[NC-20 FAILED] ATSAME70 GMAC failed to handle ring wrap or latch UBR backpressure!")

    print("✅ [NC-20 PASS] ATSAME70 GMAC cleanly completed 2 ring laps and trapped UBR backpressure.")
    return True

def test_nc21_str710_apb_clock_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-21] ST STR710: Verifying APB Clock Gating on TIM0...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "str710-eval",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="e\n", timeout=6.0, wait_before_write=0.5, wait_after_write=0.8)

    require_in_stdout("NC-21 APB Clock Gating: TIM0 Suspended & Resumed Cleanly Without State Drift [PASS]", stdout, "[NC-21 FAILED] STR710 failed to halt/resume TIM0 without state drift under APB2_CKDIS!")

    print("✅ [NC-21 PASS] STR710 cleanly verified APB clock gating on TIM0.")
    return True

def test_nc22_str710_rtc_standby_wakeup():
    print("----------------------------------------------------------------------")
    print(">>> [NC-22] ST STR710: Verifying RTC Standby Wakeup Vector & Reset Latch...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "str710-eval",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="7\n", timeout=6.0, wait_before_write=0.5, wait_after_write=1.0)

    require_in_stdout("[RTC-WAKEUP] STR710 Resumed from STANDBY via RTC Alarm Vector [PASS]", stdout, "[NC-22 FAILED] STR710 did not wake from STANDBY via RTC alarm!")
    require_in_stdout("NC-22 RTC Standby Wake-up: Reset Vector Latched with Backup Retention [PASS]", stdout, "[NC-22 FAILED] STR710 did not latch RCCU_CFR=0x00008088 reset vector!")

    print("✅ [NC-22 PASS] STR710 cleanly verified STANDBY mode RTC alarm wake-up vector and register retention.")
    return True

def test_nc23_k64f_flexcan_acceptance_filters():
    print("----------------------------------------------------------------------")
    print(">>> [NC-23] NXP K64F/K66F: Verifying FlexCAN Acceptance Filter Rejection...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="c\n", timeout=6.0, wait_before_write=0.5, wait_after_write=0.8)

    require_in_stdout("NC-23 FlexCAN Acceptance Filter: Mismatched IDs Rejected & Masked Ranges Enforced [PASS]", stdout, "[NC-23 FAILED] FlexCAN failed to reject mismatched ID or enforce acceptance masks!")

    print("✅ [NC-23 PASS] NXP K64F/K66F properly rejected mismatched IDs and enforced filter masks.")
    return True

def test_nc24_k64f_flexcan_overrun_and_lock():
    print("----------------------------------------------------------------------")
    print(">>> [NC-24] NXP K64F/K66F: Verifying Mailbox Overrun & Read Lock Integrity...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="c\n", timeout=6.0, wait_before_write=0.5, wait_after_write=0.8)

    require_in_stdout("NC-24 FlexCAN Overrun & Lock: OVERRUN Latched & CPU Read Lock Protected Buffer [PASS]", stdout, "[NC-24 FAILED] FlexCAN failed to latch OVERRUN or protect buffer during CPU read lock!")

    print("✅ [NC-24 PASS] NXP K64F/K66F properly latched OVERRUN code and preserved buffer under read lock.")
    return True

def _run_enet_ptp_check(machine, elf_path):
    cmd = [
        QEMU_ARM,
        "-M", machine,
        "-kernel", elf_path,
        "-nographic"
    ]
    stdout_buf = []
    stderr_buf = []
    p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    
    def read_stream(stream, buf):
        try:
            for line in stream:
                buf.append(line)
        except Exception:
            pass
        finally:
            stream.close()

    t_out = threading.Thread(target=read_stream, args=(p.stdout, stdout_buf), daemon=True)
    t_err = threading.Thread(target=read_stream, args=(p.stderr, stderr_buf), daemon=True)
    t_out.start()
    t_err.start()

    start_t = time.monotonic()
    try:
        # Readiness detection: wait for prompt/banner
        while time.monotonic() - start_t < 4.0:
            if any("Help Menu" in l for l in stdout_buf) or any("FRDM>" in l for l in stdout_buf):
                break
            time.sleep(0.05)
        time.sleep(0.3)

        p.stdin.write("n\n")
        p.stdin.flush()

        # Collect output until completion marker or timeout
        start_t = time.monotonic()
        while time.monotonic() - start_t < 5.0:
            if any("[ETHERNET-MAC]" in l for l in stdout_buf):
                break
            time.sleep(0.05)
        time.sleep(0.5)
    finally:
        if p.poll() is None:
            p.terminate()
            try:
                p.wait(timeout=1.0)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait(timeout=1.0)
        t_out.join(timeout=1.0)
        t_err.join(timeout=1.0)

    out_str = "".join(stdout_buf)
    err_str = "".join(stderr_buf)
    if not out_str:
        raise HarnessExecutionError(f"PTP check produced zero stdout! Stderr: {err_str}")
    return out_str

def test_nc25_k64f_enet_ptp_clock_isolation():
    print("----------------------------------------------------------------------")
    print(">>> [NC-25] NXP K64F/K66F: ENET IEEE 1588 PTP Clock Isolation & Scaling...")
    print("----------------------------------------------------------------------")

    # Evaluate on K64F
    out_k64 = _run_enet_ptp_check("frdm-k64f", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf")
    require_in_stdout("NC-25 ENET PTP Clock: Virtual Time Determinism & Frequency Scaling [PASS]", out_k64, f"[NC-25 FAILED on K64F]\n{out_k64}")

    # Evaluate on K66F
    out_k66 = _run_enet_ptp_check("mk66fn2m0", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k66f_demo/build/frdm_k66f_demo.elf")
    require_in_stdout("NC-25 ENET PTP Clock: Virtual Time Determinism & Frequency Scaling [PASS]", out_k66, f"[NC-25 FAILED on K66F]\n{out_k66}")

    print("✅ [NC-25 PASS] NXP K64F & K66F ENET PTP Clock isolated from host jitter, scaled rate and rejected false triggers.")
    return True

def test_nc26_k64f_enet_ptp_timestamp_capture():
    print("----------------------------------------------------------------------")
    print(">>> [NC-26] NXP K64F/K66F: ENET PTP Enhanced Descriptors & Rollover...")
    print("----------------------------------------------------------------------")

    # Evaluate on K64F
    out_k64 = _run_enet_ptp_check("frdm-k64f", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf")
    require_in_stdout("NC-26 ENET PTP Timestamps: Enhanced Descriptor Capture & Rollover Integrity [PASS]", out_k64, f"[NC-26 FAILED on K64F]\n{out_k64}")

    # Evaluate on K66F
    out_k66 = _run_enet_ptp_check("mk66fn2m0", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k66f_demo/build/frdm_k66f_demo.elf")
    require_in_stdout("NC-26 ENET PTP Timestamps: Enhanced Descriptor Capture & Rollover Integrity [PASS]", out_k66, f"[NC-26 FAILED on K66F]\n{out_k66}")

    print("✅ [NC-26 PASS] NXP K64F & K66F ENET captured 32-byte BD timestamps, enforced TS flags and handled ATPER rollover.")
    return True

def test_nc27_rx66n_usbf_ep0_stall_recovery():
    print("----------------------------------------------------------------------")
    print(">>> [NC-27] Renesas RX66N: USB-FS EP0 Malformed SETUP & STALL Recovery...")
    print("----------------------------------------------------------------------")
    stdout = _get_rx66n_output()
    require_in_stdout("NC-27 USB-FS Control Pipe: Malformed SETUP Rejection & STALL Recovery [PASS]", stdout, "[NC-27 FAILED] RX66N USB-FS EP0 failed to reject malformed SETUP or recover after STALL!")
    print("✅ [NC-27 PASS] RX66N USB-FS EP0 correctly rejected invalid requests, latched STALL and recovered cleanly.")
    return True

def test_nc28_rx66n_usbf_pipe_boundary_enforcement():
    print("----------------------------------------------------------------------")
    print(">>> [NC-28] Renesas RX66N: USB-FS Auxiliary Pipe Boundary & Capacity Enforcement...")
    print("----------------------------------------------------------------------")
    stdout = _get_rx66n_output()
    require_in_stdout("NC-28 USB-FS Auxiliary Pipes: Boundary Isolation & Capacity Enforcement [PASS]", stdout, "[NC-28 FAILED] RX66N USB-FS failed to enforce pipe capabilities or FIFO boundaries!")
    print("✅ [NC-28 PASS] RX66N USB-FS enforced hardware pipe capabilities, clamped MXPS and isolated FIFO boundaries.")
    return True

def test_nc29_pic32cx_negative_controls():
    print("----------------------------------------------------------------------")
    print(">>> [NC-29] Microchip PIC32CX1025SG: DID Trap, NVMCTRL & QSPI Protection...")
    print("----------------------------------------------------------------------")
    qemu_bin = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/simulators/qemu/build/qemu-system-arm"
    kernel_elf = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/pic32cx_demo/build/verify_full_pic32cx.elf"
    cmd = [
        qemu_bin,
        "-M", "pic32cx-sg41-cult",
        "-kernel", kernel_elf,
        "-nographic"
    ]
    stdout, stderr = run_qemu_interactive(cmd, timeout=3.0)
    require_in_stdout("[NC-PIC32CX-01] DID Trap (Refuse SAMD51/SAME54): [PASS]", stdout, "NC-PIC32CX-01 failed")
    require_in_stdout("[NC-PIC32CX-02] NVMCTRL Unkeyed Lockout: [PASS]", stdout, "NC-PIC32CX-02 failed")
    require_in_stdout("[NC-PIC32CX-03] QSPI Realization Integrity: [PASS]", stdout, "NC-PIC32CX-03 failed")
    require_in_stdout("[NC-PIC32CX-04] SRAM Boundary Check (256KB limit): [PASS]", stdout, "NC-PIC32CX-04 failed")
    require_in_stdout("[NC-PIC32CX-05] WDT Unkeyed Service Rejection: [PASS]", stdout, "NC-PIC32CX-05 failed")
    require_in_stdout("[NC-PIC32CX-06] GMAC Queue Descriptor Alignment: [PASS]", stdout, "NC-PIC32CX-06 failed")
    require_in_stdout(">>> ALL PIC32CX1025SG TESTS AND NEGATIVE CONTROLS PASSED <<<", stdout, "Master PASS failed")
    print("✅ [NC-29 PASS] PIC32CX1025SG DID Trap, NVMCTRL Lockout, QSPI Window, GMAC Descriptor & SRAM Boundary Enforcement OK.")
    return True

def test_nc30_dma_flash_write_containment():
    print("----------------------------------------------------------------------")
    print(">>> [NC-30] NXP K64F: Verifying DMA Destination Bus Error on Flash Memory...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="5\n", timeout=6.0, wait_before_write=0.5, wait_after_write=1.0)

    require_in_stdout("NC-30 Flash Write Trap:    DMA_ES.VLD+DBE Captured Flash Write [PASS]", stdout, "[NC-30 FAILED] K64F eDMA failed to trap direct Flash write access!")

    print("✅ [NC-30 PASS] K64F eDMA cleanly trapped direct Flash write in DMA_ES with DBE & zero runaway.")
    return True

def test_nc31_wfi_masked_wakeup():
    print("----------------------------------------------------------------------")
    print(">>> [NC-31] Cortex-M: Verifying WFI/WFE Wakeup with Masked PRIMASK=1 & SEVONPEND...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="5\n", timeout=6.0, wait_before_write=0.5, wait_after_write=1.0)

    require_in_stdout("NC-31 WFI Masked Wakeup:   WFI/WFE Escaped with PRIMASK=1 [PASS]", stdout, "[NC-31 FAILED] Core deadlocked in WFI/WFE or falsely trapped masked IRQ!")

    print("✅ [NC-31 PASS] Core cleanly escaped WFI/WFE under PRIMASK=1 & consumed SEVONPEND without vector runaway.")
    return True

def test_nc32_descriptor_alignment():
    print("----------------------------------------------------------------------")
    print(">>> [NC-32] Network & DMA: Verifying Buffer Descriptor 8-Byte Alignment Enforcement...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="5\n", timeout=7.0, wait_before_write=1.0, wait_after_write=1.2)

    require_in_stdout("NC-32 Descriptor Align:    Buffer Ring Pointer Masked [2:0] [PASS]", stdout, "[NC-32 FAILED] Hardware failed to clamp unaligned descriptor pointer!")

    print("✅ [NC-32 PASS] Hardware cleanly masked low bits [2:0] enforcing strict 8-byte descriptor alignment.")
    return True

def test_nc33_edma_mloff_stride():
    print("----------------------------------------------------------------------")
    print(">>> [NC-33] NXP K64F/K66F: Verifying eDMA Minor Loop Signed MLOFF Stride...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="5\n", timeout=7.0, wait_before_write=1.0, wait_after_write=1.2)

    require_in_stdout("NC-33 eDMA Minor Loop:     Signed MLOFF Offset Enforced Circular Stride [PASS]", stdout, "[NC-33 FAILED] eDMA engine failed to apply signed MLOFF offset or suffered address runaway!")

    print("✅ [NC-33 PASS] eDMA engine decoded DMLOE/SMLOE and accurately accumulated signed 20-bit MLOFF.")
    return True

def test_nc34_same70_wdt_write_once():
    print("----------------------------------------------------------------------")
    print(">>> [NC-34] ATSAME70: Verifying WDT Boot-Enable & Write-Once-After-Reset Lockout...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="o\n", timeout=6.0, wait_before_write=0.5, wait_after_write=1.0)

    require_in_stdout("NC-34 WDT Write-Once:      WDT_MR Enforced Write-Once Lockout [PASS]", stdout, "[NC-34 FAILED] WDT_MR failed write-once verification or permitted illegal overwrite!")

    print("✅ [NC-34 PASS] ATSAME70 WDT booted active and strictly enforced Write-Once-After-Reset lockout.")
    return True

def test_nc35_rx66n_system_mstpcr():
    print("----------------------------------------------------------------------")
    print(">>> [NC-35] Renesas RX66N: Verifying SYSTEM.MSTPCR Boot Stop & PRCR Protection...")
    print("----------------------------------------------------------------------")

    stdout = _get_rx66n_output()

    require_in_stdout("NC-35 SYSTEM.MSTPCR:       PRCR Key Protection & Boot Stop Verified [PASS]", stdout, "[NC-35 FAILED] SYSTEM.MSTPCR failed PRCR key protection or boot stop check!")

    print("✅ [NC-35 PASS] RX66N SYSTEM.MSTPCR enforced PRCR 0xA5 key protection and clock stabilization.")
    return True

def test_nc36_str710_rccu_clock_switch_lock():
    print("----------------------------------------------------------------------")
    print(">>> [NC-36] ST STR710: Verifying RCCU Glitch-Free Clock Switch & Lock...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "str710-eval",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="8\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.6)

    require_in_stdout("NC-36 RCCU Clock Switch:   Glitch-Free Lock Protection Verified [PASS]", stdout, "[NC-36 FAILED] STR710 RCCU failed glitch-free clock switch or lock protection!")

    print("✅ [NC-36 PASS] STR710 RCCU enforced PLL1 lock verification and prevented unlocked clock glitch.")
    return True

def test_nc37_pic32cx_tc0_syncbusy_write_collision():
    print("----------------------------------------------------------------------")
    print(">>> [NC-37] Microchip PIC32CX: Verifying TC0 SYNCBUSY & Write Collision...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "pic32cx-sg41-cult",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/pic32cx_demo/build/verify_full_pic32cx.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, timeout=3.0)

    require_in_stdout("[NC-PIC32CX-07] TC0 SYNCBUSY & Write Collision Discard: [PASS]", stdout, "[NC-37 FAILED] TC0 failed SYNCBUSY handshake or write collision discard!")

    print("✅ [NC-37 PASS] PIC32CX TC0 enforced SYNCBUSY CDC handshake and discarded write collision.")
    return True

def test_nc38_same70_eefc_fkey_violation():
    print("----------------------------------------------------------------------")
    print(">>> [NC-38] ATSAME70: Verifying EEFC FKEY (0x5A) Validation & FCMDE Latch...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="j\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("[NC-SAME70-EEFC-KEY] Invalid FKEY Rejected & FCMDE Latched: [PASS]", stdout, "[NC-38 FAILED] ATSAME70 EEFC failed FKEY rejection or FCMDE flag latching!")

    print("✅ [NC-38 PASS] ATSAME70 EEFC enforced 0x5A FKEY requirement and latched FCMDE.")
    return True

def test_nc39_k64f_ftfe_accerr_launch_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-39] NXP K64F: Verifying FTFE CCIF Launch Gating on ACCERR & W1C...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="j\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("[NC-K64F-FTFE-ACCERR] CCIF Launch Blocked by Active ACCERR & W1C: [PASS]", stdout, "[NC-39 FAILED] K64F FTFE allowed command launch with active ACCERR or failed W1C!")

    print("✅ [NC-39 PASS] NXP K64F FTFE blocked CCIF launch on uncleared ACCERR and verified W1C clearing.")
    return True

def test_nc40_same70_icm_urad_detection():
    print("----------------------------------------------------------------------")
    print(">>> [NC-40] ATSAME70: Verifying ICM Undefined Register Access Detection (URAD)...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="g\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("[NC-SAME70-ICM-URAD] Active Modification Blocked & URAD/UASR Latched: [PASS]", stdout, "[NC-40 FAILED] ATSAME70 ICM allowed modification while active or failed URAD latch!")

    print("✅ [NC-40 PASS] ATSAME70 ICM blocked active modification, latched URAD/UASR, and verified SWRST reset.")
    return True

def test_nc41_pic32cx_sercom_bufovf():
    print("----------------------------------------------------------------------")
    print(">>> [NC-41] Microchip PIC32CX: Verifying SERCOM SPI BUFOVF Latch & W1C...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "pic32cx-sg41-cult",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/pic32cx_demo/build/verify_full_pic32cx.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, timeout=3.0)

    require_in_stdout("[NC-PIC32CX-08] SERCOM0 SPI BUFOVF Overrun Latch & W1C: [PASS]", stdout, "[NC-41 FAILED] PIC32CX SERCOM0 failed BUFOVF latching or W1C clearing!")

    print("✅ [NC-41 PASS] PIC32CX SERCOM0 enforced SPI BUFOVF overrun detection and W1C status clearing.")
    return True

def test_nc42_same70_pmc_write_protection():
    print("----------------------------------------------------------------------")
    print(">>> [NC-42] ATSAME70: Verifying PMC Write Protection Mode (WPMR) & Status (WPSR)...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="j\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("[NC-SAME70-PMC-WPMR] PMC Write Protection Enforced & WPSR Latched: [PASS]", stdout, "[NC-42 FAILED] ATSAME70 PMC failed WPKEY rejection or protected register write gating!")

    print("✅ [NC-42 PASS] ATSAME70 PMC enforced 0x504D43 WPKEY requirement, blocked protected writes, and latched WPSR.")
    return True

def test_nc43_k64f_smc_pmprot_mode_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-43] NXP K64F: Verifying SMC PMPROT Mode Gating & Write-Once Lock...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="j\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("[NC-K64F-SMC-PMPROT] SMC PMPROT Write-Once & Disallowed Mode Blocked: [PASS]", stdout, "[NC-43 FAILED] K64F SMC allowed disallowed power mode transition or failed write-once lock!")

    print("✅ [NC-43 PASS] NXP K64F SMC enforced PMPROT mode gating, blocked disallowed VLPR transitions, and preserved write-once lock.")
    return True

def test_nc44_str710_bspi_rofl():
    print("----------------------------------------------------------------------")
    print(">>> [NC-44] ST STR710: Verifying BSPI0 RX FIFO Overrun (ROFL) Latch & Clear...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "str710-eval",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="w\n", timeout=5.0, wait_before_write=0.5, wait_after_write=0.8)

    require_in_stdout("[NC-STR710-BSPI-ROFL] BSPI0 RX FIFO Overrun Latched & Cleared: [PASS]", stdout, "[NC-44 FAILED] STR710 BSPI0 failed to latch ROFL on FIFO overflow or failed clearing on pop!")

    print("✅ [NC-44 PASS] ST STR710 BSPI0 latched ROFL on full FIFO push and cleared via CSR2 read + RxR pop.")
    return True

def test_nc45_rx66n_wdt_refe():
    print("----------------------------------------------------------------------")
    print(">>> [NC-45] Renesas RX66N: Verifying WDT Refresh Sequence & REFE Latching...")
    print("----------------------------------------------------------------------")

    stdout = _get_rx66n_output()

    require_in_stdout("NC-45 WDT.WDTRR/WDTSR:     Refresh Sequence Enforced & REFE Latched [PASS]", stdout, "[NC-45 FAILED] RX66N WDT failed 2-step refresh sequence check or REFE latching!")

    print("✅ [NC-45 PASS] Renesas RX66N WDT strictly enforced 0x00->0xFF refresh sequence and latched REFE error.")
    return True

def test_nc46_same70_dacc_protection():
    print("----------------------------------------------------------------------")
    print(">>> [NC-46] ATSAME70: Verifying DACC Channel Gating & Write Protection Lockout...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/verify_dacc_same70.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, timeout=4.0)

    require_in_stdout("[PASS] TEST 7: NC-DACC-E70-02 Write Protection Lockout Verified", stdout, "[NC-46 FAILED] ATSAME70 DACC failed WPMR 0x444143 protection lockout!")
    require_in_stdout("[PASS] TEST 6: NC-DACC-E70-01 Disabled Channel Write Rejection Verified", stdout, "[NC-46 FAILED] ATSAME70 DACC allowed writes to disabled channel CDR!")

    print("✅ [NC-46 PASS] ATSAME70 DACC enforced 0x444143 WPKEY lockout, WPSR violation latching, and disabled channel gating.")
    return True

def test_nc47_pic32cx_trng_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-47] Microchip PIC32CX: Verifying TRNG Enable Gating & Auto-Clear Handshake...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "pic32cx-sg41-cult",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/pic32cx_demo/build/verify_full_pic32cx.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, timeout=3.0)

    require_in_stdout("[NC-PIC32CX-09] TRNG Enable Gating & DATARDY Auto-Clear: [PASS]", stdout, "[NC-47 FAILED] PIC32CX TRNG failed enable gating or DATARDY auto-clear!")

    print("✅ [NC-47 PASS] Microchip PIC32CX TRNG enforced enable gating, rejected manual W1S injection, and auto-cleared DATARDY on DATA read.")
    return True

def test_nc48_same70_trng_key_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-48] ATSAME70: Verifying TRNG 0x524E47 Key & Read-to-Clear DATRDY...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="j\n", timeout=5.0, wait_before_write=0.5, wait_after_write=0.8)

    require_in_stdout("[NC-SAME70-TRNG-KEY] ATSAME70 TRNG 0x524E47 Key & Read-to-Clear DATRDY: [PASS]", stdout, "[NC-48 FAILED] ATSAME70 TRNG failed 0x524E47 key gating or DATRDY clear-on-read!")

    print("✅ [NC-48 PASS] ATSAME70 TRNG enforced 0x524E47 key requirement, blocked disabled reads, and cleared DATRDY on ISR read.")
    return True

def test_nc49_k64f_wdog_unlock_sequence():
    print("----------------------------------------------------------------------")
    print(">>> [NC-49] NXP K64F: Verifying WDOG Unlock Sequence & Protected Write Block...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="o\n", timeout=6.0, wait_before_write=0.8, wait_after_write=0.8)

    require_in_stdout("[NC-K64F-WDOG-UNLOCK] Kinetis WDOG Unlock Sequence Enforced & Protected Write Blocked: [PASS]", stdout, "[NC-49 FAILED] Kinetis WDOG allowed write without 0xC520/0xD928 unlock sequence!")

    print("✅ [NC-49 PASS] NXP K64F WDOG strictly enforced 0xC520->0xD928 unlock sequence and blocked unauthenticated register writes.")
    return True

def test_nc50_str710_ccan_btr_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-50] ST STR710: Verifying Bosch C_CAN BTR & BRPE Gating (Init+CCE)...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "str710-eval",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="9\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.6)

    require_in_stdout("[NC-STR710-CAN-BTR] Bosch C_CAN BTR Gating (Init+CCE Required): [PASS]", stdout, "[NC-50 FAILED] STR710 Bosch C_CAN allowed BTR/BRPE modification without Init+CCE!")

    print("✅ [NC-50 PASS] ST STR710 strictly gated Bosch C_CAN BTR/BRPE writes behind Init and CCE bits, and cleared CCE on Init deassertion.")
    return True

def test_nc51_pic32cx_nvmctrl_cmdex():
    print("----------------------------------------------------------------------")
    print(">>> [NC-51] Microchip PIC32CX: NVMCTRL CMDEX 0xA5 Enforcement & PROGE W1C...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "pic32cx-sg41-cult",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/pic32cx_demo/build/verify_full_pic32cx.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, timeout=3.0)

    require_in_stdout("[NC-PIC32CX-10] NVMCTRL CMDEX 0xA5 Gating & PROGE W1C: [PASS]", stdout, "[NC-51 FAILED] PIC32CX NVMCTRL failed to latch PROGE on unkeyed command or PROGE W1C failed!")

    print("✅ [NC-51 PASS] Microchip PIC32CX NVMCTRL strictly enforced 0xA5 CMDEX key, latched INTFLAG.PROGE on bad key, and cleared PROGE via W1C.")
    return True

def test_nc52_same70_aes_urad():
    print("----------------------------------------------------------------------")
    print(">>> [NC-52] ATSAME70: Verifying AES URAD Latching on Premature Read & SWRST...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="g\n", timeout=5.0, wait_before_write=0.5, wait_after_write=0.8)

    require_in_stdout("[NC-SAME70-AES-URAD] ATSAME70 AES URAD Latching & SWRST Clear: [PASS]", stdout, "[NC-52 FAILED] ATSAME70 AES failed to latch URAD on premature ODATAR read or SWRST failed!")

    print("✅ [NC-52 PASS] ATSAME70 AES strictly latched URAD (bit 8) on premature ODATAR read and cleared via SWRST (bit 8).")
    return True

def test_nc53_k64f_rtc_tif():
    print("----------------------------------------------------------------------")
    print(">>> [NC-53] NXP K64F: Verifying RTC TIF Invariant, Counter Freeze & TSR Clearing...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="e\n", timeout=6.0, wait_before_write=1.0, wait_after_write=0.8)

    require_in_stdout("[NC-K64F-RTC-TIF] RTC TIF Invariant, Counter Freeze & TSR Clearing: [PASS]", stdout, "[NC-53 FAILED] Kinetis RTC failed TIF invariant, allowed unauthenticated clear, or TSR clearing failed!")

    print("✅ [NC-53 PASS] NXP K64F RTC enforced TIF invariant, froze TSR while TIF=1, blocked direct SR writes, and cleared TIF on TSR initialization.")
    return True

def test_nc54_pic32cx_dac_channel_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-54] Microchip PIC32CX: Dual DAC Channel Enable Gating & Conversion Suppression...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "pic32cx-sg41-cult",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/pic32cx_demo/build/verify_full_pic32cx.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, timeout=3.0)

    require_in_stdout("[NC-PIC32CX-11] Dual DAC Channel Gating & Conversion Suppression: [PASS]", stdout, "[NC-54 FAILED] PIC32CX DAC failed channel gating, conversion suppression or STATUS.READY update!")

    print("✅ [NC-54 PASS] Microchip PIC32CX strictly enforced per-channel DACCTRL.ENABLE gating, suppressed conversion/RESRDY when disabled, and updated STATUS.READY.")
    return True

def test_nc55_rx66n_iwdt_refresh():
    print("----------------------------------------------------------------------")
    print(">>> [NC-55] Renesas RX66N: Verifying IWDT 2-Step Refresh & REFE Latching...")
    print("----------------------------------------------------------------------")

    stdout = _get_rx66n_output()

    require_in_stdout("NC-55 IWDT.IWDTRR/IWDTSR:  Refresh Sequence Enforced & REFE Latched [PASS]", stdout, "[NC-55 FAILED] RX66N IWDT failed 2-step refresh sequence check or REFE latching!")

    print("✅ [NC-55 PASS] Renesas RX66N IWDT strictly enforced 0x00->0xFF refresh sequence and latched REFE error.")
    return True

def test_nc56_same70_pwm_wpcr():
    print("----------------------------------------------------------------------")
    print(">>> [NC-56] ATSAME70: Verifying PWM Write Protection Key & WPSR Latching...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="p\n", timeout=5.0, wait_before_write=0.5, wait_after_write=0.8)

    require_in_stdout("[NC-SAME70-PWM-WPCR] ATSAME70 PWM Write Protection & WPSR Latching: [PASS]", stdout, "[NC-56 FAILED] ATSAME70 PWM failed write protection gating, invalid key rejection, or WPSR latching!")

    print("✅ [NC-56 PASS] ATSAME70 PWM strictly enforced 0x50574D WPKEY, blocked protected writes, latched WPSR.WPVS/WPVSRC, and cleared on read.")
    return True

def test_nc57_k64f_llwu_w1c():
    print("----------------------------------------------------------------------")
    print(">>> [NC-57] NXP K64F: Verifying LLWU Wakeup & Filter Write-1-to-Clear (W1C)...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="e\n", timeout=6.0, wait_before_write=1.0, wait_after_write=0.8)

    require_in_stdout("[NC-K64F-LLWU-W1C] Kinetis LLWU Wakeup & Filter W1C Latching: [PASS]", stdout, "[NC-57 FAILED] Kinetis LLWU failed W1C flag clearing or allowed zero to clear flags!")

    print("✅ [NC-57 PASS] NXP K64F LLWU latched pin/filter detect flags, blocked clearing via write of 0, and cleared via W1C.")
    return True

def test_nc58_str710_uart0_inactive_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-58] ST STR710: Verifying UART0 Inactive Gating & FIFO Reset...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "str710-eval",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="0\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("[NC-STR710-UART] STR710 UART0 Inactive Gating & FIFO Reset Latched: [PASS]", stdout, "[NC-58 FAILED] STR710 UART0 failed inactive gating, read-only SR enforcement, or FIFO reset!")

    print("✅ [NC-58 PASS] ST STR710 UART0 discarded transmission when inactive (Run=0), protected read-only SR, and cleared FIFO on reset.")
    return True

def test_nc59_k64f_rnga_reset_underflow_clri():
    print("----------------------------------------------------------------------")
    print(">>> [NC-59] NXP K64F: Verifying RNGA Cold Reset State & CLRI W1C Handshake...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="6\n", timeout=6.0, wait_before_write=0.5, wait_after_write=1.0)

    require_in_stdout("[NC-K64F-RNGA-RESET] RNGA Cold Reset Empty FIFO, Underflow IRQ & CLRI W1C: [PASS]", stdout, "[NC-59 FAILED] Kinetis RNGA failed empty FIFO underflow latching, read-to-clear ORU, or CLRI W1C clearing!")

    print("✅ [NC-59 PASS] NXP K64F RNGA enforced cold reset empty FIFO, trapped underflow, cleared ORU on read, and cleared ERRI via CR[CLRI].")
    return True

def test_nc60_same70_rtt_alarm_rc():
    print("----------------------------------------------------------------------")
    print(">>> [NC-60] ATSAME70: Verifying RTT Alarm Latching, Read-Only VR & Read-to-Clear SR...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="0\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("[NC-SAME70-RTT] ATSAME70 RTT Alarm Latching, Read-Only VR, Read-to-Clear SR & RTTRST: [PASS]", stdout, "[NC-60 FAILED] ATSAME70 RTT failed alarm assertion, read-only VR/SR enforcement, or RTTRST command!")

    print("✅ [NC-60 PASS] ATSAME70 RTT strictly enforced read-only VR/SR, latched ALMS on match, cleared on read, and self-cleared RTTRST.")
    return True

def test_nc61_rx66n_cmt0_parity_freeze():
    print("----------------------------------------------------------------------")
    print(">>> [NC-61] Renesas RX66N: Verifying CMT0 CMCR Parity, Frozen Count & STR0 Gating...")
    print("----------------------------------------------------------------------")

    stdout = _get_rx66n_output()

    require_in_stdout("[NC-RX66N-CMT0] RX66N CMT0 Register Parity & Counter Freeze: PASS", stdout, "[NC-61 FAILED] Renesas RX66N CMT0 failed CMCR read parity, frozen count under STR0=0, or STR0 gating!")

    print("✅ [NC-61 PASS] Renesas RX66N CMT0 verified CMCR register read parity, froze counter when STR0=0, and correctly gated counting.")
    return True

def test_nc62_str710_bspi_bspe_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-62] ST STR710: Verifying BSPI0 BSPE Gating & Read-Only CSR2 Status...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "str710-eval",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="6\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("[NC-STR710-BSPI-BSPE] STR710 BSPI0 BSPE Gating & Read-Only CSR2: [PASS]", stdout, "[NC-62 FAILED] STR710 BSPI failed BSPE transmission gating, read-only CSR2 enforcement, or auto-flush!")

    print("✅ [NC-62 PASS] ST STR710 BSPI0 strictly enforced BSPE gating (discarding TX while disabled), preserved read-only CSR2, and flushed FIFO on BSPE=0.")
    return True

def test_nc63_pic32cx_pac_wrctrl_lock():
    print("----------------------------------------------------------------------")
    print(">>> [NC-63] Microchip PIC32CX: Verifying PAC WRCTRL KEY Gating & Permanent LOCK...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "pic32cx-sg41-cult",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/pic32cx_demo/build/verify_full_pic32cx.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, timeout=5.0)

    require_in_stdout("[NC-PIC32CX-12] PAC WRCTRL KEY Gating, Read-Only STATUS & Permanent LOCK: [PASS]", stdout, "[NC-63 FAILED] PIC32CX PAC failed WRCTRL KEY enforcement, read-only STATUS, or permanent LOCK semantics!")

    print("✅ [NC-63 PASS] Microchip PIC32CX PAC verified WRCTRL KEY=0x01/0x02 gating, strictly protected read-only STATUS registers, and enforced permanent KEY=0x03 LOCK.")
    return True

def test_nc64_k64f_lptmr_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-64] NXP K64F: Verifying LPTMR0 PSR Gating, CNR Read-Only & Reset Invariants...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="7\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("[NC-K64F-LPTMR-GATING] K64F LPTMR PSR Gating, CNR Read-Only & Reset Invariants: [PASS]", stdout, "[NC-64 FAILED] Kinetis LPTMR failed PSR gating when TEN=1, allowed CNR write, or reset failed!")

    print("✅ [NC-64 PASS] NXP K64F LPTMR strictly gated PSR writes while TEN=1, enforced read-only CNR, and cleared counter/TCF on TEN=0.")
    return True

def test_nc65_same70_rtc_sccr_ver():
    print("----------------------------------------------------------------------")
    print(">>> [NC-65] ATSAME70: Verifying RTC Read-Only SR, SCCR Flag Clear & VER BCD Validation...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="9\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("[NC-SAME70-RTC] ATSAME70 RTC Read-Only SR, SCCR Flag Clear & VER BCD Validation: [PASS]", stdout, "[NC-65 FAILED] ATSAME70 RTC failed read-only SR, SCCR clearing, or VER BCD error detection!")

    print("✅ [NC-65 PASS] ATSAME70 RTC verified strict read-only SR, cleared ACKUPD via SCCR command register, and detected invalid BCD in RTC_VER.")
    return True

def test_nc66_str710_tim0_rcw0():
    print("----------------------------------------------------------------------")
    print(">>> [NC-66] ST STR710: Verifying TIM0 rc_w0 Flag Clearing & CNTR 0xFFFC Reset...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "str710-eval",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="t\n", timeout=5.0, wait_before_write=0.8, wait_after_write=0.8)

    require_in_stdout("[NC-STR710-TIM0-RCW0] STR710 TIM0 rc_w0 Flag Clearing, CNTR 0xFFFC Reset: [PASS]", stdout, "[NC-66 FAILED] STR710 TIM0 failed rc_w0 clearing (W1C regression) or CNTR reset!")

    print("✅ [NC-66 PASS] ST STR710 TIM0 strictly enforced rc_w0 status clearing (writing 1 preserves flag, writing 0 clears), and reset counter to 0xFFFC.")
    return True

def test_nc67_rx66n_s12ad_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-67] Renesas RX66N: Verifying S12AD ADDRn Read-Only & ADANSA0 Channel Gating...")
    print("----------------------------------------------------------------------")

    stdout = _get_rx66n_output()

    require_in_stdout("[NC-RX66N-S12AD] RX66N S12AD ADDRn Read-Only, ADST Auto-Clear & ADANSA0 Gating: PASS", stdout, "[NC-67 FAILED] RX66N S12AD failed ADDRn read-only enforcement, ADST auto-clear, or channel gating!")

    print("✅ [NC-67 PASS] Renesas RX66N S12AD strictly enforced read-only ADDRn, auto-cleared ADST upon single-scan completion, and gated conversion to selected channels.")
    return True

def test_nc68_same70_afec_wpmr_ro():
    print("----------------------------------------------------------------------")
    print(">>> [NC-68] ATSAME70: Verifying AFEC Write Protection Key 0x414443 & Read-Only CDR...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="y\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("[AFEC0] PGA Gain Trimming & DRDY Hardware Interlock: PASS", stdout, "[NC-68 FAILED] ATSAME70 AFEC test did not report PASS!")
    require_in_stdout("CDR0 Read-Only:    Direct Write Discarded by Silicon [PASS]", stdout, "[NC-68 FAILED] ATSAME70 AFEC CDR0 failed read-only enforcement!")
    require_in_stdout("WPKEY 0x414443:    Invalid Key Aborted & Valid Key Enabled WPEN [PASS]", stdout, "[NC-68 FAILED] ATSAME70 AFEC WPKEY validation failed!")
    require_in_stdout("WPSR Violation:    WPVS=1 Latched with WPVSRC=0x4C & Auto-Cleared on Read [PASS]", stdout, "[NC-68 FAILED] ATSAME70 AFEC WPSR violation latch or clear failed!")

    print("✅ [NC-68 PASS] ATSAME70 AFEC verified WPKEY 0x414443 ('ADC') gating, latched WPSR violation on write-protected CGR, cleared on read, and enforced read-only CDR.")
    return True

def test_nc69_pic32cx_tc_syncbusy_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-69] Microchip PIC32CX: Verifying TC SYNCBUSY Gating, READSYNC & Write Collision...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "pic32cx1025sg",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/pic32cx_demo/build/verify_full_pic32cx.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, timeout=4.0)

    require_in_stdout("[NC-PIC32CX-13] TC SYNCBUSY Gating, READSYNC & Write Collision Discard: [PASS]", stdout, "[NC-69 FAILED] PIC32CX failed TC SYNCBUSY gating, READSYNC, or write collision discard!")

    print("✅ [NC-69 PASS] Microchip PIC32CX TC verified read-only SYNCBUSY, asserted bit 6 on CC0 write, asserted bit 4 on READSYNC, and discarded concurrent write collisions.")
    return True

def test_nc70_k64f_pdb_w0c_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-70] NXP K64F: Verifying PDB0 SC w0c Clearing, LDOK Gating & CNT Read-Only...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="8\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("[NC-K64F-PDB] NXP K64F PDB0 SC w0c Clearing, LDOK Gating & CNT Read-Only: [PASS]", stdout, "[NC-70 FAILED] K64F PDB0 failed w0c clearing, LDOK gating, or CNT read-only!")

    print("✅ [NC-70 PASS] NXP K64F PDB0 strictly enforced CNT read-only, gated LDOK when PDBEN=0, latched PDBIF on SWTRIG, and verified w0c flag clearing.")
    return True

def test_nc71_str710_i2c0_pe_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-71] ST STR710: Verifying I2C0 PE Gating, Read-Only Status & SB Clear...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "str710-eval",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="i\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("[NC-STR710-I2C0] STR710 I2C0 PE Gating, Read-Only Status & SB Clear: [PASS]", stdout, "[NC-71 FAILED] STR710 I2C0 failed PE gating, read-only status, or SB clear sequence!")

    print("✅ [NC-71 PASS] ST STR710 I2C0 strictly enforced PE gating (discarding DR writes while disabled), verified read-only SR1/SR2, and cleared SB on DR address write.")
    return True

def test_nc72_rx66n_sci0_error_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-72] Renesas RX66N: Verifying SCI0 Error Flag Gating, Read-Only RDR & TE...")
    print("----------------------------------------------------------------------")

    stdout = _get_rx66n_output()
    require_in_stdout("[NC-RX66N-SCI0] RX66N SCI0 Error Flags, RDR Read-Only & Gating: PASS", stdout, "[NC-72 FAILED] RX66N SCI0 failed error flag read-1-write-0 gating, RDR read-only, or TE transmission gating!")

    print("✅ [NC-72 PASS] Renesas RX66N SCI0 strictly enforced SSR error flag gating (rejecting software 1s), protected read-only RDR, and gated TDR transmissions with SCR.TE.")
    return True

def test_nc73_pic32cx_sercom_i2c_busstate_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-73] Microchip PIC32CX / SAMD51: Verifying SERCOM I2C BUSSTATE Gating, SYNCBUSY & Stop...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "pic32cx1025sg",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/pic32cx_demo/build/verify_full_pic32cx.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, timeout=4.0)
    require_in_stdout("[NC-PIC32CX-14] SERCOM I2C BUSSTATE Gating, SYNCBUSY & Stop Release: [PASS]", stdout, "[NC-73 FAILED] PIC32CX SERCOM I2C failed BUSSTATE gating, SYNCBUSY read-only, or Stop condition release!")

    print("✅ [NC-73 PASS] Microchip PIC32CX/SAMD51 SERCOM strictly enforced read-only SYNCBUSY, BUSSTATE=UNKNOWN error termination on ADDR write, forced IDLE, OWNER ownership on valid ADDR, and CTRLB Stop condition bus release.")
    return True

def test_nc74_k64f_dspi_fifo_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-74] NXP K64F: Verifying DSPI0 FIFO Gating on MDIS/HALT & Occupancy...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="9\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("[NC-K64F-DSPI-FIFO] NXP K64F DSPI0 FIFO Gating on MDIS/HALT & Depth: [PASS]", stdout, "[NC-74 FAILED] K64F DSPI0 failed FIFO gating on MDIS/HALT, depth tracking, or flag dynamics!")

    print("✅ [NC-74 PASS] NXP K64F DSPI0 strictly enforced 4-word FIFO depth, gated PUSHR writes when MDIS=1 and HALT=1, tracked TXCTR/RXCTR occupancy, and asserted TFFF/RFDF flags authentically.")
    return True

def test_nc75_k64f_sdhc_clock_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-75] NXP K64F: Verifying SDHC Clock Gating (SYSCTL.SDCLKEN=0) & Command Rejection...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="0\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("[NC-K64F-SDHC-CLOCK] NXP K64F SDHC Clock Gating & Command Execution: [PASS]", stdout, "[NC-75 FAILED] K64F SDHC failed clock gating rejection or command response engine!")

    print("✅ [NC-75 PASS] NXP K64F SDHC strictly rejected commands without clock (SYSCTL.SDCLKEN=0), stabilized SDSTB=1, and executed commands with authentic responses.")
    return True

def test_nc76_k64f_usb0_enable_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-76] NXP K64F: Verifying USB0 Enable Gating (CTL.USBEN=0) & W1C Reset...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="u\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("[NC-K64F-USB-ENABLE] NXP K64F USB0 Enable Gating & W1C Reset: [PASS]", stdout, "[NC-76 FAILED] K64F USB0 failed enable gating or bus reset W1C latching!")

    print("✅ [NC-76 PASS] NXP K64F USB0 strictly rejected ADDR/ENDPT0 writes while disabled (CTL.USBEN=0), enabled hardware on USBEN=1, verified PERID/IDCOMP, and latched/cleared USBRST via W1C.")
    return True

def test_nc77_pic32cx_aes_gating():
    print("----------------------------------------------------------------------")
    print(">>> [NC-77] Microchip PIC32CX / SAMD51: Verifying AES Enable-Protection, Key Readback Lockdown & W1C...")
    print("----------------------------------------------------------------------")

    cmd = [
        QEMU_ARM,
        "-M", "pic32cx1025sg",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/pic32cx_demo/build/verify_full_pic32cx.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, timeout=4.0)

    require_in_stdout("[NC-PIC32CX-15] AES Enable-Protection, Key Readback Lockdown & W1C: [PASS]", stdout, "[NC-77 FAILED] PIC32CX AES failed Enable-Protection, Key lockdown, or W1C clearing!")

    print("✅ [NC-77 PASS] Microchip PIC32CX/SAMD51 AES strictly enforced CTRLA Enable-Protection (blocking hot mode changes), prevented key leakage on read, discarded writes while disabled, and validated FIPS-197 NIST AES-128 vectors.")
    return True

def test_nc78_bus_matrix_protection():
    """
    NC-78: ATSAME70 & PIC32CX: Verifying AHB Bus Matrix (MATRIX / HMATRIX) Arbitration, WPMR Lockout & Read-to-Clear WPSR.
    Asserts:
    1. Microchip ATSAME70 MATRIX @ 0x40088000:
       - Configures Round-Robin vs Fixed Priority (SCFG.ARBT) and SLOT_CYCLE.
       - Enforces WPMR Key Protection (WPKEY=0x4D4154 'MAT' required).
       - When WPEN=1, direct MMIO writes to SCFG/PRAS/MCFG are discarded by hardware.
       - Hardware latches WPSR.WPVS=1 and logs violation source.
       - WPSR is Read-to-Clear (returns 0 on second read).
    2. Microchip PIC32CX HMATRIX @ 0x4100C000:
       - Configures and verifies PRAS0/PRBS0 priority arbitration registers for crossbar masters.
       - Validates register boundary containment.
    """
    print("-" * 70)
    print(">>> [NC-78] ATSAME70 & PIC32CX: Verifying AHB Bus Matrix (MATRIX / HMATRIX) Arbitration, WPMR Lockout & WPSR...")
    print("-" * 70)

    # 1. Verify ATSAME70 MATRIX
    qemu_bin = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/simulators/qemu/build/qemu-system-arm"
    same70_elf = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf"

    cmd_same70 = [qemu_bin, "-M", "sam-e70-xplained", "-kernel", same70_elf, "-nographic"]
    p_same70 = subprocess.Popen(cmd_same70, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    time.sleep(0.8)
    p_same70.stdin.write("z\n") # Multi-Master Stress
    p_same70.stdin.flush()
    time.sleep(0.3)
    p_same70.kill()
    stdout_same70, _ = p_same70.communicate()

    require_in_stdout("MATRIX @ 0x40088000 Round-Robin & WPMR Protection [PASS]", stdout_same70, "[NC-78 FAILED] ATSAME70 MATRIX failed WPMR protection or arbitration verification!")

    # 2. Verify PIC32CX HMATRIX
    pic32cx_elf = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/pic32cx_demo/build/verify_full_pic32cx.elf"
    cmd_pic32cx = [QEMU_ARM, "-M", "pic32cx1025sg", "-kernel", pic32cx_elf, "-nographic"]
    stdout_pic32cx, _ = run_qemu_interactive(cmd_pic32cx, timeout=4.0)

    require_in_stdout("[TEST 11/11] HMATRIX HSB Bus Crossbar Priority Arbitration (0x4100C000): Priority Registers Verified [PASS]", stdout_pic32cx, "[NC-78 FAILED] PIC32CX HMATRIX priority arbitration failed!")
    require_in_stdout("[NC-PIC32CX-16] HMATRIX Priority Arbitration & Register Boundary: [PASS]", stdout_pic32cx, "[NC-78 FAILED] PIC32CX NC-16 HMATRIX priority isolation failed!")

    print("✅ [NC-78 PASS] ATSAME70 & PIC32CX Bus Matrix (MATRIX / HMATRIX) strictly enforced write-protection (WPKEY='MAT'), discarded illegal configuration writes during lockout, cleared WPSR on read, and verified crossbar priority arbitration.")
    return True

def test_nc79_same70_rs485_direction():
    """
    NC-79: Microchip ATSAME70: Verifying USART1 RS-485 Hardware Auto-Direction Control & Gating.
    Asserts:
    1. Configures USART1 in Hardware RS-485 Mode (US_MR.USART_MODE = 0x01).
    2. Verifies that when transmitter is enabled, writing to US_THR automatically asserts RTS active (DE=1).
    3. Verifies that once transmission is complete and TXEMPTY=1, hardware automatically deasserts RTS back to High-Z receive mode.
    4. Negative check: Verifies that when TXEN=0, writing to US_THR is rejected and RTS is not asserted.
    """
    print("-" * 70)
    print(">>> [NC-79] Microchip ATSAME70: Verifying USART1 RS-485 Hardware Auto-Direction Control & Gating...")
    print("-" * 70)

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="r\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("US_MR.USART_MODE = 0x1 (RS485 Mode with Auto RTS)", stdout, "[NC-79 FAILED] ATSAME70 USART1 failed to set RS485 mode!")
    require_in_stdout("RTS Line Driven Active during Transmission", stdout, "[NC-79 FAILED] ATSAME70 RTS not driven active during transmission!")
    require_in_stdout("RTS Released to High-Z / Receive State", stdout, "[NC-79 FAILED] ATSAME70 RTS failed to deassert on TXEMPTY!")
    require_in_stdout(">>> [RS-485] Hardware Auto-Direction Control: PASS", stdout, "[NC-79 FAILED] ATSAME70 RS-485 Auto-Direction failed!")

    print("✅ [NC-79 PASS] Microchip ATSAME70 USART1 strictly validated RS-485 hardware auto-direction (driving RTS active on THR transmission and deasserting RTS on TXEMPTY to release bus to High-Z receive state).")
    return True

def test_nc80_k64f_rs485_direction():
    """
    NC-80: NXP Kinetis K64F: Verifying UART0 MODEM TXRTSE Hardware Auto-Direction Control & TC Gating.
    Asserts:
    1. Configures UART0 MODEM register with TXRTSE=1 and TXRTSPOL=1 (active-high driver enable).
    2. Negative check: Verifies that when TE=0 (transmitter disabled), writes to UART0_D are discarded and RTS is not asserted.
    3. Verifies that with TE=1, byte transmission drives RTS active, and upon transmission completion (S1[TC]=1), hardware automatically negates RTS.
    """
    print("-" * 70)
    print(">>> [NC-80] NXP Kinetis K64F: Verifying UART0 MODEM TXRTSE Hardware Auto-Direction Control & TC Gating...")
    print("-" * 70)

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="r\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("Hardware MODEM: TXRTSE=1, TXRTSPOL=1 (Auto Driver Enable)", stdout, "[NC-80 FAILED] K64F failed to configure MODEM TXRTSE!")
    require_in_stdout("Transceiver DE: Hardware Auto-Asserted during Transmission", stdout, "[NC-80 FAILED] K64F RTS not driven active during transmission!")
    require_in_stdout("Transceiver DE: Hardware Auto-Deasserted on TC=1 (Bus Released to High-Z)", stdout, "[NC-80 FAILED] K64F RTS not auto-deasserted on TC=1!")
    require_in_stdout(">>> [RS-485] Hardware Auto-Direction Handshake: PASS", stdout, "[NC-80 FAILED] K64F RS-485 Hardware Auto-Direction failed!")

    print("✅ [NC-80 PASS] NXP Kinetis K64F UART0 strictly enforced MODEM.TXRTSE hardware auto-direction (discarding writes on TE=0, driving RTS active on transmission, and automatically negating RTS on TC=1).")
    return True

def test_nc81_same70_lin_framing():
    """
    NC-81: ATSAME70: Verifying USART1 Hardware LIN Master Mode Framing & Flag Clear.
    Asserts:
    1. Configures USART1 in Hardware LIN Master Mode (US_MR.USART_MODE = 0x09).
    2. Transmits Synch Break and Header via US_THR.
    3. Hardware asserts LINBK (bit 24) and LINTC (bit 27) in US_CSR.
    4. Hardware RSTSTA command (US_CR bit 8) clears LINBK and LINTC flags.
    5. Negative oracle: Rejects framing or transmission failure.
    """
    print("-" * 70)
    print(">>> [NC-81] ATSAME70: Verifying USART1 Hardware LIN Master Framing & Flag Clear...")
    print("-" * 70)

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="l\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("US_MR.USART_MODE = 0x9 (LIN Master Mode)", stdout, "[NC-81 FAILED] ATSAME70 failed to set LIN Master mode!")
    require_in_stdout("Hardware: LINBK=1, LINTC=1, RSTSTA clears flags", stdout, "[NC-81 FAILED] ATSAME70 failed hardware LINBK/LINTC/RSTSTA sequence!")
    require_in_stdout(">>> [LIN] Hardware Frame Transmission: PASS", stdout, "[NC-81 FAILED] ATSAME70 LIN Hardware Frame Transmission failed!")
    require_not_in_stdout(">>> [LIN] Hardware Frame Transmission: FAIL", stdout, "[NC-81 FAILED] ATSAME70 reported FAIL in LIN test!")

    print("✅ [NC-81 PASS] Microchip ATSAME70 USART1 strictly validated LIN Master mode (hardware Break/Sync generation, LINBK/LINTC status assertion, and clean RSTSTA flag clearing).")
    return True

def test_nc82_k64f_lin_break():
    """
    NC-82: NXP Kinetis K64F: Verifying UART0 LIN Break Detect & W1C Interrupt Flag.
    Asserts:
    1. Enables LIN Break Detect (LBKDE in UART0_S2 bit 2).
    2. Sends LIN Break via SBK (UART0_C2 bit 0).
    3. Hardware asserts LBKDIF (UART0_S2 bit 1).
    4. Hardware enforces Write-1-to-Clear (W1C) semantics: writing 1 clears LBKDIF; writing 0 preserves it.
    5. Negative oracle: Rejects failure in timing or syntax.
    """
    print("-" * 70)
    print(">>> [NC-82] NXP Kinetis K64F: Verifying UART0 LIN Break Detect & W1C Flag...")
    print("-" * 70)

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="l\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("Hardware: LBKDE=1, SBK triggers LBKDIF, W1C clears LBKDIF", stdout, "[NC-82 FAILED] K64F failed LIN Break detection or W1C clearing!")
    require_in_stdout(">>> [LIN] Bus Timing & Frame Syntax: PASS", stdout, "[NC-82 FAILED] K64F LIN Bus Timing & Frame Syntax failed!")
    require_not_in_stdout(">>> [LIN] Bus Timing & Frame Syntax: FAIL", stdout, "[NC-82 FAILED] K64F reported FAIL in LIN test!")

    print("✅ [NC-82 PASS] NXP Kinetis K64F UART0 strictly enforced LIN Break detection (LBKDE=1, SBK assert, LBKDIF latching, and W1C clearing).")
    return True

def test_nc83_same70_hsmci_gating():
    """
    NC-83: ATSAME70: Verifying HSMCI Clock Gating (MCIEN=0), SD Card Init & FAT32 BPB Signature.
    Asserts:
    1. Negative check: Commands issued while HSMCI_CR.MCIEN=0 are strictly rejected without processing.
    2. Enables controller via MCIEN=1 and configures 4-bit bus mode.
    3. Executes SDHC Card initialization (CMD0, CMD8, CMD55, ACMD41, CMD2, CMD3, CMD7).
    4. Issues CMD17 single-block read and reads 512-byte sector data stream.
    5. Validates FAT32 Volume Boot Record signature (0x55AA at offset 510..511).
    6. Negative oracle: Rejects failure in mount or volume validation.
    """
    print("-" * 70)
    print(">>> [NC-83] ATSAME70: Verifying HSMCI Clock Gating, SD Card Init & BPB 0x55AA...")
    print("-" * 70)

    cmd = [
        QEMU_ARM,
        "-M", "sam-e70-xplained",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="f\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("HSMCI SD Card Interface (4-bit High-Speed Bus)", stdout, "[NC-83 FAILED] ATSAME70 failed to identify HSMCI interface!")
    require_in_stdout("Hardware: HSMCI MCIEN gating verified, SDHC Card Initialized", stdout, "[NC-83 FAILED] ATSAME70 HSMCI gating or SDHC init failed!")
    require_in_stdout("Volume:   Validated BPB 0x55AA Signature", stdout, "[NC-83 FAILED] ATSAME70 failed to validate FAT32 BPB 0x55AA signature!")
    require_in_stdout(">>> [FatFs] Volume Mount & Validation: PASS", stdout, "[NC-83 FAILED] ATSAME70 FatFs Volume Mount failed!")
    require_not_in_stdout(">>> [FatFs] Volume Mount & Validation: FAIL", stdout, "[NC-83 FAILED] ATSAME70 reported FAIL in FatFs test!")

    print("✅ [NC-83 PASS] Microchip ATSAME70 HSMCI strictly enforced MCIEN command gating, executed SDHC initialization handshakes, and streamed 512B sector data with verified FAT32 BPB 0x55AA signature.")
    return True

def test_nc84_k64f_mpu_invariants():
    print("-" * 70)
    print(">>> [NC-84] NXP K64F: Verifying System MPU Invariants (CESR, RGDn, W1C & Fault Latch)...")
    print("-" * 70)

    cmd = [
        QEMU_ARM,
        "-M", "frdm-k64f",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.bin",
        "-nographic"
    ]

    stdout, _ = run_qemu_interactive(cmd, input_payload="k\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8)

    require_in_stdout("CESR Reset State: VLD=1, NRGD=1 (12 regions), NSP=5 [PASS]", stdout, "[NC-84 FAILED] K64F MPU CESR reset configuration mismatch!")
    require_in_stdout("Region 0 Default: 0x00000000 - 0xFFFFFFFF (Supervisor/User R/W/X: ALL) [PASS]", stdout, "[NC-84 FAILED] K64F MPU Region 0 default coverage mismatch!")
    require_in_stdout("Atomic Invalidation: Word0 Write Clears Word3.VLD Automatically [PASS]", stdout, "[NC-84 FAILED] K64F MPU atomic invalidation on Word0 write failed!")
    require_in_stdout("RGDAAC Coherence: RGDAAC Preserves Word3.VLD Active State [PASS]", stdout, "[NC-84 FAILED] K64F MPU RGDAAC alternate access invalidated VLD!")
    require_in_stdout("First-Error-Holds: Latched Error Address Preserved Across Collisions [PASS]", stdout, "[NC-84 FAILED] K64F MPU failed First-Error-Holds latching invariant!")
    require_in_stdout("SPERR W1C: Slave Port Error Flag Cleared via W1C [PASS]", stdout, "[NC-84 FAILED] K64F MPU SPERR W1C clearing failed!")
    require_in_stdout("[MPU] Memory Protection & Bus Master Audit: PASS", stdout, "[NC-84 FAILED] K64F MPU silicon audit reported failure!")
    require_not_in_stdout("[MPU] Memory Protection & Bus Master Audit: FAIL", stdout, "[NC-84 FAILED] K64F MPU silicon audit failed!")

    print("✅ [NC-84 PASS] NXP Kinetis K64F System MPU strictly enforced CESR reset state, 4GB full-space Region 0 default, Word0 atomic invalidation, RGDAAC non-invalidating coherence, SPERR W1C and First-Error-Holds latching.")
    return True

def test_nc85_same70_power_loss_recovery():
    """
    NC-85: ATSAME70: Verifying Real Cross-Process Power-Loss Recovery & Torn-Write Rollback (HSMCI CMD24).
    Asserts:
    1. Run 1 (with HSMCI_FAULT_WRITE_N=2, HSMCI_FAULT_TEAR_BYTES=128) writes Gen 1 to LBA 10 and suffers
       a mid-write power-cut at byte 128/512 of LBA 11 (killing QEMU process).
    2. Independent host-side Python oracle inspects raw SD image:
       - LBA 10 has valid magic, commit_magic, and IEEE 802.3 CRC32 for Gen 1.
       - LBA 11 has partial torn write (magic present in first 128 bytes, commit_magic/CRC32 missing/0xFF).
    3. Run 2 (cold QEMU relaunch with same raw SD image, no fault) verifies:
       - SRAM canary (0xCAFEBABE) was wiped by cold boot.
       - Torn write at LBA 11 is detected and discarded.
       - Exact rollback to Gen 1 (seq=0xA5000001) succeeds.
    """
    import tempfile, struct, zlib
    print("-" * 70)
    print(">>> [NC-85] ATSAME70: Verifying Real Power-Loss Torn-Write Recovery (HSMCI)...")
    print("-" * 70)

    with tempfile.NamedTemporaryFile(prefix="same70_sd_", suffix=".img", delete=False) as tf:
        sd_img = tf.name
    try:
        # Initialize 64KB raw SD image filled with 0xFF (erased flash state)
        with open(sd_img, "wb") as f:
            f.write(b"\xFF" * (128 * 512))

        cmd = [
            QEMU_ARM,
            "-M", "sam-e70-xplained",
            "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf",
            "-drive", f"if=sd,format=raw,file={sd_img}",
            "-nographic"
        ]

        # Run 1: Inject power-cut mid-write on 2nd CMD24 (LBA 11, byte 128/512)
        env1 = os.environ.copy()
        env1["HSMCI_FAULT_WRITE_N"] = "2"
        env1["HSMCI_FAULT_TEAR_BYTES"] = "128"
        p1 = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env1)
        time.sleep(0.9)
        p1.stdin.write("6\n")
        p1.stdin.flush()
        try:
            out1, err1 = p1.communicate(timeout=5.0)
        except subprocess.TimeoutExpired:
            p1.kill()
            out1, err1 = p1.communicate()
            raise AssertionError(f"[NC-85 FAILED] Run 1 timed out! stdout={out1!r} stderr={err1!r}")
        assert "[HSMCI-POWER-CUT] Injected torn write at LBA 11 (128/512 bytes)" in err1, f"[NC-85 FAILED] Power-cut did not fire! stdout={out1!r} stderr={err1!r}"

        # Independent host-side Python oracle on raw SD image
        with open(sd_img, "rb") as f:
            data = f.read()
        lba10 = data[10 * 512 : 11 * 512]
        lba11 = data[11 * 512 : 12 * 512]
        magic10, gen10, seq10 = struct.unpack("<III", lba10[:12])
        commit10, crc10 = struct.unpack("<II", lba10[504:512])
        calc_crc10 = zlib.crc32(lba10[:508]) & 0xFFFFFFFF
        assert magic10 == 0x4A524E4C and gen10 == 1 and seq10 == 0xA5000001, "[NC-85 FAILED] LBA 10 Gen 1 header mismatch!"
        assert commit10 == 0xC001C0DE and crc10 == calc_crc10, "[NC-85 FAILED] LBA 10 Gen 1 CRC/commit mismatch!"

        magic11, gen11, _ = struct.unpack("<III", lba11[:12])
        commit11, crc11 = struct.unpack("<II", lba11[504:512])
        assert magic11 == 0x4A524E4C and gen11 == 2, "[NC-85 FAILED] LBA 11 torn prefix missing!"
        assert commit11 == 0xFFFFFFFF and crc11 == 0xFFFFFFFF, "[NC-85 FAILED] LBA 11 was not torn (tail committed)!"

        # Run 2: Cold QEMU relaunch without fault injection
        stdout2, _ = run_qemu_interactive(cmd, input_payload="6\n", timeout=5.0, wait_before_write=0.5, wait_after_write=0.8)
        require_in_stdout("SRAM Canary Wiped (Cold Boot Verified) [PASS]", stdout2, "[NC-85 FAILED] SRAM canary survived cold reboot!")
        require_in_stdout("Torn Write Detected at LBA 11 -> Discarded [PASS]", stdout2, "[NC-85 FAILED] Torn write at LBA 11 was not detected!")
        require_in_stdout("[HSMCI-JOURNAL] Recovered Gen 1 (seq=0xA5000001) [PASS]", stdout2, "[NC-85 FAILED] Failed to recover Gen 1!")
        require_not_in_stdout("[FAIL]", stdout2, "[NC-85 FAILED] Firmware reported FAIL during recovery!")

        print("✅ [NC-85 PASS] ATSAME70 HSMCI verified cross-process power-loss recovery, SRAM wipe, raw torn-write tear at 128B, and Gen 1 rollback.")
        return True
    finally:
        if os.path.exists(sd_img):
            os.remove(sd_img)

def _run_samd_nvm_power_loss_case(machine, elf_path, tag, slot_b_offset, page_size, tear_bytes):
    import tempfile, struct, zlib
    with tempfile.NamedTemporaryFile(prefix=f"{machine}_nvm_", suffix=".bin", delete=False) as tf:
        nvm_file = tf.name
    try:
        with open(nvm_file, "wb") as f:
            f.write(b"\xFF" * 16384)

        cmd = [QEMU_ARM, "-M", machine, "-kernel", elf_path, "-nographic"]

        env1 = os.environ.copy()
        env1["SAMD_NVM_BACKING"] = nvm_file
        env1["SAMD_NVM_FAULT_WRITE_N"] = "2"
        env1["SAMD_NVM_FAULT_TEAR_BYTES"] = str(tear_bytes)
        p1 = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env1)
        try:
            out1, err1 = p1.communicate(timeout=5.0)
        except subprocess.TimeoutExpired:
            p1.kill()
            out1, err1 = p1.communicate()
            raise AssertionError(f"[{tag} FAILED] Run 1 timed out! stdout={out1!r} stderr={err1!r}")
        assert f"[SAMD-NVM-POWER-CUT] Injected torn write" in err1, f"[{tag} FAILED] NVM power-cut did not fire! stdout={out1!r} stderr={err1!r}"

        with open(nvm_file, "rb") as f:
            data = f.read()
        slot_a = data[0:page_size]
        slot_b = data[slot_b_offset : slot_b_offset + page_size]

        magic_a, gen_a, seq_a = struct.unpack("<III", slot_a[:12])
        commit_a, crc_a = struct.unpack("<II", slot_a[page_size - 8 : page_size])
        calc_crc_a = zlib.crc32(slot_a[: page_size - 4]) & 0xFFFFFFFF
        assert magic_a == 0x4A524E4C and gen_a == 1 and seq_a == 0xA5000001, f"[{tag} FAILED] Slot A header mismatch!"
        assert commit_a == 0xC001C0DE and crc_a == calc_crc_a, f"[{tag} FAILED] Slot A CRC/commit mismatch!"

        magic_b, gen_b, _ = struct.unpack("<III", slot_b[:12])
        commit_b, crc_b = struct.unpack("<II", slot_b[page_size - 8 : page_size])
        assert magic_b == 0x4A524E4C and gen_b == 2, f"[{tag} FAILED] Slot B torn prefix missing!"
        assert commit_b == 0xFFFFFFFF and crc_b == 0xFFFFFFFF, f"[{tag} FAILED] Slot B was not torn!"

        env2 = os.environ.copy()
        env2["SAMD_NVM_BACKING"] = nvm_file
        p2 = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env2)
        time.sleep(0.8)
        p2.terminate()
        stdout2, _ = p2.communicate(timeout=3.0)
        require_in_stdout("SRAM Canary Wiped (Cold Boot Verified) [PASS]", stdout2, f"[{tag} FAILED] SRAM canary survived!")
        require_in_stdout("Torn Write Detected at Slot B -> Discarded [PASS]", stdout2, f"[{tag} FAILED] Torn write not discarded!")
        require_in_stdout("Recovered Gen 1 (seq=0xA5000001) [PASS]", stdout2, f"[{tag} FAILED] Gen 1 recovery failed!")
        require_not_in_stdout("[FAIL]", stdout2, f"[{tag} FAILED] Firmware reported FAIL!")
    finally:
        if os.path.exists(nvm_file):
            os.remove(nvm_file)

def test_nc86_samd20_power_loss_recovery():
    print("-" * 70)
    print(">>> [NC-86] ATSAMD20: Verifying NVMCTRL v1 Cross-Process Power-Loss Recovery...")
    print("-" * 70)
    _run_samd_nvm_power_loss_case(
        machine="atsamd20e18a",
        elf_path="/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/samd_smoke_tests/verify_power_loss_d20.elf",
        tag="NC-86",
        slot_b_offset=256,
        page_size=64,
        tear_bytes=16,
    )
    print("✅ [NC-86 PASS] ATSAMD20 NVMCTRL v1 verified cross-process NOR Flash torn-write recovery and Gen 1 rollback.")
    return True

def test_nc87_samd51_pic32cx_power_loss_recovery():
    print("-" * 70)
    print(">>> [NC-87] ATSAMD51 & PIC32CX: Verifying NVMCTRL v2 Cross-Process Power-Loss Recovery...")
    print("-" * 70)
    elf_d51 = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/samd_smoke_tests/verify_power_loss_d51.elf"
    _run_samd_nvm_power_loss_case(
        machine="atsamd51p19a",
        elf_path=elf_d51,
        tag="NC-87-SAMD51",
        slot_b_offset=8192,
        page_size=512,
        tear_bytes=128,
    )
    _run_samd_nvm_power_loss_case(
        machine="pic32cx-sg41-cult",
        elf_path=elf_d51,
        tag="NC-87-PIC32CX",
        slot_b_offset=8192,
        page_size=512,
        tear_bytes=128,
    )
    print("✅ [NC-87 PASS] ATSAMD51 & PIC32CX-SG NVMCTRL v2 verified cross-process NOR Flash torn-write recovery and Gen 1 rollback.")
    return True

def _run_kinetis_ftfe_power_loss_case(machine, elf_path, tag):
    import tempfile, struct, zlib
    with tempfile.NamedTemporaryFile(prefix=f"{machine}_ftfe_", suffix=".bin", delete=False) as tf:
        nvm_file = tf.name
    try:
        with open(nvm_file, "wb") as f:
            f.write(b"\xFF" * 16384)

        cmd = [QEMU_ARM, "-M", machine, "-kernel", elf_path, "-nographic"]

        env1 = os.environ.copy()
        env1["FTFE_NVM_BACKING"] = nvm_file
        env1["FTFE_FAULT_WRITE_N"] = "10"
        env1["FTFE_FAULT_TEAR_BYTES"] = "4"
        p1 = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env1)
        time.sleep(0.8)
        p1.stdin.write("=\n")
        p1.stdin.flush()
        try:
            out1, err1 = p1.communicate(timeout=5.0)
        except subprocess.TimeoutExpired:
            p1.kill()
            out1, err1 = p1.communicate()
            raise AssertionError(f"[{tag} FAILED] Run 1 timed out! stdout={out1!r} stderr={err1!r}")
        assert "[FTFE-POWER-CUT] Injected torn phrase" in err1, f"[{tag} FAILED] FTFE power-cut did not fire! stdout={out1!r} stderr={err1!r}"

        with open(nvm_file, "rb") as f:
            data = f.read()
        slot_a = data[0:64]
        slot_b = data[8192 : 8192 + 64]

        magic_a, gen_a, seq_a = struct.unpack("<III", slot_a[:12])
        commit_a, crc_a = struct.unpack("<II", slot_a[56:64])
        calc_crc_a = zlib.crc32(slot_a[:60]) & 0xFFFFFFFF
        assert magic_a == 0x4A524E4C and gen_a == 1 and seq_a == 0xA5000001, f"[{tag} FAILED] Slot A header mismatch!"
        assert commit_a == 0xC001C0DE and crc_a == calc_crc_a, f"[{tag} FAILED] Slot A CRC/commit mismatch!"

        magic_b, gen_b, _ = struct.unpack("<III", slot_b[:12])
        commit_b, crc_b = struct.unpack("<II", slot_b[56:64])
        assert magic_b == 0x4A524E4C and gen_b == 2, f"[{tag} FAILED] Slot B torn prefix missing!"
        assert commit_b == 0xFFFFFFFF and crc_b == 0xFFFFFFFF, f"[{tag} FAILED] Slot B was not torn!"

        env2 = os.environ.copy()
        env2["FTFE_NVM_BACKING"] = nvm_file
        p2 = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env2)
        time.sleep(0.8)
        p2.stdin.write("=\n")
        p2.stdin.flush()
        time.sleep(0.8)
        p2.terminate()
        stdout2, _ = p2.communicate(timeout=3.0)
        require_in_stdout("SRAM Canary Wiped (Cold Boot Verified) [PASS]", stdout2, f"[{tag} FAILED] SRAM canary survived!")
        require_in_stdout("Torn Write Detected at Slot B -> Discarded [PASS]", stdout2, f"[{tag} FAILED] Torn write not discarded!")
        require_in_stdout("Recovered Gen 1 (seq=0xA5000001) [PASS]", stdout2, f"[{tag} FAILED] Gen 1 recovery failed!")
        require_not_in_stdout("[FAIL]", stdout2, f"[{tag} FAILED] Firmware reported FAIL!")
    finally:
        if os.path.exists(nvm_file):
            os.remove(nvm_file)

def test_nc88_k64f_k66f_power_loss_recovery():
    print("-" * 70)
    print(">>> [NC-88] NXP K64F & K66F: Verifying FTFE Cross-Process Power-Loss Recovery...")
    print("-" * 70)
    _run_kinetis_ftfe_power_loss_case(
        machine="frdm-k64f",
        elf_path="/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf",
        tag="NC-88-K64F",
    )
    _run_kinetis_ftfe_power_loss_case(
        machine="mk66fn2m0",
        elf_path="/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k66f_demo/build/frdm_k66f_demo.elf",
        tag="NC-88-K66F",
    )
    print("✅ [NC-88 PASS] NXP K64F & K66F FTFE verified cross-process NOR Flash torn-write recovery and Gen 1 rollback.")
    return True

def test_nc89_rx66n_power_loss_recovery():
    """
    NC-89: Renesas RX66N: Verifying FACI Data Flash Cross-Process Power-Loss & Torn-Write Rollback.
    """
    import tempfile, struct, zlib
    print("-" * 70)
    print(">>> [NC-89] Renesas RX66N: Verifying FACI Cross-Process Power-Loss Recovery...")
    print("-" * 70)

    with tempfile.NamedTemporaryFile(prefix="rx66n_dflash_", suffix=".bin", delete=False) as tf:
        nvm_file = tf.name
    try:
        with open(nvm_file, "wb") as f:
            f.write(b"\xFF" * 32768)

        cmd = [
            QEMU_RX,
            "-M", "target-board-rx66n",
            "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/rx66n_blinky/build/rx66n_blinky.elf",
            "-nographic"
        ]

        env1 = os.environ.copy()
        env1["RX_FACI_NVM_BACKING"] = nvm_file
        env1["RX_FACI_FAULT_WRITE_N"] = "10"
        env1["RX_FACI_FAULT_TEAR_BYTES"] = "4"
        p1 = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env1)
        try:
            out1, err1 = p1.communicate(timeout=5.0)
        except subprocess.TimeoutExpired:
            p1.kill()
            out1, err1 = p1.communicate()
            raise AssertionError(f"[NC-89 FAILED] Run 1 timed out! stdout={out1!r} stderr={err1!r}")
        assert "[RX-FACI-POWER-CUT] Injected torn write" in err1, f"[NC-89 FAILED] FACI power-cut did not fire! stdout={out1!r} stderr={err1!r}"

        with open(nvm_file, "rb") as f:
            data = f.read()
        slot_a = data[0:64]
        slot_b = data[0x1000 : 0x1000 + 64]

        magic_a, gen_a, seq_a = struct.unpack("<III", slot_a[:12])
        commit_a, crc_a = struct.unpack("<II", slot_a[56:64])
        calc_crc_a = zlib.crc32(slot_a[:60]) & 0xFFFFFFFF
        assert magic_a == 0x4A524E4C and gen_a == 1 and seq_a == 0xA5000001, "[NC-89 FAILED] Slot A header mismatch!"
        assert commit_a == 0xC001C0DE and crc_a == calc_crc_a, "[NC-89 FAILED] Slot A CRC/commit mismatch!"

        magic_b, gen_b, _ = struct.unpack("<III", slot_b[:12])
        commit_b, crc_b = struct.unpack("<II", slot_b[56:64])
        assert magic_b == 0x4A524E4C and gen_b == 2, "[NC-89 FAILED] Slot B torn prefix missing!"
        assert commit_b == 0xFFFFFFFF and crc_b == 0xFFFFFFFF, "[NC-89 FAILED] Slot B was not torn!"

        env2 = os.environ.copy()
        env2["RX_FACI_NVM_BACKING"] = nvm_file
        p2 = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env2)
        time.sleep(2.5)
        p2.terminate()
        stdout2, _ = p2.communicate(timeout=3.0)
        require_in_stdout("SRAM Canary Wiped (Cold Boot Verified) [PASS]", stdout2, "[NC-89 FAILED] SRAM canary survived!")
        require_in_stdout("Torn Write Detected at Slot B -> Discarded [PASS]", stdout2, "[NC-89 FAILED] Torn write not discarded!")
        require_in_stdout("Recovered Gen 1 (seq=0xA5000001) [PASS]", stdout2, "[NC-89 FAILED] Gen 1 recovery failed!")
        require_not_in_stdout("[FAIL]", stdout2, "[NC-89 FAILED] Firmware reported FAIL!")

        print("✅ [NC-89 PASS] Renesas RX66N FACI verified cross-process Data Flash torn-write recovery and Gen 1 rollback.")
        return True
    finally:
        if os.path.exists(nvm_file):
            os.remove(nvm_file)

def test_nc90_str710_power_loss_recovery():
    """
    NC-90: ST STR710RZ: Verifying Bank 1 Data Flash Cross-Process Power-Loss & Torn-Write Rollback.
    """
    import tempfile, struct, zlib
    print("-" * 70)
    print(">>> [NC-90] ST STR710RZ: Verifying Bank 1 Flash Cross-Process Power-Loss Recovery...")
    print("-" * 70)

    with tempfile.NamedTemporaryFile(prefix="str710_dflash_", suffix=".bin", delete=False) as tf:
        nvm_file = tf.name
    try:
        with open(nvm_file, "wb") as f:
            f.write(b"\xFF" * 16384)

        cmd = [
            QEMU_ARM,
            "-M", "str710-eval",
            "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf",
            "-nographic"
        ]

        env1 = os.environ.copy()
        env1["STR710_NVM_BACKING"] = nvm_file
        env1["STR710_FAULT_WRITE_N"] = "10"
        env1["STR710_FAULT_TEAR_BYTES"] = "4"
        p1 = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env1)
        time.sleep(0.8)
        p1.stdin.write("=\n")
        p1.stdin.flush()
        try:
            out1, err1 = p1.communicate(timeout=5.0)
        except subprocess.TimeoutExpired:
            p1.kill()
            out1, err1 = p1.communicate()
            raise AssertionError(f"[NC-90 FAILED] Run 1 timed out! stdout={out1!r} stderr={err1!r}")
        assert "[STR710-POWER-CUT] Injected torn write" in err1, f"[NC-90 FAILED] STR710 power-cut did not fire! stdout={out1!r} stderr={err1!r}"

        with open(nvm_file, "rb") as f:
            data = f.read()
        slot_a = data[0:64]
        slot_b = data[0x2000 : 0x2000 + 64]

        magic_a, gen_a, seq_a = struct.unpack("<III", slot_a[:12])
        commit_a, crc_a = struct.unpack("<II", slot_a[56:64])
        calc_crc_a = zlib.crc32(slot_a[:60]) & 0xFFFFFFFF
        assert magic_a == 0x4A524E4C and gen_a == 1 and seq_a == 0xA5000001, "[NC-90 FAILED] Slot A header mismatch!"
        assert commit_a == 0xC001C0DE and crc_a == calc_crc_a, "[NC-90 FAILED] Slot A CRC/commit mismatch!"

        magic_b, gen_b, _ = struct.unpack("<III", slot_b[:12])
        commit_b, crc_b = struct.unpack("<II", slot_b[56:64])
        assert magic_b == 0x4A524E4C and gen_b == 2, "[NC-90 FAILED] Slot B torn prefix missing!"
        assert commit_b == 0xFFFFFFFF and crc_b == 0xFFFFFFFF, "[NC-90 FAILED] Slot B was not torn!"

        env2 = os.environ.copy()
        env2["STR710_NVM_BACKING"] = nvm_file
        p2 = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env2)
        time.sleep(0.8)
        p2.stdin.write("=\n")
        p2.stdin.flush()
        time.sleep(0.8)
        p2.terminate()
        stdout2, _ = p2.communicate(timeout=3.0)
        require_in_stdout("SRAM Canary Wiped (Cold Boot Verified) [PASS]", stdout2, "[NC-90 FAILED] SRAM canary survived!")
        require_in_stdout("Torn Write Detected at Slot B -> Discarded [PASS]", stdout2, "[NC-90 FAILED] Torn write not discarded!")
        require_in_stdout("Recovered Gen 1 (seq=0xA5000001) [PASS]", stdout2, "[NC-90 FAILED] Gen 1 recovery failed!")
        require_not_in_stdout("[FAIL]", stdout2, "[NC-90 FAILED] Firmware reported FAIL!")

        print("✅ [NC-90 PASS] ST STR710RZ Bank 1 Flash verified cross-process torn-write recovery and Gen 1 rollback.")
        return True
    finally:
        if os.path.exists(nvm_file):
            os.remove(nvm_file)

def test_nc91_uart_hardware_overrun_fuzz():
    """
    NC-91: NXP K64F, K66F, ATSAME70 & ST STR710: Verifying Hardware UART/USART Loopback Overrun & Recovery.
    """
    print("-" * 70)
    print(">>> [NC-91] K64F, K66F, ATSAME70 & STR710: Verifying UART Hardware Overrun & Recovery...")
    print("-" * 70)

    cases = [
        ("K64F", "frdm-k64f", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k64f_demo/build/frdm_k64f_demo.elf", "S1.OR Latched on 20-byte Burst [PASS]", "K64F UART0 Clean Recovery 0x5A [PASS]"),
        ("K66F", "mk66fn2m0", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k66f_demo/build/frdm_k66f_demo.elf", "S1.OR Latched on 20-byte Burst [PASS]", "K66F UART0 Clean Recovery 0x5A [PASS]"),
        ("ATSAME70", "sam-e70-xplained", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf", "US_CSR.OVRE Latched on Unread RHR [PASS]", "ATSAME70 USART1 Clean Recovery 0x5A [PASS]"),
        ("STR710", "str710-eval", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf", "UART0_SR.OE Latched on 70-byte Burst [PASS]", "STR710 UART0 Clean Recovery 0x5A [PASS]"),
    ]
    for label, machine, elf, latch_msg, rec_msg in cases:
        cmd = [QEMU_ARM, "-M", machine, "-kernel", elf, "-nographic"]
        stdout, _ = run_qemu_interactive(cmd, input_payload="_\n", timeout=5.0, wait_before_write=0.8, wait_after_write=0.8)
        require_in_stdout(latch_msg, stdout, f"[NC-91 {label} FAILED] Overrun flag did not latch!")
        require_in_stdout(rec_msg, stdout, f"[NC-91 {label} FAILED] Clean recovery 0x5A failed!")
        require_not_in_stdout("[FAIL]", stdout, f"[NC-91 {label} FAILED] Firmware reported FAIL!")
    print("✅ [NC-91 PASS] K64F, K66F, ATSAME70 & STR710 verified hardware UART overrun latching, clearing & clean 0x5A recovery.")
    return True

def test_nc92_samd_sercom_overrun_fuzz():
    """
    NC-92: SAM D20, SAM D51 & PIC32CX-SG: Verifying SERCOM Hardware Overrun (BUFOVF) & Recovery.
    """
    print("-" * 70)
    print(">>> [NC-92] SAMD20, SAMD51 & PIC32CX: Verifying SERCOM Hardware Overrun & Recovery...")
    print("-" * 70)
    cases = [
        ("SAMD20", "atsamd20e18a", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/samd_smoke_tests/verify_fuzz_samd20.elf", "SAMD20 STATUS.BUFOVF & INTFLAG.ERROR Latched [PASS]", "SAMD20 SERCOM1 Clean Recovery 0x5A [PASS]"),
        ("SAMD51", "atsamd51p19a", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/samd_smoke_tests/verify_fuzz_samd51.elf", "SAMD51/PIC32CX STATUS.BUFOVF & INTFLAG.ERROR Latched [PASS]", "SAMD51/PIC32CX SERCOM0 Clean Recovery 0x5A [PASS]"),
        ("PIC32CX", "pic32cx-sg41-cult", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/samd_smoke_tests/verify_fuzz_samd51.elf", "SAMD51/PIC32CX STATUS.BUFOVF & INTFLAG.ERROR Latched [PASS]", "SAMD51/PIC32CX SERCOM0 Clean Recovery 0x5A [PASS]"),
    ]
    for label, machine, elf, latch_msg, rec_msg in cases:
        cmd = [QEMU_ARM, "-M", machine, "-kernel", elf, "-nographic"]
        stdout, _ = run_qemu_interactive(cmd, input_payload="", timeout=4.0, wait_before_write=0.0, wait_after_write=0.8)
        require_in_stdout(latch_msg, stdout, f"[NC-92 {label} FAILED] BUFOVF did not latch!")
        require_in_stdout(rec_msg, stdout, f"[NC-92 {label} FAILED] Clean recovery 0x5A failed!")
        require_not_in_stdout("[FAIL]", stdout, f"[NC-92 {label} FAILED] Firmware reported FAIL!")
    print("✅ [NC-92 PASS] SAMD20, SAMD51 & PIC32CX-SG verified SERCOM BUFOVF latching, W1C clearing & clean 0x5A recovery.")
    return True

def test_nc93_rx66n_sci0_overrun_fuzz():
    """
    NC-93: Renesas RX66N: Verifying SCI0 Hardware Overrun (SSR.ORER) via Chardev Burst & Recovery.
    """
    print("-" * 70)
    print(">>> [NC-93] Renesas RX66N: Verifying SCI0 Chardev Burst Overrun & Recovery...")
    print("-" * 70)
    cmd = [
        QEMU_RX,
        "-M", "target-board-rx66n",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/rx66n_blinky/build/rx66n_blinky.elf",
        "-nographic"
    ]
    stdout, _ = run_qemu_interactive(cmd, input_payload="", timeout=6.0, wait_before_write=0.0, wait_after_write=2.5)
    require_in_stdout("RX66N SCI0 SSR.ORER Latched on Burst [PASS]", stdout, "[NC-93 FAILED] SCI0 SSR.ORER did not latch on burst!")
    require_in_stdout("RX66N SCI0 Clean Recovery 0x5A [PASS]", stdout, "[NC-93 FAILED] SCI0 clean recovery failed!")
    require_not_in_stdout("[FAIL]", stdout, "[NC-93 FAILED] Firmware reported FAIL!")
    print("✅ [NC-93 PASS] Renesas RX66N SCI0 verified hardware SSR.ORER latching on burst and clean recovery.")
    return True

def test_nc94_rx66n_qspi_xip_gating():
    """
    NC-94: Renesas RX66N: Verifying QSPI Controller (@ 0x00090000), SPE=0 XIP Rejection & JEDEC ID.
    """
    print("-" * 70)
    print(">>> [NC-94] Renesas RX66N: Verifying QSPI SPE=0 XIP Rejection & JEDEC 0xEF4018...")
    print("-" * 70)
    cmd = [
        QEMU_RX,
        "-M", "target-board-rx66n",
        "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/rx66n_blinky/build/rx66n_blinky.elf",
        "-nographic"
    ]
    stdout, _ = run_qemu_interactive(cmd, input_payload="", timeout=6.0, wait_before_write=0.0, wait_after_write=2.5)
    require_in_stdout("Base Register: 0x00090000 | XIP Base Window: 0x60000000 [PASS]", stdout, "[NC-94 FAILED] RX66N QSPI XIP/Base check failed!")
    require_in_stdout("Flash ID Read: 0xEF4018 (Winbond W25Q128JV Quad-SPI) [PASS]", stdout, "[NC-94 FAILED] RX66N QSPI JEDEC ID mismatch!")
    require_in_stdout(">>> [QSPI] Memory-Mapped External Flash: PASS", stdout, "[NC-94 FAILED] RX66N QSPI test failed!")
    require_not_in_stdout("[FAIL]", stdout, "[NC-94 FAILED] Firmware reported FAIL!")
    print("✅ [NC-94 PASS] Renesas RX66N QSPI verified SPE=0 XIP rejection, JEDEC 0xEF4018, and 0x60000000 XIP R/W.")
    return True

def test_nc95_multi_master_bridge_stress():
    """
    NC-95: RX66N, STR710 & SAMD20: Verifying Multi-Master / Cross-Bridge Concurrent Hardware Stress.
    """
    print("-" * 70)
    print(">>> [NC-95] RX66N, STR710 & SAMD20: Verifying Multi-Master & Bridge Concurrent Stress...")
    print("-" * 70)
    out_rx, _ = run_qemu_interactive(
        [QEMU_RX, "-M", "target-board-rx66n", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/rx66n_blinky/build/rx66n_blinky.elf", "-nographic"],
        input_payload="", timeout=7.5, wait_before_write=0.0, wait_after_write=3.5
    )
    require_in_stdout("BSC BUSPRI=0x5555 & DMACA 256B Burst Integrity [PASS]", out_rx, "[NC-95 RX66N FAILED] BSC/DMACA stress failed!")
    require_not_in_stdout("[FAIL]", out_rx, "[NC-95 RX66N FAILED] Firmware reported FAIL!")

    out_str, _ = run_qemu_interactive(
        [QEMU_ARM, "-M", "str710-eval", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf", "-nographic"],
        input_payload="z\n", timeout=5.0, wait_before_write=0.8, wait_after_write=0.8
    )
    require_in_stdout("Cross-Bridge Bus:   APB1 (UART0) & APB2 (BSPI0) Concurrent Stress [PASS]", out_str, "[NC-95 STR710 FAILED] APB1/APB2 stress failed!")
    require_not_in_stdout("[FAIL]", out_str, "[NC-95 STR710 FAILED] Firmware reported FAIL!")

    out_d20, _ = run_qemu_interactive(
        [QEMU_ARM, "-M", "atsamd20e18a", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/samd_smoke_tests/verify_fuzz_samd20.elf", "-nographic"],
        input_payload="", timeout=4.0, wait_before_write=0.0, wait_after_write=0.8
    )
    require_in_stdout("[STRESS-HW] SAMD20 AHB-APB Concurrent Bridge Stress [PASS]", out_d20, "[NC-95 SAMD20 FAILED] AHB-APB stress failed!")
    require_not_in_stdout("[FAIL]", out_d20, "[NC-95 SAMD20 FAILED] Firmware reported FAIL!")

    print("✅ [NC-95 PASS] RX66N (BSC+DMACA), STR710 (APB1+APB2) & SAMD20 (AHB-APB) verified concurrent hardware stress.")
    return True

def test_nc96_samd_lin_rs485_hw():
    """
    NC-96: SAM D20, SAM D51 & PIC32CX-SG: Verifying SERCOM LIN Master & RS-485 Auto-TE/DE Hardware Gating.
    """
    print("-" * 70)
    print(">>> [NC-96] SAMD20, SAMD51 & PIC32CX: Verifying SERCOM LIN & RS-485 HW Gating...")
    print("-" * 70)
    cases = [
        ("SAMD20", "atsamd20e18a", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/samd_smoke_tests/verify_fuzz_samd20.elf",
         "[LIN-HW] SAMD20 SERCOM1 LIN Master Header & TXEN Gating [PASS]",
         "[RS485-HW] SAMD20 SERCOM1 RS-485 Auto-TE/DE & TXEN Gating [PASS]"),
        ("SAMD51", "atsamd51p19a", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/samd_smoke_tests/verify_fuzz_samd51.elf",
         "[LIN-HW] SAMD51/PIC32CX SERCOM0 LIN Master Header & TXEN Gating [PASS]",
         "[RS485-HW] SAMD51/PIC32CX SERCOM0 RS-485 Auto-TE/DE & TXEN Gating [PASS]"),
        ("PIC32CX", "pic32cx-sg41-cult", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/samd_smoke_tests/verify_fuzz_samd51.elf",
         "[LIN-HW] SAMD51/PIC32CX SERCOM0 LIN Master Header & TXEN Gating [PASS]",
         "[RS485-HW] SAMD51/PIC32CX SERCOM0 RS-485 Auto-TE/DE & TXEN Gating [PASS]"),
    ]
    for label, machine, elf, lin_msg, rs_msg in cases:
        stdout, _ = run_qemu_interactive([QEMU_ARM, "-M", machine, "-kernel", elf, "-nographic"], input_payload="", timeout=4.0, wait_before_write=0.0, wait_after_write=0.8)
        require_in_stdout(lin_msg, stdout, f"[NC-96 {label} FAILED] LIN Master check failed!")
        require_in_stdout(rs_msg, stdout, f"[NC-96 {label} FAILED] RS-485 check failed!")
        require_not_in_stdout("[FAIL]", stdout, f"[NC-96 {label} FAILED] Firmware reported FAIL!")
    print("✅ [NC-96 PASS] SAMD20, SAMD51 & PIC32CX-SG verified SERCOM LIN Master & RS-485 HW gating.")
    return True

def test_nc97_k66f_dspi_fifo_hw():
    """
    NC-97: NXP FRDM-K66F: Verifying DSPI0 4-Word Hardware FIFO & MDIS/HALT Gating.
    """
    print("-" * 70)
    print(">>> [NC-97] NXP FRDM-K66F: Verifying DSPI0 4-Word HW FIFO & MDIS/HALT Gating...")
    print("-" * 70)
    cmd = [QEMU_ARM, "-M", "mk66fn2m0", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k66f_demo/build/frdm_k66f_demo.elf", "-nographic"]
    stdout, _ = run_qemu_interactive(cmd, input_payload="#\n", timeout=5.0, wait_before_write=0.8, wait_after_write=0.8)
    require_in_stdout("[DSPI-FIFO-HW] K66F DSPI0 4-Word FIFO & MDIS Gating [PASS]", stdout, "[NC-97 FAILED] K66F DSPI0 FIFO check failed!")
    require_not_in_stdout("[FAIL]", stdout, "[NC-97 FAILED] Firmware reported FAIL!")
    print("✅ [NC-97 PASS] NXP FRDM-K66F DSPI0 verified 4-word HW FIFO occupancy & MDIS/HALT gating.")
    return True

def test_nc98_hw_fifo_management():
    """
    NC-98: ATSAME70 (MCAN0 RxFIFO0), RX66N (QSPI FIFO), SAMD51 & PIC32CX (SERCOM v2 DATA32B):
    Verifying genuine hardware FIFO occupancy, acknowledge/drain & register contract.
    """
    print("-" * 70)
    print(">>> [NC-98] ATSAME70, RX66N, SAMD51 & PIC32CX: Verifying Hardware FIFO Management...")
    print("-" * 70)
    out_e70, _ = run_qemu_interactive(
        [QEMU_ARM, "-M", "sam-e70-xplained", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf", "-nographic"],
        input_payload="#\n", timeout=5.0, wait_before_write=0.8, wait_after_write=0.8
    )
    require_in_stdout("[FIFO-HW] ATSAME70 MCAN0 RXF0S 0->1->0 & RF0N [PASS]", out_e70, "[NC-98 SAME70 FAILED] MCAN0 FIFO check failed!")
    require_not_in_stdout("[FAIL]", out_e70, "[NC-98 SAME70 FAILED] Firmware reported FAIL!")

    out_rx, _ = run_qemu_interactive(
        [QEMU_RX, "-M", "target-board-rx66n", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/rx66n_blinky/build/rx66n_blinky.elf", "-nographic"],
        input_payload="", timeout=7.5, wait_before_write=0.0, wait_after_write=3.5
    )
    require_in_stdout("QSPI FIFO Occupancy: 0->3->2->0 & SPRF Verified [PASS]", out_rx, "[NC-98 RX66N FAILED] QSPI FIFO occupancy failed!")
    require_not_in_stdout("[FAIL]", out_rx, "[NC-98 RX66N FAILED] Firmware reported FAIL!")

    elf_d51 = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/samd_smoke_tests/verify_fuzz_samd51.elf"
    for label, mach in [("SAMD51", "atsamd51p19a"), ("PIC32CX", "pic32cx-sg41-cult")]:
        out_s, _ = run_qemu_interactive([QEMU_ARM, "-M", mach, "-kernel", elf_d51, "-nographic"], input_payload="", timeout=4.0, wait_before_write=0.0, wait_after_write=0.8)
        require_in_stdout("[FIFO-HW] SAMD51/PIC32CX SERCOM0 CTRLC.DATA32B Verified [PASS]", out_s, f"[NC-98 {label} FAILED] CTRLC.DATA32B failed!")
        require_not_in_stdout("[FAIL]", out_s, f"[NC-98 {label} FAILED] Firmware reported FAIL!")

    print("✅ [NC-98 PASS] ATSAME70 (MCAN0), RX66N (QSPI), SAMD51 & PIC32CX (SERCOM v2) verified HW FIFO management.")
    return True

def test_nc99_rx66n_str710_lin_rs485_hw():
    """
    NC-99: Renesas RX66N & ST STR710RZ: Verifying LIN/RS-485 Hardware TE/Run Gating & Sync 0x55.
    """
    print("-" * 70)
    print(">>> [NC-99] RX66N & STR710RZ: Verifying LIN/RS-485 Hardware TE/Run Gating...")
    print("-" * 70)
    out_rx, _ = run_qemu_interactive(
        [QEMU_RX, "-M", "target-board-rx66n", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/rx66n_blinky/build/rx66n_blinky.elf", "-nographic"],
        input_payload="", timeout=7.5, wait_before_write=0.0, wait_after_write=3.5
    )
    require_in_stdout("[LIN-RS485-HW] RX66N SCI0 Sync 0x55 & TE=0 Gating [PASS]", out_rx, "[NC-99 RX66N FAILED] SCI0 LIN/RS-485 gating failed!")
    require_not_in_stdout("[FAIL]", out_rx, "[NC-99 RX66N FAILED] Firmware reported FAIL!")

    out_str, _ = run_qemu_interactive(
        [QEMU_ARM, "-M", "str710-eval", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf", "-nographic"],
        input_payload="#\n", timeout=5.0, wait_before_write=0.8, wait_after_write=0.8
    )
    require_in_stdout("[LIN-RS485-HW] STR710 UART0 Sync 0x55 & Run=0 Gating [PASS]", out_str, "[NC-99 STR710 FAILED] UART0 LIN/RS-485 gating failed!")
    require_not_in_stdout("[FAIL]", out_str, "[NC-99 STR710 FAILED] Firmware reported FAIL!")

    print("✅ [NC-99 PASS] Renesas RX66N & ST STR710RZ verified LIN/RS-485 hardware gating & sync 0x55.")
    return True

def test_nc100_samd20_tc_pwm_stop():
    """
    NC-100: Microchip SAM D20: Verifying TC0 v1 NPWM + CTRLBSET.CMD=STOP hardware halt (No TCC on D20).
    """
    print("-" * 70)
    print(">>> [NC-100] SAM D20: Verifying TC0 NPWM + CTRLBSET.CMD=STOP...")
    print("-" * 70)
    out, _ = run_qemu_interactive(
        [QEMU_ARM, "-M", "atsamd20e18a", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/samd_smoke_tests/verify_tc_tcc_d20.elf", "-nographic"],
        input_payload="", timeout=5.0, wait_before_write=0.0, wait_after_write=0.8
    )
    require_in_stdout("[PASS] NC-100: TC0 NPWM + CTRLBSET.CMD=STOP Halted Cleanly (No TCC on D20)", out, "[NC-100 FAILED] SAM D20 TC0 NPWM + CMD=STOP failed!")
    require_not_in_stdout("[FAIL]", out, "[NC-100 FAILED] Firmware reported FAIL!")
    print("✅ [NC-100 PASS] SAM D20 TC0 NPWM + CTRLBSET.CMD=STOP verified (no TCC in D20 silicon).")
    return True

def test_nc101_k66f_usb0_enable_gating():
    """
    NC-101: NXP FRDM-K66F: Verifying USB0 Enable Gating (CTL.USBEN=0) & W1C Reset.
    """
    print("-" * 70)
    print(">>> [NC-101] NXP FRDM-K66F: Verifying USB0 Enable Gating (CTL.USBEN=0) & W1C Reset...")
    print("-" * 70)
    out, _ = run_qemu_interactive(
        [QEMU_ARM, "-M", "mk66fn2m0", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k66f_demo/build/frdm_k66f_demo.elf", "-nographic"],
        input_payload="u\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8
    )
    require_in_stdout("[NC-K66F-USB-ENABLE] NXP K66F USB0 Enable Gating & W1C Reset: [PASS]", out, "[NC-101 FAILED] K66F USB0 failed enable gating or bus reset W1C!")
    require_not_in_stdout("[FAIL]", out, "[NC-101 FAILED] Firmware reported FAIL!")
    print("✅ [NC-101 PASS] NXP FRDM-K66F USB0 Enable Gating & W1C Reset verified.")
    return True

def test_nc102_str710_usb_pdwn_fres_gating():
    """
    NC-102: ST STR710RZ: Verifying USB_CNTR PDWN/FRES Gating & DADDR/BTABLE Reset.
    """
    print("-" * 70)
    print(">>> [NC-102] ST STR710RZ: Verifying USB_CNTR PDWN/FRES Gating...")
    print("-" * 70)
    out, _ = run_qemu_interactive(
        [QEMU_ARM, "-M", "str710-eval", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf", "-nographic"],
        input_payload="u\n", timeout=5.0, wait_before_write=0.8, wait_after_write=0.8
    )
    require_in_stdout("[NC-STR710-USB-ENABLE] STR710 USB PDWN/FRES Gating & DADDR/BTABLE Reset: [PASS]", out, "[NC-102 FAILED] STR710 USB PDWN/FRES gating failed!")
    require_not_in_stdout("[FAIL]", out, "[NC-102 FAILED] Firmware reported FAIL!")
    print("✅ [NC-102 PASS] ST STR710RZ USB PDWN/FRES Gating & DADDR/BTABLE Reset verified.")
    return True

def test_nc106_str710_multi_instance_and_partial_mmio():
    """
    NC-106: ST STR710RZ: Verifying Multi-Instance Peripherals (UART1-3, I2C1, BSPI1, TIM1-3, IOPORT1-2, HDLC),
    independent APB1/APB2 clock gating, and partial 8-bit MMIO accesses to 16-bit registers.
    """
    print("-" * 70)
    print(">>> [NC-106] ST STR710RZ: Verifying Multi-Instance Peripherals & Partial MMIO...")
    print("-" * 70)
    out, _ = run_qemu_interactive(
        [QEMU_ARM, "-M", "str710-eval", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf", "-nographic"],
        input_payload="@\n", timeout=5.0, wait_before_write=0.8, wait_after_write=0.8
    )
    require_in_stdout("[NC-106] Multi-Instance (UART1-3, I2C1, BSPI1, TIM1-3, IOPORT1-2, HDLC) & Partial MMIO: [PASS]", out, "[NC-106 FAILED] STR710 multi-instance or partial MMIO failed!")
    require_in_stdout("[NC-107] Dynamic BOOTCR SRAM/Flash Remap @ 0x00000000: [PASS]", out, "[NC-107 FAILED] Dynamic BOOTCR remap failed!")
    require_in_stdout("[NC-108] EMI, TIM OCFA, UART TX IRQ & WDG Key Sequence: [PASS]", out, "[NC-108 FAILED] EMI/TIM OC/UART TX IRQ/WDG failed!")
    require_in_stdout("[NC-109] USB PMA (512B) & EP0R Toggle/rc_w0/USBLP: [PASS]", out, "[NC-109 FAILED] USB PMA/EP0R failed!")
    require_in_stdout("[NC-110] EIC Prio Stack, PCU PDIVR/PLL2CR & XTI Map: [PASS]", out, "[NC-110 FAILED] EIC stack/PCU/XTI failed!")
    require_not_in_stdout("[FAIL]", out, "[NC-106 FAILED] Firmware reported FAIL!")
    print("✅ [NC-106/NC-107 PASS] ST STR710RZ Multi-Instance Peripherals, Partial MMIO & Dynamic BOOTCR Remap verified.")
    return True

def test_nc103_same70_usbhs_gating():
    """
    NC-103: Microchip ATSAME70: Verifying USBHS (0x40038000) USBE/FRZCLK Gating & DEVICR W1C.
    """
    print("-" * 70)
    print(">>> [NC-103] ATSAME70: Verifying USBHS USBE/FRZCLK Gating & DEVICR W1C...")
    print("-" * 70)
    out, _ = run_qemu_interactive(
        [QEMU_ARM, "-M", "sam-e70-xplained", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf", "-nographic"],
        input_payload="u\n", timeout=5.0, wait_before_write=0.6, wait_after_write=0.8
    )
    require_in_stdout("[NC-SAME70-USBHS] ATSAME70 USBHS USBE/FRZCLK Gating & DEVICR W1C: [PASS]", out, "[NC-103 FAILED] ATSAME70 USBHS gating or W1C failed!")
    require_not_in_stdout("[FAIL]", out, "[NC-103 FAILED] Firmware reported FAIL!")
    print("✅ [NC-103 PASS] ATSAME70 USBHS USBE/FRZCLK gating, CLKUSABLE & DEVICR W1C verified.")
    return True

def test_nc104_k66f_sdhc_fatfs_hw():
    """
    NC-104: NXP FRDM-K66F: Verifying SDHC (0x400B1000) SDCLKEN=0 Gating & FAT32 BPB 0x55AA.
    """
    print("-" * 70)
    print(">>> [NC-104] NXP FRDM-K66F: Verifying SDHC Clock Gating & FAT32 BPB 0x55AA...")
    print("-" * 70)
    out, _ = run_qemu_interactive(
        [QEMU_ARM, "-M", "mk66fn2m0", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/frdm_k66f_demo/build/frdm_k66f_demo.elf", "-nographic"],
        input_payload="f\n", timeout=5.0, wait_before_write=0.4, wait_after_write=0.8
    )
    require_in_stdout("[NC-K66F-SDHC-CLOCK] NXP K66F SDHC Clock Gating & FAT32 BPB 0x55AA: [PASS]", out, "[NC-104 FAILED] K66F SDHC clock gating or BPB read failed!")
    require_not_in_stdout("[FAIL]", out, "[NC-104 FAILED] Firmware reported FAIL!")
    print("✅ [NC-104 PASS] NXP FRDM-K66F SDHC Clock Gating & FAT32 BPB 0x55AA verified.")
    return True

def test_nc105_sd_spi_fatfs_hw():
    """
    NC-105: SAMD20, SAMD51, PIC32CX, STR710RZ & RX66N: Verifying SD-over-SPI FatFs Block Storage (CMD0/8/55/ACMD41/58/17/24 + ENABLE=0 Gating).
    """
    print("-" * 70)
    print(">>> [NC-105] SAMD20/51/PIC32CX/STR710/RX66N: Verifying SD-over-SPI FAT32 BPB & CMD24 R/W...")
    print("-" * 70)

    out_d20, _ = run_qemu_interactive(
        [QEMU_ARM, "-M", "atsamd20e18a", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/samd_smoke_tests/verify_fuzz_samd20.elf", "-nographic"],
        input_payload="", timeout=4.0, wait_before_write=0.0, wait_after_write=0.8
    )
    require_in_stdout("[FATFS-SD-SPI] SAMD20 SERCOM1 SD-SPI FAT32 BPB & CMD24 R/W [PASS]", out_d20, "[NC-105 SAMD20 FAILED] SD-SPI failed!")
    require_not_in_stdout("[FAIL]", out_d20, "[NC-105 SAMD20 FAILED] Firmware reported FAIL!")

    elf_d51 = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/samd_smoke_tests/verify_fuzz_samd51.elf"
    for label, mach in [("SAMD51", "atsamd51p19a"), ("PIC32CX", "pic32cx-sg41-cult")]:
        out_s, _ = run_qemu_interactive([QEMU_ARM, "-M", mach, "-kernel", elf_d51, "-nographic"], input_payload="", timeout=4.0, wait_before_write=0.0, wait_after_write=0.8)
        require_in_stdout("[FATFS-SD-SPI] SAMD51/PIC32CX SERCOM0 SD-SPI FAT32 BPB & CMD24 R/W [PASS]", out_s, f"[NC-105 {label} FAILED] SD-SPI failed!")
        require_not_in_stdout("[FAIL]", out_s, f"[NC-105 {label} FAILED] Firmware reported FAIL!")

    out_str, _ = run_qemu_interactive(
        [QEMU_ARM, "-M", "str710-eval", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/str710_demo/build/str710_demo.elf", "-nographic"],
        input_payload="f\n", timeout=5.0, wait_before_write=0.8, wait_after_write=0.8
    )
    require_in_stdout("[FATFS-SD-SPI] STR710 BSPI0 SD-SPI FAT32 BPB & CMD24 R/W [PASS]", out_str, "[NC-105 STR710 FAILED] SD-SPI failed!")
    require_not_in_stdout("[FAIL]", out_str, "[NC-105 STR710 FAILED] Firmware reported FAIL!")

    out_rx, _ = run_qemu_interactive(
        [QEMU_RX, "-M", "target-board-rx66n", "-kernel", "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/rx66n_blinky/build/rx66n_blinky.elf", "-nographic"],
        input_payload="", timeout=7.5, wait_before_write=0.0, wait_after_write=3.5
    )
    require_in_stdout("[FATFS-SD-SPI] RX66N QSPI SD-SPI FAT32 BPB & CMD24 R/W [PASS]", out_rx, "[NC-105 RX66N FAILED] SD-SPI failed!")
    require_not_in_stdout("[FAIL]", out_rx, "[NC-105 RX66N FAILED] Firmware reported FAIL!")

    print("✅ [NC-105 PASS] All 5 SPI-backed FatFs targets verified SD-SPI init, FAT32 BPB, CMD24 R/W & ENABLE=0 gating.")
    return True

def main():
    print("=" * 70)
    print("      MCU SIMULATION ECOSYSTEM - NEGATIVE CONTROLS CREDIBILITY SUITE")
    print("      Phase IV Qualification (Negative Oracles & Fault Containment)")
    print("=" * 70)

    tests = [
        ("NC-1 (ATSAME70 Dual-Bank Corrupted Rejection)", test_nc1_same70_checksum_rejection),
        ("NC-2 (NXP K64F Malformed Packet & Input Containment)", test_nc2_k64f_malformed_command_rejection),
        ("NC-3 (ST STR710 C_CAN AckError & Safe Table Rollback)", test_nc3_str710_can_ackerror_latching),
        ("NC-4 (Renesas RX66N Boundary Check & Swap Abort)", test_nc4_rx66n_hardware_boundary_checks),
        ("NC-5 (Peripheral Clock Gating MMIO Containment)", test_nc5_clock_gating_containment),
        ("NC-6 (Mid-Transfer Abort & eDMA Reset Containment)", test_nc6_dma_abort_containment),
        ("NC-7 (ATSAME70 D-Cache Barrier Coherency)", test_nc7_same70_cache_coherency),
        ("NC-8 (Illegal Memory / Bus Fault DMA Trap)", test_nc8_bus_fault_containment),
        ("NC-9 (Renesas RX66N ICU DTCER Transfer Gating)", test_nc9_rx66n_dtcer_gating),
        ("NC-10 (Renesas RX66N DTC Fault Containment)", test_nc10_rx66n_dtc_descriptor_fault),
        ("NC-11 (Renesas RX66N DTC IRQ Suppression)", test_nc11_rx66n_dtc_irq_clear),
        ("NC-12 (Renesas RX66N ELC Global Disable Isolation)", test_nc12_rx66n_elc_isolation),
        ("NC-13 (ATSAME70 ICM Tamper Latching)", test_nc13_same70_icm_tamper_detection),
        ("NC-14 (NXP K64F RNGA Output Underflow)", test_nc14_k64f_rnga_underflow_latching),
        ("NC-15 (NXP K64F EWM Out-of-Window Refresh Trap)", test_nc15_k64f_ewm_early_refresh_trap),
        ("NC-16 (Renesas RX66N POE3 Autonomous PWM Cutoff)", test_nc16_rx66n_poe3_autonomous_trip),
        ("NC-17 (Renesas RX66N POE3 Premature Recovery Lock)", test_nc17_rx66n_poe3_premature_recovery_lock),
        ("NC-18 (ATSAME70 D-Cache Stale RX Invalidation)", test_nc18_same70_dcache_stale_rx),
        ("NC-19 (ATSAME70 D-Cache Dirty TX Flush Barrier)", test_nc19_same70_dcache_dirty_tx),
        ("NC-20 (ATSAME70 GMAC Ring Wrap & Backpressure)", test_nc20_same70_gmac_ring_wrap),
        ("NC-21 (ST STR710 APB TIM0 Clock Gating)", test_nc21_str710_apb_clock_gating),
        ("NC-22 (ST STR710 RTC Standby Wakeup Vector)", test_nc22_str710_rtc_standby_wakeup),
        ("NC-23 (NXP K64F/K66F FlexCAN Filter Rejection)", test_nc23_k64f_flexcan_acceptance_filters),
        ("NC-24 (NXP K64F/K66F FlexCAN Overrun & Read Lock)", test_nc24_k64f_flexcan_overrun_and_lock),
        ("NC-25 (NXP K64F/K66F ENET PTP Virtual Clock & Scaling)", test_nc25_k64f_enet_ptp_clock_isolation),
        ("NC-26 (NXP K64F/K66F ENET Enhanced BD Timestamp & Rollover)", test_nc26_k64f_enet_ptp_timestamp_capture),
        ("NC-27 (Renesas RX66N USB-FS EP0 STALL Recovery)", test_nc27_rx66n_usbf_ep0_stall_recovery),
        ("NC-28 (Renesas RX66N USB-FS Pipe Boundary Enforcement)", test_nc28_rx66n_usbf_pipe_boundary_enforcement),
        ("NC-29 (PIC32CX DID Trap, NVMCTRL Lockout & QSPI Protection)", test_nc29_pic32cx_negative_controls),
        ("NC-30 (DMA Flash Write Trap & DBE Containment)", test_nc30_dma_flash_write_containment),
        ("NC-31 (WFI/WFE Wakeup with Masked PRIMASK & SEVONPEND)", test_nc31_wfi_masked_wakeup),
        ("NC-32 (Network & DMA Buffer Descriptor Alignment Trap)", test_nc32_descriptor_alignment),
        ("NC-33 (NXP K64F/K66F eDMA Minor Loop Signed MLOFF Stride)", test_nc33_edma_mloff_stride),
        ("NC-34 (ATSAME70 WDT Boot-Enable & Write-Once Lockout)", test_nc34_same70_wdt_write_once),
        ("NC-35 (Renesas RX66N SYSTEM.MSTPCR Boot Stop & PRCR Lock)", test_nc35_rx66n_system_mstpcr),
        ("NC-36 (ST STR710 RCCU Glitch-Free Clock Switch & Lock)", test_nc36_str710_rccu_clock_switch_lock),
        ("NC-37 (PIC32CX/SAMD51 TC0 SYNCBUSY & Write Collision Discard)", test_nc37_pic32cx_tc0_syncbusy_write_collision),
        ("NC-38 (ATSAME70 EEFC FKEY Validation & FCMDE Latch)", test_nc38_same70_eefc_fkey_violation),
        ("NC-39 (NXP K64F FTFE CCIF Launch Gating on ACCERR & W1C)", test_nc39_k64f_ftfe_accerr_launch_gating),
        ("NC-40 (ATSAME70 ICM Undefined Register Access Detection)", test_nc40_same70_icm_urad_detection),
        ("NC-41 (PIC32CX/SAMD51 SERCOM SPI BUFOVF Latch & W1C)", test_nc41_pic32cx_sercom_bufovf),
        ("NC-42 (ATSAME70 PMC Write Protection Mode & Status Latch)", test_nc42_same70_pmc_write_protection),
        ("NC-43 (NXP K64F SMC PMPROT Mode Gating & Write-Once Lock)", test_nc43_k64f_smc_pmprot_mode_gating),
        ("NC-44 (ST STR710 BSPI0 RX FIFO Overrun Latch & Clear)", test_nc44_str710_bspi_rofl),
        ("NC-45 (Renesas RX66N WDT Refresh Sequence & REFE Latch)", test_nc45_rx66n_wdt_refe),
        ("NC-46 (ATSAME70 DACC Channel Gating & WPMR Lockout)", test_nc46_same70_dacc_protection),
        ("NC-47 (PIC32CX TRNG Enable Gating & DATARDY Auto-Clear)", test_nc47_pic32cx_trng_gating),
        ("NC-48 (ATSAME70 TRNG Key Enforcement & Read-to-Clear DATRDY)", test_nc48_same70_trng_key_gating),
        ("NC-49 (NXP K64F WDOG Unlock Sequence & Protected Write Block)", test_nc49_k64f_wdog_unlock_sequence),
        ("NC-50 (ST STR710 Bosch C_CAN BTR & BRPE Gating)", test_nc50_str710_ccan_btr_gating),
        ("NC-51 (PIC32CX NVMCTRL CMDEX 0xA5 Enforcement & PROGE W1C)", test_nc51_pic32cx_nvmctrl_cmdex),
        ("NC-52 (ATSAME70 AES URAD Latching & SWRST Clear)", test_nc52_same70_aes_urad),
        ("NC-53 (NXP K64F RTC TIF Invariant, Counter Freeze & TSR Clearing)", test_nc53_k64f_rtc_tif),
        ("NC-54 (PIC32CX Dual DAC Channel Gating & Conversion Suppression)", test_nc54_pic32cx_dac_channel_gating),
        ("NC-55 (Renesas RX66N IWDT Refresh Sequence & REFE Latch)", test_nc55_rx66n_iwdt_refresh),
        ("NC-56 (ATSAME70 PWM Write Protection Key & WPSR Latching)", test_nc56_same70_pwm_wpcr),
        ("NC-57 (NXP K64F LLWU Wakeup & Filter Write-1-to-Clear)", test_nc57_k64f_llwu_w1c),
        ("NC-58 (ST STR710 UART0 Inactive Gating & FIFO Reset)", test_nc58_str710_uart0_inactive_gating),
        ("NC-59 (NXP K64F RNGA Cold Reset & CLRI W1C Handshake)", test_nc59_k64f_rnga_reset_underflow_clri),
        ("NC-60 (ATSAME70 RTT Alarm Latching & Read-to-Clear SR)", test_nc60_same70_rtt_alarm_rc),
        ("NC-61 (Renesas RX66N CMT0 CMCR Parity & Counter Freeze)", test_nc61_rx66n_cmt0_parity_freeze),
        ("NC-62 (ST STR710 BSPI0 BSPE Gating & Read-Only CSR2)", test_nc62_str710_bspi_bspe_gating),
        ("NC-63 (Microchip PIC32CX PAC WRCTRL Gating & Permanent LOCK)", test_nc63_pic32cx_pac_wrctrl_lock),
        ("NC-64 (NXP K64F LPTMR0 PSR Gating, CNR Read-Only & Reset)", test_nc64_k64f_lptmr_gating),
        ("NC-65 (ATSAME70 RTC Read-Only SR, SCCR Flag Clear & VER BCD)", test_nc65_same70_rtc_sccr_ver),
        ("NC-66 (ST STR710 TIM0 rc_w0 Flag Clearing & CNTR Reset)", test_nc66_str710_tim0_rcw0),
        ("NC-67 (Renesas RX66N S12AD ADDRn Read-Only & ADANSA0 Gating)", test_nc67_rx66n_s12ad_gating),
        ("NC-68 (ATSAME70 AFEC WPMR Key 0x414443 & Read-Only CDR)", test_nc68_same70_afec_wpmr_ro),
        ("NC-69 (Microchip PIC32CX TC SYNCBUSY Gating & Write Collision)", test_nc69_pic32cx_tc_syncbusy_gating),
        ("NC-70 (NXP K64F PDB0 SC w0c Clearing, LDOK Gating & CNT Read-Only)", test_nc70_k64f_pdb_w0c_gating),
        ("NC-71 (ST STR710 I2C0 PE Gating, Read-Only Status & SB Clear)", test_nc71_str710_i2c0_pe_gating),
        ("NC-72 (Renesas RX66N SCI0 Error Flags, Read-Only RDR & TE Invariants)", test_nc72_rx66n_sci0_error_gating),
        ("NC-73 (Microchip PIC32CX SERCOM I2C BUSSTATE Gating, SYNCBUSY & Stop Release)", test_nc73_pic32cx_sercom_i2c_busstate_gating),
        ("NC-74 (NXP K64F DSPI0 FIFO Gating on MDIS/HALT & Occupancy)", test_nc74_k64f_dspi_fifo_gating),
        ("NC-75 (NXP K64F SDHC Clock Gating & Command Rejection)", test_nc75_k64f_sdhc_clock_gating),
        ("NC-76 (NXP K64F USB0 Enable Gating & W1C Reset)", test_nc76_k64f_usb0_enable_gating),
        ("NC-77 (PIC32CX/SAMD51 AES Enable-Protection, Key Lockdown & NIST Vector)", test_nc77_pic32cx_aes_gating),
        ("NC-78 (ATSAME70 & PIC32CX Bus Matrix Protection & Arbitration)", test_nc78_bus_matrix_protection),
        ("NC-79 (ATSAME70 RS-485 Hardware Auto-Direction Control & Gating)", test_nc79_same70_rs485_direction),
        ("NC-80 (NXP K64F UART0 MODEM TXRTSE Hardware Direction & TC Gating)", test_nc80_k64f_rs485_direction),
        ("NC-81 (ATSAME70 USART1 Hardware LIN Master Mode Framing & Flag Clear)", test_nc81_same70_lin_framing),
        ("NC-82 (NXP K64F UART0 LIN Break Detect & W1C Interrupt Flag)", test_nc82_k64f_lin_break),
        ("NC-83 (ATSAME70 HSMCI Clock Gating, SD Card Init & FAT32 BPB Signature)", test_nc83_same70_hsmci_gating),
        ("NC-84 (NXP K64F MPU CESR Reset, Atomic Invalidation, RGDAAC & First-Error-Holds)", test_nc84_k64f_mpu_invariants),
        ("NC-85 (ATSAME70 HSMCI Cross-Process Power-Loss & Torn-Write Rollback)", test_nc85_same70_power_loss_recovery),
        ("NC-86 (ATSAMD20 NVMCTRL v1 Cross-Process Power-Loss & Torn-Write Rollback)", test_nc86_samd20_power_loss_recovery),
        ("NC-87 (ATSAMD51 & PIC32CX NVMCTRL v2 Cross-Process Power-Loss & Torn-Write Rollback)", test_nc87_samd51_pic32cx_power_loss_recovery),
        ("NC-88 (NXP K64F & K66F FTFE Cross-Process Power-Loss & Torn-Write Rollback)", test_nc88_k64f_k66f_power_loss_recovery),
        ("NC-89 (Renesas RX66N FACI Data Flash Cross-Process Power-Loss & Torn-Write Rollback)", test_nc89_rx66n_power_loss_recovery),
        ("NC-90 (ST STR710RZ Bank 1 Flash Cross-Process Power-Loss & Torn-Write Rollback)", test_nc90_str710_power_loss_recovery),
        ("NC-91 (K64F/K66F/SAME70/STR710 Hardware UART Overrun & Clean Recovery)", test_nc91_uart_hardware_overrun_fuzz),
        ("NC-92 (SAMD20/SAMD51/PIC32CX Hardware SERCOM BUFOVF Overrun & Recovery)", test_nc92_samd_sercom_overrun_fuzz),
        ("NC-93 (Renesas RX66N SCI0 Chardev Burst Overrun & Clean Recovery)", test_nc93_rx66n_sci0_overrun_fuzz),
        ("NC-94 (Renesas RX66N QSPI Controller, SPE=0 XIP Rejection & JEDEC 0xEF4018)", test_nc94_rx66n_qspi_xip_gating),
        ("NC-95 (RX66N, STR710 & SAMD20 Multi-Master / Cross-Bridge Concurrent Stress)", test_nc95_multi_master_bridge_stress),
        ("NC-96 (SAMD20, SAMD51 & PIC32CX SERCOM LIN Master & RS-485 HW Gating)", test_nc96_samd_lin_rs485_hw),
        ("NC-97 (NXP FRDM-K66F DSPI0 4-Word HW FIFO & MDIS/HALT Gating)", test_nc97_k66f_dspi_fifo_hw),
        ("NC-98 (ATSAME70 MCAN0, RX66N QSPI & SAMD51/PIC32CX HW FIFO Management)", test_nc98_hw_fifo_management),
        ("NC-99 (Renesas RX66N & ST STR710RZ LIN/RS-485 Hardware Gating)", test_nc99_rx66n_str710_lin_rs485_hw),
        ("NC-100 (Microchip SAM D20 TC0 NPWM + CTRLBSET.CMD=STOP)", test_nc100_samd20_tc_pwm_stop),
        ("NC-101 (NXP FRDM-K66F USB0 Enable Gating & W1C Reset)", test_nc101_k66f_usb0_enable_gating),
        ("NC-102 (ST STR710RZ USB_CNTR PDWN/FRES Gating & Reset)", test_nc102_str710_usb_pdwn_fres_gating),
        ("NC-103 (Microchip ATSAME70 USBHS USBE/FRZCLK Gating & DEVICR W1C)", test_nc103_same70_usbhs_gating),
        ("NC-104 (NXP FRDM-K66F SDHC Clock Gating & FAT32 BPB 0x55AA)", test_nc104_k66f_sdhc_fatfs_hw),
        ("NC-105 (SAMD20/51/PIC32CX/STR710/RX66N SD-over-SPI FatFs FAT32 & CMD24 R/W)", test_nc105_sd_spi_fatfs_hw),
        ("NC-106 (ST STR710RZ Multi-Instance Peripherals, Clock Gating & Partial MMIO)", test_nc106_str710_multi_instance_and_partial_mmio),
    ]

    results = {}
    all_passed = True
    for name, func in tests:
        try:
            passed = func()
            results[name] = "PASSED" if passed else "FAILED"
            if not passed:
                all_passed = False
        except Exception as e:
            print(f"❌ {name} EXCEPTION: {e}")
            results[name] = f"FAILED: {e}"
            all_passed = False

    print("\n" + "=" * 70)
    print("📊 NEGATIVE CONTROLS VALIDATION SUMMARY:")
    print("=" * 70)
    for name, status in results.items():
        print(f" - {name:<55}: {status}")

    print("=" * 70)
    if all_passed:
        print("🎉 ALL NEGATIVE CONTROLS VALIDATED: TEST SUITE EXHIBITS ZERO FALSE-PASSES!")
        sys.exit(0)
    else:
        print("⚠️ NEGATIVE CONTROLS FAILED: FALSE POSITIVES DETECTED.")
        sys.exit(1)

if __name__ == "__main__":
    main()
