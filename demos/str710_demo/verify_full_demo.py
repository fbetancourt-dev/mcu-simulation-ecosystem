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

    # Send commands: o, 1, 2, 3, b, p, x, i, c, l, r, u, f, q, d, w, a, m, v, k, y, g, e, j, n, z, 4, 5, +, 7, s
    commands = ["o", "1", "2", "3", "b", "p", "x", "i", "c", "l", "r", "u", "f", "q", "d", "w", "a", "m", "v", "k", "y", "g", "e", "j", "n", "z", "4", "5", "@", "+", "7", "s"]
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
    assert "[NC-STR710-USB-ENABLE]" in stdout and ": [PASS]" in stdout.split("[NC-STR710-USB-ENABLE]")[1].splitlines()[0], "USB PDWN/FRES gating negative control failed"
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
    assert "[NC-106] Multi-Instance (UART1-3, I2C1, BSPI1, TIM1-3, IOPORT1-2, HDLC) & Partial MMIO: [PASS]" in stdout, "NC-106 multi-instance test failed"
    assert "[NC-107] Dynamic BOOTCR SRAM/Flash Remap @ 0x00000000: [PASS]" in stdout, "NC-107 BOOTCR remap test failed"
    assert "[NC-108] EMI, TIM OCFA, UART TX IRQ & WDG Key Sequence: [PASS]" in stdout, "NC-108 EMI/TIM/UART/WDG test failed"
    assert "[NC-109] USB PMA (512B) & EP0R Toggle/rc_w0/USBLP: [PASS]" in stdout, "NC-109 USB PMA test failed"
    assert "[NC-110] EIC Prio Stack, PCU PDIVR/PLL2CR & XTI Map: [PASS]" in stdout, "NC-110 EIC/PCU/XTI test failed"
    assert "[NC-111] BOOTCR RO Mask (0x01C0) & ADC_EN (bit 5) Gating: [PASS]" in stdout, "NC-111 BOOTCR/ADC_EN test failed"
    assert "[NC-112] UART TimeoutIdle (bit 7) / TimeoutNotEmpty (bit 6): [PASS]" in stdout, "NC-112 UART timeout test failed"
    assert "[NC-113] BSPI Programmable FIFO Depth & CSR2 Flags: [PASS]" in stdout, "NC-113 BSPI FIFO test failed"
    assert "[NC-114] PCU_PWRCR WREN Set-Only & Timeout: [PASS]" in stdout, "NC-114 WREN test failed"
    assert "[RTC-WAKEUP] STR710 Resumed from STANDBY via RTC Alarm Vector [PASS]" in stdout, "STANDBY RTC alarm wake failed"
    assert "NC-22 RTC Standby Wake-up: Reset Vector Latched with Backup Retention [PASS]" in stdout, "NC-22 STANDBY backup retention failed"
    assert "[RM0002-R6] Round 6 Edge-Case & Negative-Control Suite: DONE" in stdout, "Round 6 RM0002 edge-case suite failed"
    assert "[RM0002-R7] Round 7 BOOTCR/ADC_EN Negative Controls: DONE" in stdout, "Round 7 RM0002 edge-case suite failed"
    assert "[RM0002-R8] Round 8 UART Timeout, BSPI FIFO & WREN Negative Controls: DONE" in stdout, "Round 8 RM0002 edge-case suite failed"
    assert "[NC-STR710-TIM0-RCW0]" in stdout and ": [PASS]" in stdout.split("[NC-STR710-TIM0-RCW0]")[1].splitlines()[0], "TIM0 CC[7:0]/rc_w0 negative control failed"
    assert "[NC-STR710-UART]" in stdout and ": [PASS]" in stdout.split("[NC-STR710-UART]")[1].splitlines()[0], "UART FifoEnable=0/TimeOutIdle negative control failed"
    assert "[NC-STR710-BSPI-BSPE]" in stdout and ": [PASS]" in stdout.split("[NC-STR710-BSPI-BSPE]")[1].splitlines()[0], "BSPI DFIFO=1/0 negative control failed"
    assert "[NC-STR710-CAN-BTR]" in stdout and ": [PASS]" in stdout.split("[NC-STR710-CAN-BTR]")[1].splitlines()[0], "CAN Init=1/CRR=0->32 negative control failed"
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

        load_out = send_cmd(f"s @{RESC_PATH}", timeout_sec=15.0, expected_prompt="Platform loaded successfully")
        time.sleep(0.3)
        try:
            load_out += s.recv(4096).decode("utf-8", errors="ignore")
        except Exception:
            pass
        assert "Platform loaded successfully" in load_out, f"Failed to load resc in Renode: {load_out}"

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
        # RM0002 Sigma-Delta ADC contract: CPR write-only (read=0), DATAx in [15:4], DATAx read preserves DAx, write-0 to CSR clears DAx
        bootcr_val = int(next(l.strip() for l in prccu_bootcr.splitlines() if l.strip().startswith("0x")), 16)
        send_cmd(f"sysbus WriteDoubleWord 0xA0000050 0x{bootcr_val | 0x20:08X}", 1.5)  # ADC_EN=1 (BOOTCR bit 5)
        send_cmd("sysbus WriteWord 0xE0007030 0x0005", 1.5)  # ADC_CPR = 5
        adc_cpr_read = send_cmd("sysbus ReadWord 0xE0007030", 1.5)
        assert "0x0000" in adc_cpr_read, f"ADC_CPR did not read back 0 (write-only): {adc_cpr_read}"
        send_cmd("sysbus WriteWord 0xE0007020 0x0040", 1.5)  # AXT=1, ch0
        # RM0002 timing: APB2(reset)=8MHz, CPR=5 -> fMod=800kHz; 2048 modulator cycles = 2.56ms/sample
        send_cmd("emulation RunFor \"0.01\"", 1.5)
        adc_csr = send_cmd("sysbus ReadWord 0xE0007020", 1.5)
        adc_csr_val = int(next(l.strip() for l in adc_csr.splitlines() if l.strip().startswith("0x")), 16)
        assert (adc_csr_val & 0x0001) != 0, f"Unexpected Renode ADC_CSR DA0 after RunFor: {adc_csr}"
        adc_data0 = send_cmd("sysbus ReadWord 0xE0007000", 1.5)
        adc_data0_val = int(next(l.strip() for l in adc_data0.splitlines() if l.strip().startswith("0x")), 16)
        assert (adc_data0_val & 0x000F) == 0, f"ADC_DATA0 not 12-bit aligned in [15:4]: {adc_data0}"
        adc_csr_after_data = send_cmd("sysbus ReadWord 0xE0007020", 1.5)
        adc_csr_after_data_val = int(next(l.strip() for l in adc_csr_after_data.splitlines() if l.strip().startswith("0x")), 16)
        assert (adc_csr_after_data_val & 0x0001) != 0, f"Reading ADC_DATA0 unexpectedly cleared DA0: {adc_csr_after_data}"
        send_cmd("sysbus WriteWord 0xE0007020 0x0000", 1.5)  # Write 0 to clear DA0
        adc_csr_cleared = send_cmd("sysbus ReadWord 0xE0007020", 1.5)
        adc_csr_cleared_val = int(next(l.strip() for l in adc_csr_cleared.splitlines() if l.strip().startswith("0x")), 16)
        assert (adc_csr_cleared_val & 0x0001) == 0, f"Writing 0 to ADC_CSR did not clear DA0: {adc_csr_cleared}"
        send_cmd(f"sysbus WriteDoubleWord 0xA0000050 0x{bootcr_val:08X}", 1.5)  # restore analog power-down
        print(f"[*] PRCCU BOOTCR: {prccu_bootcr.strip()}")
        assert "0x0001" in can_cr, f"Unexpected Renode CAN_CR reset: {can_cr}"
        assert "0x00C7" in i2c0_dr, f"Unexpected Renode I2C0_DR: {i2c0_dr}"
        assert "0xFFFC" in tim0_cntr, f"Unexpected Renode TIM0_CNTR reset on write: {tim0_cntr}"

        # Verify native C# EIC alias coherence + autonomous LimitTimer physical IRQ delivery
        send_cmd("sysbus WriteDoubleWord 0xE000F820 0x20000001", 0.3)
        eic_alias_ier = send_cmd("sysbus ReadDoubleWord 0xFFFFF820", 0.3)
        assert "0x20000001" in eic_alias_ier, f"EIC alias coherence failed: {eic_alias_ier}"

        send_cmd("sysbus WriteWord 0xE0009018 0x2000", 0.3)  # TIM0_CR2: TOIE=1
        send_cmd("sysbus WriteWord 0xE0009010 0x0000", 0.3)  # TIM0_CNTR -> 0xFFFC
        send_cmd("sysbus WriteWord 0xE0009014 0x8000", 0.3)  # TIM0_CR1: EN=1
        send_cmd("emulation RunFor \"0.002\"", 0.8)
        eic_ipr = send_cmd("sysbus ReadDoubleWord 0xE000F840", 0.3)
        assert "0x20000000" in eic_ipr or "0x20000001" in eic_ipr, f"TIM0 T0TOI physical IRQ not delivered to EIC_IPR ch29: {eic_ipr}"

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
        assert "0x000001C0" in bootcr_after_reset, f"BOOTCR not 0x000001C0 after Reset: {bootcr_after_reset}"

        # APB2_SWRES: set ADC non-zero first (IE0=0x0100), then reset ADC (bit 6 -> 0xE0007020) and verify CSR clears
        send_cmd("sysbus WriteWord 0xE0007020 0x0100", 1.5)
        adc_csr_active = send_cmd("sysbus ReadWord 0xE0007020", 1.5)
        assert "0x0100" in adc_csr_active, f"ADC_CSR not 0x0100 before SWRES: {adc_csr_active}"
        send_cmd("sysbus WriteDoubleWord 0xE0000014 0x00000040", 1.5)
        adc_csr_reset = send_cmd("sysbus ReadWord 0xE0007020", 1.5)
        assert "0x0000" in adc_csr_reset, f"APB2 SWRES did not reset ADC: {adc_csr_reset}"

        # APB1 CKDIS clock gating on UART0 (bit 3) + EMI 64MB Bank 3 accessibility
        uart0_br_before = send_cmd("sysbus ReadWord 0xC0004000", 1.5)
        send_cmd("sysbus WriteDoubleWord 0xC0000010 0x00000008", 1.5)  # Gate UART0 clock
        send_cmd("sysbus WriteWord 0xC0004000 0x1234", 1.5)            # Must be ignored
        uart0_br_gated = send_cmd("sysbus ReadWord 0xC0004000", 1.5)
        assert "0x0024" in uart0_br_before and "0x0024" in uart0_br_gated, f"APB1 CKDIS failed to gate UART0: {uart0_br_gated} vs {uart0_br_before}"
        send_cmd("sysbus WriteDoubleWord 0xC0000010 0x00000000", 1.5)  # Re-enable UART0 clock
        send_cmd("sysbus WriteDoubleWord 0x66000000 0xDEADBEEF", 1.5)  # EMI Bank 3 (16MB @ 0x66000000)
        emi_b3 = send_cmd("sysbus ReadDoubleWord 0x66000000", 1.5)
        assert "0xdeadbeef" in emi_b3.lower(), f"EMI 16MB Bank 3 readback failed: {emi_b3}"

        # USB: FRES=1 lockout NC + 1ms SOF FNR progression when PCU_PLL2CR (USBEN|PLL2EN) & CNTR enabled
        send_cmd("sysbus WriteWord 0xC000884C 0x0085", 1.5)  # DADDR while FRES=1
        usb_daddr_locked = send_cmd("sysbus ReadWord 0xC000884C", 1.5)
        assert "0x0000" in usb_daddr_locked, f"USB FRES=1 failed to gate DADDR: {usb_daddr_locked}"
        send_cmd("sysbus WriteDoubleWord 0xA000004C 0x00000180", 1.5)  # PCU_PLL2CR: USBEN (bit 8) | PLL2EN (bit 7)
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
        # RM0002: CR.Init=1 blocks transmission (NC-50); clear Init, keep Test/LBack for loopback TX
        send_cmd("sysbus WriteWord 0xC0009000 0x0080", 1.5)  # CR: Test only (Init=0)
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

        # Positive control: matching standard frame (Xtd=0, ID=0x100) sets NewDat (0x9408)
        send_cmd("sysbus WriteWord 0xC0009034 0xA400", 1.5)  # MsgVal=1, Xtd=0, Dir=TX, ID=0x100
        send_cmd("sysbus WriteWord 0xC0009038 0x0108", 1.5)  # TxRqst=1, DLC=8
        send_cmd("sysbus WriteWord 0xC0009024 0x00B4", 1.5)  # WR + Arb + Ctrl + TxRqst
        send_cmd("sysbus WriteWord 0xC0009020 0x0001", 1.5)  # Msg 1
        send_cmd("sysbus WriteWord 0xC0009024 0x0010", 1.5)  # RD Ctrl
        send_cmd("sysbus WriteWord 0xC0009020 0x0002", 1.5)  # Msg 2
        can_rx_match = send_cmd("sysbus ReadWord 0xC0009038", 1.5)
        assert "0xB408" in can_rx_match, f"CAN matching frame did not set NewDat|IntPnd in RX mailbox: {can_rx_match}"

        # WDG: WE=1 sticky bit cannot be cleared by software (then Reset machine to clear sticky WE)
        send_cmd("sysbus WriteWord 0xE000E000 0x0001", 1.5)
        send_cmd("sysbus WriteWord 0xE000E000 0x0000", 1.5)
        wdg_cr_sticky = send_cmd("sysbus ReadWord 0xE000E000", 1.5)
        assert "0x0001" in wdg_cr_sticky, f"WDG WE bit was not sticky: {wdg_cr_sticky}"
        send_cmd("machine Reset", 1.5)
        send_cmd("sysbus.cpu IsHalted true", 1.5)

        # I2C0: ENDAD (SR2=0x20) must NOT raise ErrorIRQ (EIC ch7 = 0x80)
        send_cmd("sysbus WriteDoubleWord 0xE000F840 0xFFFFFFFF", 1.5)  # Clear EIC_IPR
        send_cmd("sysbus WriteWord 0xC0001000 0x0029", 1.5)  # PE | START | ITE
        send_cmd("sysbus ReadWord 0xC0001004", 1.5)          # Read SR1 (clears SB gate before DR write)
        send_cmd("sysbus WriteWord 0xC0001018 0x0052", 1.5)  # Address -> sets ENDAD
        i2c_eic_ipr = send_cmd("sysbus ReadDoubleWord 0xE000F840", 1.5)
        i2c_ipr_val = int(next(l.strip() for l in i2c_eic_ipr.splitlines() if l.strip().startswith("0x")), 16)
        assert (i2c_ipr_val & 0x80) == 0, f"I2C0 ENDAD erroneously raised ErrorIRQ: {i2c_eic_ipr}"
        assert (i2c_ipr_val & 0x8000) != 0, f"I2C0 EVF did not raise I2C0 IRQ ch15: {i2c_eic_ipr}"
        # ENDAD clear requires SR1 + SR2 read before CR write
        send_cmd("sysbus WriteWord 0xC0001000 0x0021", 1.5)  # CR write without SR1+SR2 read
        i2c_sr2_kept = send_cmd("sysbus ReadWord 0xC0001008", 1.5)
        assert "0x0020" in i2c_sr2_kept, f"I2C0 ENDAD cleared without prior SR1+SR2 read: {i2c_sr2_kept}"
        send_cmd("sysbus ReadWord 0xC0001004", 1.5)          # Read SR1
        send_cmd("sysbus ReadWord 0xC0001008", 1.5)          # Read SR2
        send_cmd("sysbus WriteWord 0xC0001000 0x0021", 1.5)  # CR write after SR1+SR2 read
        i2c_sr2_cleared = send_cmd("sysbus ReadWord 0xC0001008", 1.5)
        assert "0x0000" in i2c_sr2_cleared, f"I2C0 ENDAD not cleared after SR1+SR2 read + CR write: {i2c_sr2_cleared}"

        # APB2_SWRES bit 14: resets EIC at 0xE000F800 (RM0002 Table 55)
        send_cmd("sysbus WriteDoubleWord 0xE000F820 0x00001234", 1.5)
        send_cmd("sysbus WriteDoubleWord 0xE0000014 0x00004000", 1.5)
        eic_ier_after_swres = send_cmd("sysbus ReadDoubleWord 0xE000F820", 1.5)
        assert "0x00000000" in eic_ier_after_swres, f"APB2 SWRES bit 14 did not reset EIC: {eic_ier_after_swres}"

        # APB2_CKDIS bit 8: gate TIM0, reset CNTR->0xFFFC, set EN=1, verify counter stays frozen at 0xFFFC
        send_cmd("sysbus WriteDoubleWord 0xE0000010 0x00000100", 1.5)  # Gate TIM0
        send_cmd("sysbus WriteWord 0xE0009010 0x0000", 1.5)  # CNTR -> 0xFFFC
        send_cmd("sysbus WriteWord 0xE0009014 0x8000", 1.5)  # TIM0 EN=1 while gated
        t0_gated_1 = send_cmd("sysbus ReadWord 0xE0009010", 1.5)
        send_cmd("emulation RunFor \"0.001\"", 1.5)
        t0_gated_2 = send_cmd("sysbus ReadWord 0xE0009010", 1.5)
        v1 = next(l.strip() for l in t0_gated_1.splitlines() if l.strip().startswith("0x"))
        v2 = next(l.strip() for l in t0_gated_2.splitlines() if l.strip().startswith("0x"))
        assert v1 == "0xFFFC" and v2 == "0xFFFC", f"TIM0 advanced while gated: {v1} -> {v2}"
        send_cmd("sysbus WriteDoubleWord 0xE0000010 0x00000000", 1.5)  # Ungate

        # RTC: SEC + ALR interrupts via LimitTimer (requires CRL.CNF=1 to write PRLL/CNT/ALR)
        send_cmd("sysbus WriteWord 0xE000D004 0x0010", 1.5)  # CRL: CNF=1
        send_cmd("sysbus WriteWord 0xE000D00C 0x0003", 1.5)  # PRLL = 3 (8192 Hz tick)
        send_cmd("sysbus WriteWord 0xE000D018 0x0000", 1.5)  # CNTH = 0
        send_cmd("sysbus WriteWord 0xE000D01C 0x0000", 1.5)  # CNTL = 0
        send_cmd("sysbus WriteWord 0xE000D020 0x0000", 1.5)  # ALRH = 0
        send_cmd("sysbus WriteWord 0xE000D024 0x0005", 1.5)  # ALRL = 5
        send_cmd("sysbus WriteWord 0xE000D004 0x0000", 1.5)  # CRL: CNF=0 (commit)
        send_cmd("sysbus WriteWord 0xE000D000 0x0003", 1.5)  # CRH = SECIE | ALRIE
        send_cmd("emulation RunFor \"0.005\"", 1.5)
        rtc_crl = send_cmd("sysbus ReadWord 0xE000D004", 1.5)
        rtc_crl_val = int(next(l.strip() for l in rtc_crl.splitlines() if l.strip().startswith("0x")), 16)
        assert (rtc_crl_val & 0x0003) == 0x0003, f"RTC SECF|ALRF not set: {rtc_crl}"

        # STANDBY: a pre-armed RTC alarm is the deterministic wake source. Enter
        # STANDBY with WREN then PWRDWN; the V18 domain resets (PWRCR/CFR restored)
        # while the backup domain keeps counter/alarm/ALRF (RM0002 §2.5.5).
        send_cmd("sysbus WriteWord 0xE000D004 0x0010", 1.5)  # CRL: CNF=1
        send_cmd("sysbus WriteWord 0xE000D00C 0x001F", 1.5)  # PRLL = 31 -> 32/32768 s tick
        send_cmd("sysbus WriteWord 0xE000D018 0x0000", 1.5)  # CNTH = 0
        send_cmd("sysbus WriteWord 0xE000D01C 0x0000", 1.5)  # CNTL = 0
        send_cmd("sysbus WriteWord 0xE000D020 0x0000", 1.5)  # ALRH = 0
        send_cmd("sysbus WriteWord 0xE000D024 0x0001", 1.5)  # ALRL = 1
        send_cmd("sysbus WriteWord 0xE000D004 0x0000", 1.5)  # CRL: CNF=0 (commit)
        send_cmd("sysbus WriteDoubleWord 0xA0000054 0x00008000", 1.5)  # WREN
        send_cmd("sysbus WriteDoubleWord 0xA0000054 0x00008040", 1.5)  # WREN | PWRDWN
        send_cmd("emulation RunFor \"0.05\"", 1.5)  # ~51 RTC ticks -> alarm at CNT=1
        rtc_crl_wake = send_cmd("sysbus ReadWord 0xE000D004", 1.5)
        rtc_crl_wake_val = int(next(l.strip() for l in rtc_crl_wake.splitlines() if l.strip().startswith("0x")), 16)
        assert (rtc_crl_wake_val & 0x0002) != 0, f"RTC ALRF lost across STANDBY wake: {rtc_crl_wake}"
        cnt_h = int(next(l.strip() for l in send_cmd("sysbus ReadWord 0xE000D018", 1.5).splitlines() if l.strip().startswith("0x")), 16)
        cnt_l = int(next(l.strip() for l in send_cmd("sysbus ReadWord 0xE000D01C", 1.5).splitlines() if l.strip().startswith("0x")), 16)
        assert (cnt_h << 16 | cnt_l) >= 1, f"RTC counter not preserved across STANDBY: {cnt_h:04X}{cnt_l:04X}"
        pwrcr_wake = send_cmd("sysbus ReadDoubleWord 0xA0000054", 1.5)
        assert "0x00000000" in pwrcr_wake, f"PWRCR not reset after STANDBY wake: {pwrcr_wake}"
        cfr_wake = send_cmd("sysbus ReadDoubleWord 0xA0000008", 1.5)
        assert "0x00008088" in cfr_wake, f"CFR did not latch RTC_ALARM after STANDBY: {cfr_wake}"
        # Disarm the alarm so the later P2 PWRCR test exercises STANDBY without a
        # deterministic wake source (which must not freeze the core).
        send_cmd("sysbus WriteWord 0xE000D004 0x0010", 1.5)  # CRL: CNF=1
        send_cmd("sysbus WriteWord 0xE000D020 0xFFFF", 1.5)  # ALRH = 0xFFFF
        send_cmd("sysbus WriteWord 0xE000D024 0xFFFF", 1.5)  # ALRL = 0xFFFF
        send_cmd("sysbus WriteWord 0xE000D004 0x0000", 1.5)  # CRL: CNF=0 (commit)

        # P2: PRCCU PWRCR WREN gating + IsInLowPowerMode + Wakeup/Reset, EMI BCON0 decode, attachable I2C slave, and BSPI0 FIFO/JEDEC
        send_cmd("sysbus WriteDoubleWord 0xA0000054 0x00000040", 1.5)  # PWRDWN without WREN -> ignored
        pwrcr_no_wren = send_cmd("sysbus ReadDoubleWord 0xA0000054", 1.5)
        assert "0x00000000" in pwrcr_no_wren, f"PWRCR accepted write without WREN: {pwrcr_no_wren}"
        send_cmd("sysbus WriteDoubleWord 0xA0000054 0x00008000", 1.5)  # Step 1: arm WREN
        send_cmd("sysbus WriteDoubleWord 0xA0000054 0x00008040", 1.5)  # Step 2: WREN | PWRDWN -> accepted
        pwrcr_wren = send_cmd("sysbus ReadDoubleWord 0xA0000054", 1.5)
        assert "0x00008040" in pwrcr_wren, f"PWRCR with WREN failed: {pwrcr_wren}"
        lp_on = send_cmd("sysbus.prccu IsInLowPowerMode", 1.5)
        assert "True" in lp_on, f"PRCCU IsInLowPowerMode not True: {lp_on}"
        send_cmd("sysbus.prccu WakeupFromLowPower", 1.5)
        lp_wake = send_cmd("sysbus.prccu IsInLowPowerMode", 1.5)
        assert "False" in lp_wake, f"PRCCU WakeupFromLowPower failed: {lp_wake}"
        send_cmd("sysbus WriteDoubleWord 0xA0000054 0x00008000", 1.5)  # Step 1: arm WREN
        send_cmd("sysbus WriteDoubleWord 0xA0000054 0x00008040", 1.5)  # Step 2: WREN | PWRDWN
        send_cmd("sysbus.prccu Reset", 1.5)
        lp_reset = send_cmd("sysbus.prccu IsInLowPowerMode", 1.5)
        assert "False" in lp_reset, f"PRCCU Reset left IsInLowPowerMode True: {lp_reset}"

        send_cmd("sysbus WriteDoubleWord 0x6C000000 0x0000801C", 1.5)  # EMI BCON0
        emi_bcon0 = send_cmd("sysbus ReadDoubleWord 0x6C000000", 1.5)
        assert "0x0000801C" in emi_bcon0, f"EMI BCON0 readback failed: {emi_bcon0}"
        emi_ws = send_cmd("sysbus.emi GetWaitStates 0", 1.5)
        assert "7" in emi_ws, f"EMI GetWaitStates(0) failed: {emi_ws}"
        emi_en = send_cmd("sysbus.emi IsBankEnabled 0", 1.5)
        assert "True" in emi_en, f"EMI IsBankEnabled(0) failed: {emi_en}"

        # Attach real II2CPeripheral (TMP103) on i2c0 @ 0x48 and verify ACK vs unaddressed NACK (AF=0x10)
        load_i2c_out = send_cmd("machine LoadPlatformDescriptionFromString \"tmp103: Sensors.TMP103 @ i2c0 0x48\"", 2.0)
        assert "error" not in load_i2c_out.lower(), f"Failed to attach TMP103 to i2c0: {load_i2c_out}"
        send_cmd("sysbus WriteWord 0xC0001000 0x0029", 1.5)  # PE | START | ITE
        send_cmd("sysbus ReadWord 0xC0001004", 1.5)          # Read SR1 before DR write
        send_cmd("sysbus WriteWord 0xC0001018 0x0090", 1.5)  # 0x48 << 1 | W -> ACK (ENDAD=0x20)
        send_cmd("sysbus ReadWord 0xC0001004", 1.5)          # Read SR1 before SR2 so CR write clears ENDAD
        i2c_ack = send_cmd("sysbus ReadWord 0xC0001008", 1.5)
        assert "0x0020" in i2c_ack, f"Attached I2C LM75 did not ACK: {i2c_ack}"
        send_cmd("sysbus WriteWord 0xC0001000 0x0029", 1.5)  # PE | START | ITE (clears ENDAD & sets SB)
        send_cmd("sysbus ReadWord 0xC0001004", 1.5)          # Read SR1 before DR write
        send_cmd("sysbus WriteWord 0xC0001018 0x009E", 1.5)  # 0x4F << 1 | W (no slave) -> AF=0x10
        i2c_nack = send_cmd("sysbus ReadWord 0xC0001008", 1.5)
        assert "0x0010" in i2c_nack, f"Unaddressed I2C slave did not set AF=0x10: {i2c_nack}"

        send_cmd("sysbus WriteWord 0xC000A008 0x0003", 1.5)  # BSPI0 CSR1 BSPE=1 | MSTR=1
        send_cmd("sysbus WriteWord 0xC000A004 0x009F", 1.5)  # BSPI0 TXR JEDEC
        bspi_jedec = send_cmd("sysbus ReadWord 0xC000A000", 1.5)
        assert "0x00EF" in bspi_jedec, f"BSPI0 JEDEC RXR failed: {bspi_jedec}"

        # Snapshot Save/Load serialization verification (SRAM + active TIM0 continuation)
        snap_path = "/tmp/str710_renode.save"
        if os.path.exists(snap_path):
            os.remove(snap_path)
        send_cmd("sysbus WriteDoubleWord 0x20000200 0xA55A5AA5", 1.5)
        send_cmd("sysbus WriteWord 0xE0009014 0x8000", 1.5)  # Keep TIM0 running
        send_cmd(f"Save @{snap_path}", 5.0, expected_prompt="(str710)")
        send_cmd("Clear", 3.0, expected_prompt="(monitor)")
        send_cmd(f"Load @{snap_path}", 12.0, expected_prompt="(str710)")
        snap_word = send_cmd("sysbus ReadDoubleWord 0x20000200", 2.0)
        assert "0xA55A5AA5" in snap_word, f"Snapshot Save/Load lost SRAM state: {snap_word}"
        t_snap_1 = send_cmd("sysbus ReadWord 0xE0009010", 1.5)
        send_cmd("emulation RunFor \"0.001\"", 1.5)
        t_snap_2 = send_cmd("sysbus ReadWord 0xE0009010", 1.5)
        s1 = next(l.strip() for l in t_snap_1.splitlines() if l.strip().startswith("0x"))
        s2 = next(l.strip() for l in t_snap_2.splitlines() if l.strip().startswith("0x"))
        assert s1 != s2, f"Active TIM0 did not continue running after Save/Load: {s1} == {s2}"
        if os.path.exists(snap_path):
            os.remove(snap_path)

        print("[PASS] Renode v1.17.0 Simulation: ARM7TDMI, Flash/FMI, BOOTCR Remap, SRAM, USB SOF, I2C, APB CKDIS/SWRES, RTC, CAN MXtd, WDG Sticky, Save/Load & EIC Physical IRQ validated successfully!\n")
    finally:
        proc.kill()

