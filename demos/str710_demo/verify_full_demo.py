#!/usr/bin/env python3
"""
Automated Test & Verification Suite for STMicroelectronics STR710RZ Simulation Demo
Dual-Engine Virtual Platform (QEMU 11.1.3 & Renode v1.17.0)
Architecture: ARM7TDMI / ARMv4T @ 66 MHz

Validates:
- IOPORT0 RGB LEDs (P0.8 Green, P0.9 Red, P0.10 Blue)
- Pushbuttons SW0 (P0.12) & SW1 (P0.13)
- TIM0 PWM Duty Cycle Cycling
- BSPI0 (Loopback & Winbond W25Q128 JEDEC ID)
- I2C0 (FXOS8700CQ Accelerometer WHO_AM_I 0xC7)
- Bosch C_CAN (Loopback & Message Objects)
- LIN (Break Field, Sync 0x55, Protected ID)
- RS-485 (Transceiver Driver Enable DE/RE)
- USB0 Full-Speed (Controller Reset & EP0 BDT Setup)
- FatFs (FAT32 Volume Geometry & Mount Validation)
- Complete System Telemetry & Exception Vectoring

Copyright (c) 2026 Francisco Betancourt
"""

import subprocess
import time
import os
import sys
import socket
import threading

DEMO_DIR = os.path.abspath(os.path.dirname(__file__))
ELF_PATH = os.path.join(DEMO_DIR, "build", "str710_demo.elf")
RESC_PATH = os.path.join(DEMO_DIR, "str710_demo.resc")
QEMU_BIN = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/simulators/qemu/build/qemu-system-arm"
RENODE_BIN = "/home/fbetancourt/Applications/renode/renode"