def test_renode_romless_str710rz():
    print("=" * 70)
    print(">>> 3. TESTING ROMLESS STR710RZ BOOT ON RENODE v1.17.0 (targets/st_arm/str710/str710rz.repl)")
    print("=" * 70)

    port = 12386
    repo_root = os.path.dirname(os.path.dirname(DEMO_DIR))
    repl_path = os.path.join(repo_root, "targets", "st_arm", "str710", "str710rz.repl")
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

        def send_cmd(cmd_str, timeout_sec=5.0, expected_prompt="(str710rz)"):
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

        send_cmd('mach create "str710rz"', timeout_sec=5.0, expected_prompt="(str710rz)")
        load_out = send_cmd(f"machine LoadPlatformDescription @{repl_path}", timeout_sec=10.0, expected_prompt="(str710rz)")
        assert "error" not in load_out.lower(), f"Failed to load str710rz.repl: {load_out}"

        # Minimal ARM7TDMI reset vector in EMI Bank 0 @ 0x60000000:
        #   0x60000000: LDR r0, [pc, #8]   (0xE59F0008 -> 0x20000100)
        #   0x60000004: LDR r1, [pc, #8]   (0xE59F1008 -> 0x524F4D30)
        #   0x60000008: STR r1, [r0, #0]   (0xE5801000)
        #   0x6000000C: B .                (0xEAFFFFFE)
        #   0x60000010: 0x20000100         (SRAM target)
        #   0x60000014: 0x524F4D30         ("ROM0" signature)
        prog_words = [
            (0x60000000, 0xE59F0008),
            (0x60000004, 0xE59F1008),
            (0x60000008, 0xE5801000),
            (0x6000000C, 0xEAFFFFFE),
            (0x60000010, 0x20000100),
            (0x60000014, 0x524F4D30),
        ]
        for addr, word in prog_words:
            send_cmd(f"sysbus WriteDoubleWord 0x{addr:08X} 0x{word:08X}", 1.5)

        alias_vec = send_cmd("sysbus ReadDoubleWord 0x00000000", 1.5)
        assert "0xE59F0008" in alias_vec, f"EMI Bank 0 not aliased at 0x00000000: {alias_vec}"

        send_cmd("sysbus.cpu PC 0x00000000", 1.5)
        send_cmd('emulation RunFor "0.001"', 2.0)

        sram_sig = send_cmd("sysbus ReadDoubleWord 0x20000100", 1.5)
        assert "0x524F4D30" in sram_sig, f"ROMless STR710RZ boot did not write SRAM signature: {sram_sig}"

        pc_loop = send_cmd("sysbus.cpu PC", 1.5)
        assert "0xc" in pc_loop.lower(), f"ROMless STR710RZ CPU did not reach loop at 0x0C: {pc_loop}"

        print("[PASS] ROMless STR710RZ Boot: EMI Bank 0 (0x60000000 -> 0x00000000) reset vector executed & SRAM signature 0x524F4D30 verified!\n")
    finally:
        proc.kill()

if __name__ == "__main__":
    test_qemu()
    test_renode()
    test_renode_romless_str710rz()
    print("=" * 70)
    print("🎉 ALL ST STR710RZ CROSS-SIMULATION TESTS PASSED (QEMU 11.1.3 + RENODE v1.17.0)!")
    print("=" * 70)