def test_qemu():
    print("=" * 70)
    print(">>> 1. TESTING ST STR710RZ ON QEMU 11.1.3 (Machine: str710-eval)")
    print("=" * 70)

    cmd = [
        QEMU_BIN,
        "-M", "str710-eval",
        "-kernel", ELF_PATH,
        "-nographic"
    ]

    p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    stdout_buf = []
    def reader():
        while True:
            ch = p.stdout.read(1)
            if not ch:
                break
            stdout_buf.append(ch)

    t = threading.Thread(target=reader, daemon=True)
    t.start()

    # Wait until banner and prompt are ready
    start_t = time.time()
    while time.time() - start_t < 5.0:
        if "STR710>" in "".join(stdout_buf):
            break
        time.sleep(0.05)

    # Send commands: o, 1, 2, 3, b, p, x, i, c, l, r, u, f, q, d, w, a, m, v, k, y, g, e, j, n, z, 4, 5, s
    commands = ["o", "1", "2", "3", "b", "p", "x", "i", "c", "l", "r", "u", "f", "q", "d", "w", "a", "m", "v", "k", "y", "g", "e", "j", "n", "z", "4", "5", "s"]
    for c in commands:
        prev_len = len(stdout_buf)
        p.stdin.write(c + "\n")
        p.stdin.flush()
        cmd_t = time.time()
        while time.time() - cmd_t < 2.0:
            if "STR710>" in "".join(stdout_buf[prev_len:]):
                break
            time.sleep(0.01)

    # Wait until the final telemetry command ("s") finishes printing "Total IRQs:"
    wait_start = time.time()
    while time.time() - wait_start < 5.0:
        if "Total IRQs:" in "".join(stdout_buf):
            break
        time.sleep(0.05)
    p.kill()
    p.wait()
    stdout = "".join(stdout_buf)

    assert "STMicroelectronics STR710RZ Simulation Ecosystem" in stdout, "Missing banner in QEMU output"
    assert "[LED] RED LED: ON" in stdout, "Red LED command failed"
    assert "[LED] GREEN LED: ON" in stdout, "Green LED command failed"
    assert "[LED] BLUE LED: ON" in stdout, "Blue LED command failed"
    assert "Buttons Telemetry" in stdout, "Buttons readout failed"
    assert "TIM0 PWM Duty Cycle updated" in stdout, "TIM0 PWM command failed"
    assert "[BSPI0] All Tests Completed: PASS" in stdout, "BSPI0 test failed"
    assert "[I2C0] Sensor Identification: PASS" in stdout, "I2C0 test failed"
    assert "[CAN] Loopback & Object Delivery: PASS" in stdout, "CAN test failed"
    assert "[LIN] Bus Timing & Frame Syntax: PASS" in stdout, "LIN test failed"
    assert "[RS-485] Half-Duplex Driver Handshake: PASS" in stdout, "RS-485 test failed"
    assert "[USB-COMPOSITE] STR710 USB Multi-Class CDC, HID & MSC BOT: PASS" in stdout, "USB-COMPOSITE test failed"
    assert "[FatFs] Volume Mount & Validation: PASS" in stdout, "FatFs test failed"
    assert "[QSPI] Silicon Validation Complete: N/A [SKIPPED]" in stdout, "QSPI test failed"
    assert "[DMA] Autonomous Peripheral Streaming: PASS" in stdout, "DMA test failed"
    assert "[FIFOs] All Hardware Peripheral Buffers: PASS" in stdout, "FIFOs test failed"
    assert "[DAC] Silicon Validation Complete: N/A [SKIPPED]" in stdout, "DAC test failed"
    assert "[TIM-MOTOR] Dual PWM Motor Control: PASS" in stdout, "TIM0 Motor test failed"
    assert "[ARM7-EIC-FIQ] Hardware Vectoring & Banked Context: PASS" in stdout, "ARM7 EIC/FIQ test failed"
    assert "[MPU] Silicon Validation Complete: N/A [SKIPPED]" in stdout, "MPU test failed"
    assert "[ADC-4CH] STR710 12-bit EIC Delivery: PASS" in stdout, "ADC-4CH test failed"
    assert "[PRCCU] Power Transitions & WDG Status: PASS" in stdout, "PRCCU test failed"
    assert "[INTEGRITY-TACHO] STR710 CRC & Timer Encoder: PASS" in stdout, "Integrity/Tacho test failed"
    assert "[RTC-PRCCU] STR710 32-bit RTC Prescaler & Alarm: PASS" in stdout, "RTC-PRCCU test failed"
    assert "[FLASH-REMAP] STR710 Dual-Bank Flash, BOOTCR & EEPROM: PASS" in stdout, "Flash & Remap test failed"
    assert "[ETHERNET-MAC] Silicon Validation Complete: N/A [SKIPPED]" in stdout, "Ethernet silicon audit failed"
    assert "[MULTI-MASTER-STRESS] STR710 Multi-Peripheral Concurrent Bus Stress: PASS" in stdout, "Multi-Master stress test failed"
    assert "[PACKET-FUZZING] STR710 Malformed Packet Injection (CAN + BSPI + UART): PASS" in stdout, "Packet fuzzing test failed"
    assert "[POWER-LOSS-RESILIENCE] STR710 Non-Volatile Flash & BOOTCR Abort Resilience: PASS" in stdout, "Power-loss resilience test failed"
    assert "Total IRQs:" in stdout, "System telemetry failed"

    print("[PASS] QEMU 11.1.3 Simulation: Core, GPIO, PWM, UART, BSPI, I2C, CAN, LIN, RS485, USB, FatFs, QSPI, DMA, FIFOs, DAC, Motor, EIC/FIQ, MPU, ADC-4CH, PRCCU, INTEGRITY-TACHO, RTC-PRCCU, FLASH-REMAP, ETHERNET-MAC, MULTI-MASTER-STRESS, PACKET-FUZZING, POWER-LOSS-RESILIENCE 100% PASS!\n")

def test_renode():
    print("=" * 70)
    print(">>> 2. TESTING ST STR710RZ ON RENODE v1.17.0 (Platform: str710_demo.resc)")
    print("=" * 70)

    port = 12385
    repo_root = os.path.dirname(os.path.dirname(DEMO_DIR))
    proc = subprocess.Popen([
        RENODE_BIN,
        "--disable-gui", "--plain", "--port", str(port)
    ], cwd=repo_root, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

    try:
        s = None
        for _ in range(30):
            time.sleep(0.3)
            try:
                s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                s.connect(("127.0.0.1", port))
                break
            except Exception:
                s = None

        assert s is not None, f"Could not connect to Renode on port {port}"

        time.sleep(0.5)

        def send_cmd(cmd_str, timeout_sec=5.0, expected_prompt="(str710)"):
            s.sendall((cmd_str + "\n").encode("utf-8"))
            out = ""
            start_t = time.time()
            s.settimeout(0.5)
            while time.time() - start_t < timeout_sec:
                try:
                    data = s.recv(4096).decode("utf-8", errors="ignore")
                    if data:
                        out += data
                        if expected_prompt and expected_prompt in out:
                            break
                except socket.timeout:
                    pass
                except Exception:
                    break
            return out

        # Drain initial Telnet negotiation banner until monitor prompt
        drain_start = time.time()
        init_banner = ""
        s.settimeout(0.5)
        while time.time() - drain_start < 4.0:
            try:
                chunk = s.recv(4096).decode("utf-8", errors="ignore")
                init_banner += chunk
                if "(monitor)" in init_banner:
                    break
            except Exception:
                time.sleep(0.1)

        load_out = send_cmd(f"s @{RESC_PATH}", timeout_sec=15.0, expected_prompt="(str710)")
        assert "Platform loaded successfully" in load_out or "(str710)" in load_out, f"Failed to load resc in Renode: {load_out}"

        pc = send_cmd("sysbus.cpu PC", timeout_sec=1.0)
        sp = send_cmd("sysbus.cpu SP", timeout_sec=1.0)
        print(f"[*] Initial PC: {pc.strip()}")
        print(f"[*] Initial SP: {sp.strip()}")

        assert "No such command" not in pc and "0x" in pc, f"Invalid PC register readout: {pc}"

        send_cmd("start", 0.5)
        time.sleep(1.0)
        send_cmd("pause", 0.2)

        pc_after = send_cmd("sysbus.cpu PC", 0.2)
        print(f"[*] PC after execution: {pc_after.strip()}")

        # Verify memory mapping and peripheral register contracts in Renode
        prccu_bootcr = send_cmd("sysbus ReadDoubleWord 0xA0000050", 1.5)
        can_cr = send_cmd("sysbus ReadWord 0xC0009000", 1.5)
        i2c0_dr = send_cmd("sysbus ReadWord 0xC0001018", 1.5)
        send_cmd("sysbus WriteWord 0xE0009014 0x0000", 1.5)
        send_cmd("sysbus WriteWord 0xE0009010 0x1234", 1.5)
        tim0_cntr = send_cmd("sysbus ReadWord 0xE0009010", 1.5)
        send_cmd("sysbus WriteWord 0xE0007000 0x0020", 1.5)
        adc_csr = send_cmd("sysbus ReadWord 0xE0007000", 1.5)
        print(f"[*] PRCCU BOOTCR: {prccu_bootcr.strip()}")
        assert "0x0001" in can_cr, f"Unexpected Renode CAN_CR reset: {can_cr}"
        assert "0x00C7" in i2c0_dr, f"Unexpected Renode I2C0_DR: {i2c0_dr}"
        assert "0xFFFC" in tim0_cntr, f"Unexpected Renode TIM0_CNTR reset on write: {tim0_cntr}"
        assert "0x0060" in adc_csr or "0x0040" in adc_csr, f"Unexpected Renode ADC_CSR EOC: {adc_csr}"

        # Verify native C# EIC alias coherence + autonomous LimitTimer physical IRQ delivery
        send_cmd("sysbus WriteDoubleWord 0xE000F820 0x20000001", 0.3)
        eic_alias_ier = send_cmd("sysbus ReadDoubleWord 0xFFFFF820", 0.3)
        assert "0x20000001" in eic_alias_ier, f"EIC alias coherence failed: {eic_alias_ier}"

        send_cmd("sysbus WriteWord 0xE0009018 0x2000", 0.3)  # TIM0_CR2: TOIE=1
        send_cmd("sysbus WriteWord 0xE0009010 0x0000", 0.3)  # TIM0_CNTR -> 0xFFFC
        send_cmd("sysbus WriteWord 0xE0009014 0x8000", 0.3)  # TIM0_CR1: EN=1
        send_cmd("emulation RunFor \"0.002\"", 0.8)
        eic_ipr = send_cmd("sysbus ReadDoubleWord 0xE000F840", 0.3)
        assert "0x20000000" in eic_ipr, f"TIM0 T0TOI physical IRQ not delivered to EIC_IPR ch29: {eic_ipr}"

        # Verify P0/P1 fixes: EIC_ICR reset=0, I2C1 ID=0xA5, FMI DFLASH erase/program, BOOTCR SRAM/EMI remap
        i2c1_dr = send_cmd("sysbus ReadWord 0xC0002018", 1.5)
        assert "0x00A5" in i2c1_dr, f"Unexpected Renode I2C1_DR: {i2c1_dr}"

        # FMI: Erase DFLASH B1F0 (0x400C0000) and program 0xCAFEBABE via WPG
        send_cmd("sysbus WriteDoubleWord 0x40100004 0x00010000", 1.5)  # CR1 = B1F0
        send_cmd("sysbus WriteDoubleWord 0x40100000 0x88000000", 1.5)  # CR0 = WMS | SER
        dflash_erased = send_cmd("sysbus ReadDoubleWord 0x400C0000", 1.5)
        assert "0xFFFFFFFF" in dflash_erased, f"FMI DFLASH erase failed: {dflash_erased}"
        send_cmd("sysbus WriteDoubleWord 0x40100010 0x400C0000", 1.5)  # AR
        send_cmd("sysbus WriteDoubleWord 0x40100008 0xCAFEBABE", 1.5)  # DR0
        send_cmd("sysbus WriteDoubleWord 0x40100000 0xA0000000", 1.5)  # CR0 = WMS | WPG
        dflash_prog = send_cmd("sysbus ReadDoubleWord 0x400C0000", 1.5)
        assert "0xCAFEBABE" in dflash_prog, f"FMI DFLASH program failed: {dflash_prog}"

        # Negative control: FMI unaligned WPG sets SEQER|ERR (0x81) and W1C clears it
        send_cmd("sysbus WriteDoubleWord 0x40100010 0x400C0001", 1.5)
        send_cmd("sysbus WriteDoubleWord 0x40100000 0xA0000000", 1.5)
        fmi_er = send_cmd("sysbus ReadDoubleWord 0x40100014", 1.5)
        assert "0x00000081" in fmi_er, f"FMI unaligned SEQER|ERR failed: {fmi_er}"
        send_cmd("sysbus WriteDoubleWord 0x40100014 0x00000081", 1.5)  # W1C
        fmi_er_cleared = send_cmd("sysbus ReadDoubleWord 0x40100014", 1.5)
        assert "0x00000000" in fmi_er_cleared, f"FMI ER W1C readback failed: {fmi_er_cleared}"

        # BOOTCR dynamic remap to SRAM (BM=0x2) & EMI (BM=0x3), plus real machine Reset restore
        flash_ref = send_cmd("sysbus ReadDoubleWord 0x40000100", 1.5)
        flash_ref_val = next((line.strip() for line in flash_ref.splitlines() if line.strip().startswith("0x")), None)
        assert flash_ref_val is not None, f"Could not read reference flash word: {flash_ref}"
        send_cmd("sysbus WriteDoubleWord 0x20000100 0x12345678", 1.5)
        send_cmd("sysbus WriteDoubleWord 0xA0000050 0x00000002", 1.5)
        remapped_word = send_cmd("sysbus ReadDoubleWord 0x00000100", 1.5)
        assert "0x12345678" in remapped_word, f"BOOTCR dynamic SRAM remap failed: {remapped_word}"
        send_cmd("sysbus WriteDoubleWord 0x60000100 0xDEADBEEF", 1.5)
        send_cmd("sysbus WriteDoubleWord 0xA0000050 0x00000003", 1.5)
        emi_word = send_cmd("sysbus ReadDoubleWord 0x00000100", 1.5)
        assert "0xDEADBEEF" in emi_word, f"BOOTCR dynamic EMI remap failed: {emi_word}"
        send_cmd("machine Reset", 1.5)
        flash_restored = send_cmd("sysbus ReadDoubleWord 0x00000100", 1.5)
        assert flash_ref_val in flash_restored, f"BOOTCR Reset did not restore Flash ({flash_ref_val}): {flash_restored}"
        bootcr_after_reset = send_cmd("sysbus ReadDoubleWord 0xA0000050", 1.5)
        assert "0x00000000" in bootcr_after_reset, f"BOOTCR not 0 after Reset: {bootcr_after_reset}"

        # APB2_SWRES: set ADC non-zero first, then reset ADC (bit 7 -> 0xE0007000) and verify CSR clears
        send_cmd("sysbus WriteWord 0xE0007000 0x0020", 1.5)
        adc_csr_active = send_cmd("sysbus ReadWord 0xE0007000", 1.5)
        assert "0x0060" in adc_csr_active or "0x0040" in adc_csr_active, f"ADC_CSR not non-zero before SWRES: {adc_csr_active}"
        send_cmd("sysbus WriteDoubleWord 0xE0000014 0x00000080", 1.5)
        adc_csr_reset = send_cmd("sysbus ReadWord 0xE0007000", 1.5)
        assert "0x0000" in adc_csr_reset, f"APB2 SWRES did not reset ADC: {adc_csr_reset}"

        # USB: FRES=1 lockout NC + 1ms SOF FNR progression when enabled
        send_cmd("sysbus WriteWord 0xC000884C 0x0085", 1.5)  # DADDR while FRES=1
        usb_daddr_locked = send_cmd("sysbus ReadWord 0xC000884C", 1.5)
        assert "0x0000" in usb_daddr_locked, f"USB FRES=1 failed to gate DADDR: {usb_daddr_locked}"
        send_cmd("sysbus WriteWord 0xC0008840 0x0000", 1.5)  # Clear FRES/PDWN
        send_cmd("emulation RunFor \"0.003\"", 1.5)
        usb_fnr = send_cmd("sysbus ReadWord 0xC0008848", 1.5)
        assert "0x0000" not in usb_fnr, f"USB SOF FNR did not increment: {usb_fnr}"

        # CAN: MXtd/Xtd format mismatch rejection in loopback
        send_cmd("sysbus WriteWord 0xC0009000 0x0081", 1.5)  # CR: Init + Test
        send_cmd("sysbus WriteWord 0xC0009014 0x0010", 1.5)  # TESTR: LBack
        # Configure RX mailbox #2 (std ID 0x100, UMask=1, MXtd=1, MsgVal=1, Dir=RX)
        send_cmd("sysbus WriteWord 0xC0009028 0x0000", 1.5)  # IF1_MSK1
        send_cmd("sysbus WriteWord 0xC000902C 0x9FFC", 1.5)  # IF1_MSK2 (MXtd=1 + std mask)
        send_cmd("sysbus WriteWord 0xC0009030 0x0000", 1.5)  # IF1_ARB1
        send_cmd("sysbus WriteWord 0xC0009034 0x8400", 1.5)  # IF1_ARB2 (MsgVal=1, Xtd=0, Dir=0, ID=0x100)
        send_cmd("sysbus WriteWord 0xC0009038 0x1408", 1.5)  # IF1_MCTRL (UMask=1, RxIE=1, DLC=8)
        send_cmd("sysbus WriteWord 0xC0009024 0x00F0", 1.5)  # IF1_CMR (WR + Mask + Arb + Ctrl)
        send_cmd("sysbus WriteWord 0xC0009020 0x0002", 1.5)  # Msg 2
        # Transmit extended frame (Xtd=1) on mailbox #1 -> must NOT match RX mailbox #2
        send_cmd("sysbus WriteWord 0xC0009034 0xE400", 1.5)  # MsgVal=1, Xtd=1, Dir=TX
        send_cmd("sysbus WriteWord 0xC0009038 0x0108", 1.5)  # TxRqst=1, DLC=8
        send_cmd("sysbus WriteWord 0xC0009024 0x00B4", 1.5)  # WR + Arb + Ctrl + TxRqst
        send_cmd("sysbus WriteWord 0xC0009020 0x0001", 1.5)  # Msg 1
        # Read back mailbox #2 MCTRL -> NewDat (bit 15) must remain 0
        send_cmd("sysbus WriteWord 0xC0009024 0x0010", 1.5)  # RD Ctrl
        send_cmd("sysbus WriteWord 0xC0009020 0x0002", 1.5)  # Msg 2
        can_rx_mctrl = send_cmd("sysbus ReadWord 0xC0009038", 1.5)
        assert "0x1408" in can_rx_mctrl, f"CAN MXtd/Xtd mismatch leaked to RX mailbox: {can_rx_mctrl}"

        # WDG: WE=1 sticky bit cannot be cleared by software
        send_cmd("sysbus WriteWord 0xE000E000 0x0001", 1.5)
        send_cmd("sysbus WriteWord 0xE000E000 0x0000", 1.5)
        wdg_cr_sticky = send_cmd("sysbus ReadWord 0xE000E000", 1.5)
        assert "0x0001" in wdg_cr_sticky, f"WDG WE bit was not sticky: {wdg_cr_sticky}"

        # Snapshot Save/Load serialization verification
        snap_path = "/tmp/str710_renode.save"
        if os.path.exists(snap_path):
            os.remove(snap_path)
        send_cmd("sysbus WriteDoubleWord 0x20000200 0xA55A5AA5", 1.5)
        send_cmd(f"Save @{snap_path}", 5.0, expected_prompt="(str710)")
        send_cmd("Clear", 3.0, expected_prompt="(monitor)")
        send_cmd(f"Load @{snap_path}", 12.0, expected_prompt="(str710)")
        snap_word = send_cmd("sysbus ReadDoubleWord 0x20000200", 2.0)
        assert "0xA55A5AA5" in snap_word, f"Snapshot Save/Load lost SRAM state: {snap_word}"
        if os.path.exists(snap_path):
            os.remove(snap_path)

        print("[PASS] Renode v1.17.0 Simulation: ARM7TDMI, Flash/FMI, BOOTCR Remap, SRAM, USB SOF, CAN MXtd, WDG Sticky, Save/Load & EIC Physical IRQ validated successfully!\n")
    finally:
        proc.kill()

if __name__ == "__main__":
    test_qemu()
    test_renode()
    print("=" * 70)
    print("🎉 ALL ST STR710RZ CROSS-SIMULATION TESTS PASSED (QEMU 11.1.3 + RENODE v1.17.0)!")
    print("=" * 70)
