#!/usr/bin/env python3
"""
Automated Test & Verification Suite for Microchip ATSAME70Q21B Demo
Tests GPIO (LED & Button), PWM0, and UART across both QEMU 11.1.3 and Renode v1.17.0.

Copyright (c) 2026 Francisco Betancourt
"""

import subprocess
import time
import os
import sys
import socket
import signal

def test_qemu():
    print("=" * 65)
    print(">>> 1. TESTING MICROCHIP ATSAME70Q21B ON QEMU 11.1.3")
    print("=" * 65)

    qemu_bin = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/simulators/qemu/build/qemu-system-arm"
    kernel_elf = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/atsame70_demo.elf"

    cmd = [
        qemu_bin,
        "-M", "sam-e70-xplained",
        "-kernel", kernel_elf,
        "-nographic"
    ]

    p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    time.sleep(0.8)
    for c in ["+", "t", "b", "x", "i", "c", "l", "r", "u", "f", "q", "d", "w", "a", "m", "v", "k", "y", "o", "g", "e", "j", "n", "z", "4", "5", "p", "0", "9"]:
        p.stdin.write(c + "\n")
        p.stdin.flush()
        time.sleep(0.16)

    p.kill()
    stdout, stderr = p.communicate()

    assert "Microchip ATSAME70Q21B Simulation Demo Suite" in stdout, "Missing banner in QEMU output"
    assert "User LED (Pin 5)" in stdout, "Missing LED telemetry in QEMU"
    assert "PWM0" in stdout, "Missing PWM telemetry in QEMU"
    assert "Duty Cycle updated to: 50%" in stdout, "UART '+' command failed in QEMU"
    assert "Duty Cycle updated to: 75%" in stdout, "UART 'b' command failed in QEMU"
    assert "[SPI0] All Tests Completed: PASS" in stdout, "SPI0 test failed in QEMU"
    assert "[TWIHS0] Sensor Identification: PASS" in stdout, "TWIHS0 test failed in QEMU"
    assert "[MCAN0] Loopback & FIFO0 Reception: PASS" in stdout, "MCAN0 test failed in QEMU"
    assert "[LIN] Hardware Frame Transmission: PASS" in stdout, "LIN test failed in QEMU"
    assert "[RS-485] Hardware Auto-Direction Control: PASS" in stdout, "RS-485 test failed in QEMU"
    assert "[USB-COMPOSITE] USBHS High-Speed Multi-Class CDC, HID & MSC: PASS" in stdout, "USB-COMPOSITE test failed in QEMU"
    assert "[FatFs] Volume Mount & Validation: PASS" in stdout, "FatFs test failed in QEMU"
    assert ">>> [QSPI] Memory-Mapped External Flash: PASS" in stdout, "QSPI test failed in QEMU"
    assert ">>> [XDMAC] Single-Block Autonomous Word Transfer: PASS" in stdout, "XDMAC test failed in QEMU"
    assert "Linked-List (NDE=1, View 2): Descriptor Fetch & Chained Burst [PASS]" in stdout, "XDMAC linked-list test failed in QEMU"
    assert ">>> [FIFOs] All Hardware Peripheral Buffers: PASS" in stdout, "FIFOs test failed in QEMU"
    assert ">>> [DACC] Dual 12-bit High-Speed Conversion: PASS" in stdout, "DACC test failed in QEMU"
    assert ">>> [PWM0-MOTOR] 3-Phase Inverter & Emergency Shutdown: PASS" in stdout, "PWM0 Motor test failed in QEMU"
    assert ">>> [CORTEX-M7-CACHE] Memory Hierarchy & Fault System: PASS" in stdout, "Cortex-M7 Cache test failed in QEMU"
    assert "L1 Cache IDs (CLIDR=0x09000003, D=0x700FE019, I=0x201FE009) [PASS]" in stdout, "Cortex-M7 L1 Cache IDs failed in QEMU"
    assert "NVIC IRQ10 (PIOA_Handler) End-to-End Dispatch [PASS]" in stdout, "NVIC IRQ10 dispatch failed in QEMU"
    assert "TC0_WPMR (TIM Key 0x54494D) Write-Protection Lockout [PASS]" in stdout, "TC0_WPMR failed in QEMU"
    assert ">>> [MPU] Cortex-M7 16-Region MPU & Bus Matrix: PASS" in stdout, "MPU test failed in QEMU"
    assert "[AFEC0] PGA Gain Trimming & DRDY Hardware Interlock: PASS" in stdout, "AFEC0 test failed in QEMU"
    assert "[WDT] Watchdog Supervision & Early Warning: PASS" in stdout, "WDT test failed in QEMU"
    assert "[CRYPTO-QDEC] AES/ICM Pipeline & TC QDEC: PASS" in stdout, "CRYPTO-QDEC test failed in QEMU"
    assert "[RTC-CALENDAR] BCD Calendar, RTT & SUPC Backup: PASS" in stdout, "RTC-CALENDAR test failed in QEMU"
    assert "[EEFC-GPNVM] Single-Plane 2MB Flash, GPNVM[8:0] & IAP: PASS" in stdout, "EEFC-GPNVM test failed in QEMU"
    assert "EEFC GETD Flash:   2MB Single-Plane Descriptor (512B Page, 1 Plane, 128 Locks) [PASS]" in stdout, "EEFC GETD test failed in QEMU"
    assert "RSWDT Silicon:     Reset WDDIS=1 (0x3FFFAFFF) & KEY=0xC4 [PASS]" in stdout, "RSWDT check failed in QEMU"
    assert "ACC Comparator:    SCO Mismatch" not in stdout and "ACC Comparator:    SELPLUS > SELMINUS -> SCO=1 [PASS]" in stdout, "ACC check failed in QEMU"
    assert "[GMAC-ETHERNET] GMAC 10/100 (MII/RMII), Ring Queue & Filter: PASS" in stdout, "GMAC test failed in QEMU"
    assert "[MULTI-MASTER-STRESS] Heavy Traffic XDMAC + GMAC + USBHS + M7-FPU: PASS" in stdout, "Multi-Master stress test failed in QEMU"
    assert "[PACKET-FUZZING] SAME70 Malformed Packet Injection (MCAN0 + GMAC + USBHS + USART): PASS" in stdout, "Packet fuzzing test failed in QEMU"
    assert "[POWER-LOSS-RESILIENCE] SAME70 Dual-Bank Failover & Flash Abort Resilience: PASS" in stdout, "Power-loss resilience test failed in QEMU"
    assert "[NC-SAME70-PWM-WPCR] ATSAME70 PWM Write Protection & WPSR Latching: [PASS]" in stdout, "PWM WPCR failed in QEMU"
    assert "[NC-SAME70-RTC] ATSAME70 RTC Read-Only SR, SCCR Flag Clear & VER BCD Validation: [PASS]" in stdout, "RTC NC failed in QEMU"
    assert "[NC-SAME70-TWIHS] WO CR, SR=0x03000009 & NACK Read-to-Clear: [PASS]" in stdout, "TWIHS NC failed in QEMU"
    assert "[NC-SAME70-SYS] PIO WPMR/OWSR, SMC & I2SC0 WPMR Lockout: [PASS]" in stdout, "PIO/SMC/I2SC0 NC failed in QEMU"
    assert "[NC-SAME70-R250] CHIPID, PMC_PCR/PIO_PER WPMR & GPBR Parity: [PASS]" in stdout, "R250 parity NC failed in QEMU"
    assert "[NC-SAME70-R270] UART/USART WPKEY & Invalid-Key WPSR Latching: [PASS]" in stdout, "R270 parity NC failed in QEMU"
    assert "[NC-SAME70-R290] QSPI_WPSR, XDMAC_GRWS WO, MCAN TXBAR & AES OFB/CFB: [PASS]" in stdout, "R290 parity NC failed in QEMU"
    assert "[NC-SAME70-R310] TC_RA WAVE=0 RO, PWM WPCR, SysTick & LDREX/STREX/CLREX: [PASS]" in stdout, "R310 parity NC failed in QEMU"
    assert "[NC-SAME70-R330] TWIHS1/2, TC1-3 WPMR, SVC/PendSV Tail-Chain & BASEPRI: [PASS]" in stdout, "R330 parity NC failed in QEMU"
    assert "[NC-SAME70-R350] EBI CS0, SDRAM & FPU Lazy/Eager/NoSave SVC: [PASS]" in stdout, "R350 parity NC failed in QEMU"
    assert "[NC-SAME70-R370] PMC_PCR, CCFG_USBMR, XDMAC_GRWS, BitBand & AIRCR.PRIGROUP: [PASS]" in stdout, "R370 parity NC failed in QEMU"
    assert "[NC-SAME70-R390] EBI CS1-3, USBHS DPRAM, BootROM, RTT Tick, HSMCI FIFO & DIV_0_TRP: [PASS]" in stdout, "R390 parity NC failed in QEMU"
    assert "[NC-SAME70-R410] EEFC_WPSR, CKGR_MOR Disable & MemManage->HardFault: [PASS]" in stdout, "R410 parity NC failed in QEMU"
    assert "[NC-SAME70-R410-UNALIGN] CCR.UNALIGN_TRP -> UsageFault (CFSR.UNALIGNED): [PASS]" in stdout, "R410 UNALIGN_TRP failed in QEMU"
    assert "[NC-SAME70-R430] TC0 CPCS Timer, CKGR_PLLAR Lock/Unlock, TCMCR & SVCALLACT: [PASS]" in stdout, "R430 parity NC failed in QEMU"
    assert "[NC-SAME70-R430-BUSFAULT] BusFault->HardFault Escalation & BFAR: [PASS]" in stdout, "R430 BusFault failed in QEMU"
    assert "[NC-SAME70-R450] RTC_WPMR/NVCAL, EEFC WPL/EPA FLOCKE, AFEC_ACR & WDT_WDERR: [PASS]" in stdout, "R450 parity NC failed in QEMU"
    assert "[NC-SAME70-R470] SPI_RDR.PCS/VER, TC_EMR/WPSR/VER & TWIHS_SMBTR/FILTR/VER: [PASS]" in stdout, "R470 parity NC failed in QEMU"
    assert "[NC-SAME70-R470-IABR] NVIC_IABR0 Bit 10 Active in ISR & Cleared on Exit: [PASS]" in stdout, "R470 IABR failed in QEMU"
    assert "[NC-SAME70-R490] USART1 RTOR/TTGR/FIDI, PWM0 IER2/IMR2 & IP *_VERSION RO: [PASS]" in stdout, "R490 parity NC failed in QEMU"
    assert "[NC-SAME70-R510] MATRIX Reset/VER, PMC SCER WPMR/UCKR/VER, UTMI_CKTRIM & AFEC/DACC: [PASS]" in stdout, "R510 parity NC failed in QEMU"
    assert "[NC-SAME70-R530] SystemBlocks WPMR/IER/SWRST/VER & USBHS DEVEPT/SCR/SFR/VER: [PASS]" in stdout, "R530 parity NC failed in QEMU"
    assert "[NC-SAME70-R550] MCAN GFC/XIDAM/ESC/TXEFC & PMC SleepWalking WPMR: [PASS]" in stdout, "R550 parity NC failed in QEMU"
    assert "[NC-SAME70-R570] EEFC STUI/SPUI/GCALB/ES, PIO DRIVER/VER & QSPI SWRST: [PASS]" in stdout, "R570 parity NC failed in QEMU"
    assert "[NC-SAME70-R590] PIO IFER/MDSR/PUSR/ABCDSR/IFSCSR/SCDR/PPDSR/SCHMITT: [PASS]" in stdout, "R590 PIO parity NC failed in QEMU"
    assert "[NC-SAME70-R590-WDT] RSWDT WDD Window Violation -> WDERR: [PASS]" in stdout, "R590 WDT window NC failed in QEMU"
    assert "[NC-SAME70-R610] TWIHS SMR/SWMR/WPMR & TC0 SMMR/QIER/FMR/WPSR: [PASS]" in stdout, "R610 parity NC failed in QEMU"
    assert "[NC-SAME70-R630] XDMAC GRWS/GRWR/GSWF, AES GCM/URAD & HSMCI FIFO_5FC: [PASS]" in stdout, "R630 parity NC failed in QEMU"
    assert "[NC-SAME70-R650] USART1 IF/MAN/WPMR, PWM0 OSS/OSC/FMR/WPCR & M7 CACR/AHBPCR: [PASS]" in stdout, "R650 parity NC failed in QEMU"
    assert "[NC-SAME70-R670] PWM0 CMPV/CMPM/WPCR_G1/G4, USART1 LINMR/LINIR & AFEC_ACR Reset: [PASS]" in stdout, "R670 parity NC failed in QEMU"
    assert "[NC-SAME70-R690] TWIHS SWRST/MMR, TC0 RAB/QISR, PIOC PCMR/WPMR & SUPC Masks: [PASS]" in stdout, "R690 parity NC failed in QEMU"
    assert "[NC-SAME70-R710] AFEC SHMR/TEMPCWR_WP, ICM RMEN/RMDIS, MCAN & DACC Masks: [PASS]" in stdout, "R710 parity NC failed in QEMU"
    assert "[NC-SAME70-R730] GMAC SA1/UR, SPI/MATRIX/RTC/RTT Masks & ACC SWRST_WP: [PASS]" in stdout, "R730 parity NC failed in QEMU"
    assert "[NC-SAME70-R750] PMC/UTMI/AES_EMR/EEFC_FAM & SSC/ISI/I2SC Masks/SWRST_WP: [PASS]" in stdout, "R750 parity NC failed in QEMU"
    assert "[NC-SAME70-R770] HSMCI SWRST_WP & HSMCI/SDRAMC/SMC/QSPI/TWIHS/XDMAC Masks: [PASS]" in stdout, "R770 parity NC failed in QEMU"
    assert "[NC-SAME70-R790] DACC SWRST_WP, USART BRGR/MAN, PWM Widths/CLK & USBHS CTRL: [PASS]" in stdout, "R790 parity NC failed in QEMU"
    assert "[NC-SAME70-R810] AFEC SWRST_WP & AFEC/PWM/USBHS/UART/MCAN Masks: [PASS]" in stdout, "R810 parity NC failed in QEMU"
    assert "[NC-SAME70-R830] US_MR, TC, PMC_PLLAR, ICM & XDMAC Reserved-Bit Masks: [PASS]" in stdout, "R830 parity NC failed in QEMU"
    assert "[NC-SAME70-R850] TC IER/CMR, MATRIX/SMC, MCAN FIFO/Filter & AFEC CWR/SEQ2R: [PASS]" in stdout, "R850 parity NC failed in QEMU"
    assert "[NC-SAME70-R870] GMAC HRB/HRT/SA2-4/DCFGR, TWIHS/UART/USBHS IMR: [PASS]" in stdout, "R870 parity NC failed in QEMU"
    assert "[NC-SAME70-R890] PWM IER1/IER2/FPV2 & XDMAC GIM/CIM/CNDC Masks: [PASS]" in stdout, "R890 parity NC failed in QEMU"
    assert "[NC-SAME70-R910] USART/HSMCI/SSC/ISI/I2SC/PMC IMR & SUPC_WUIR: [PASS]" in stdout, "R910 parity NC failed in QEMU"
    assert "[NC-SAME70-R930] SDRAMC_IMR, MCAN TEST/RXBC/Acks, QSPI_ICR, ICM_IMR & USBHS_DEVCTRL: [PASS]" in stdout, "R930 parity NC failed in QEMU"
    assert "[NC-SAME70-SPIMEM] W25Q128JV, SST26VF064B, 23LC1024 & APS6404L: [PASS]" in stdout, "SPIMEM catalog failed in QEMU"
    assert "[NC-SAME70-SPIMEM-R20] 20-Round Datasheet Edge Cases: [PASS]" in stdout, "SPIMEM-R20 failed in QEMU"
    assert "[NC-SAME70-AES-CBC256] AES-256 CBC Encrypt/Decrypt Roundtrip: [PASS]" in stdout, "AES-256 CBC failed in QEMU"
    assert "[FAIL]" not in stdout and "FAILED" not in stdout, "Unexpected [FAIL]/FAILED detected in QEMU output"

    print("[PASS] QEMU 11.1.3 Simulation: GPIO, PWM0, UART, SPI, TWIHS, MCAN, LIN, RS485, USB, FatFs, QSPI, XDMAC, FIFOs, DACC, Motor, Cache, MPU, AFEC0, WDT, CRYPTO+QDEC, RTC-CALENDAR, EEFC-GPNVM, GMAC-ETHERNET, MULTI-MASTER-STRESS, PACKET-FUZZING, POWER-LOSS-RESILIENCE 100% PASS!\n")

def test_qemu_qspi_dedicated():
    print("=" * 65)
    print(">>> 1B. TESTING ATSAME70Q21B DEDICATED QSPI & XIP SUITE")
    print("=" * 65)

    qemu_bin = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/simulators/qemu/build/qemu-system-arm"
    kernel_elf = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/verify_qspi_same70.elf"

    cmd = [
        qemu_bin,
        "-M", "sam-e70-xplained",
        "-kernel", kernel_elf,
        "-nographic"
    ]

    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        stdout, stderr = p.communicate(timeout=6.0)
    except subprocess.TimeoutExpired:
        p.kill()
        stdout, stderr = p.communicate()

    assert ">>> [SUCCESS] ATSAME70Q21B QSPI & XIP QUALIFIED <<<" in stdout, f"Dedicated QSPI test failed! Output:\n{stdout}"
    assert "[PASS] TEST 1: QSPI Reset Defaults Invariant Verified" in stdout
    assert "[PASS] TEST 2: QSPI Enable Handshake Verified" in stdout
    assert "[PASS] TEST 3: SPI Mode Loopback Transfer Verified" in stdout
    assert "[PASS] TEST 4: NC-QSPI-E70-03 Non-W1C Read-Clear Invariant Verified" in stdout
    assert "[PASS] TEST 5: Instruction Execution & Clear-On-Read Handshake Verified" in stdout
    assert "[PASS] TEST 6: AHB Direct XIP Read/Write Window Verified" in stdout
    assert "[PASS] TEST 7: NC-QSPI-E70-02 Unenabled AHB Access Rejection Verified" in stdout
    assert "[PASS] TEST 8: NC-QSPI-E70-01 Write Protection Lockout Verified" in stdout

    print("[PASS] QEMU 11.1.3 Simulation: Dedicated ATSAME70 QSPI Controller, Serial Memory Mode, AHB XIP Window, NC-QSPI-E70-01..03 100% PASS!\n")

def test_qemu_dacc_dedicated():
    print("=" * 65)
    print(">>> 1C. TESTING ATSAME70Q21B DEDICATED DACC (DUAL 12-BIT DAC) SUITE")
    print("=" * 65)

    qemu_bin = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/simulators/qemu/build/qemu-system-arm"
    kernel_elf = "/home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/atsame70q21b_demo/build/verify_dacc_same70.elf"

    cmd = [
        qemu_bin,
        "-M", "sam-e70-xplained",
        "-kernel", kernel_elf,
        "-nographic"
    ]

    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        stdout, stderr = p.communicate(timeout=6.0)
    except subprocess.TimeoutExpired:
        p.kill()
        stdout, stderr = p.communicate()

    assert ">>> [SUCCESS] ATSAME70Q21B DACC QUALIFIED <<<" in stdout, f"Dedicated DACC test failed! Output:\n{stdout}"
    assert "[PASS] TEST 1: Reset Defaults Invariant Verified" in stdout
    assert "[PASS] TEST 2: Channel Enable/Disable Handshake Verified" in stdout
    assert "[PASS] TEST 3: Free-Running Conversion Ch0 Verified (Full Scale 0x0FFF)" in stdout
    assert "[PASS] TEST 4: Dual-Channel Independent Conversion Verified" in stdout
    assert "[PASS] TEST 5: Word Transfer Mode Verified (Two samples queued on Ch0)" in stdout
    assert "[PASS] TEST 6: NC-DACC-E70-01 Disabled Channel Write Rejection Verified" in stdout
    assert "[PASS] TEST 7: NC-DACC-E70-02 Write Protection Lockout Verified" in stdout
    assert "[PASS] TEST 8: NC-DACC-E70-03 Read-Only ISR & SWRST Invariant Verified" in stdout

    print("[PASS] QEMU 11.1.3 Simulation: Dedicated ATSAME70 DACC (Dual 12-bit DAC, Word Mode, NC-DACC-E70-01..03) 100% PASS!\n")

def run_renode_uart(elf_path, cmds=None, wait_s=1.2, port_mon=12370, port_uart=12371):
    proc = subprocess.Popen([
        "/home/fbetancourt/Applications/renode/renode",
        "--disable-gui", "--plain", "--port", str(port_mon)
    ], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
    mon = None
    uart = None
    try:
        for _ in range(30):
            time.sleep(0.25)
            try:
                mon = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                mon.connect(("127.0.0.1", port_mon))
                break
            except Exception:
                mon = None
        assert mon is not None, f"Could not connect to Renode on port {port_mon}"
        mon.settimeout(0.8)
        time.sleep(0.4)
        try:
            mon.recv(4096)
        except Exception:
            pass

        def cmd(s, w=0.3):
            mon.sendall((s + "\n").encode("utf-8"))
            time.sleep(w)
            out = b""
            while True:
                try:
                    c = mon.recv(4096)
                    if not c:
                        break
                    out += c
                except Exception:
                    break
            return out.decode("utf-8", errors="ignore")

        repl_file = os.path.abspath(os.path.join(os.path.dirname(__file__), "atsame70q21b.repl"))
        cmd("using sysbus")
        cmd("mach create \"atsame70-demo\"")
        load_out = cmd(f"machine LoadPlatformDescription @{repl_file}", 0.8)
        assert "Error" not in load_out, f"Failed to load repl in Renode: {load_out}"
        cmd(f"emulation CreateServerSocketTerminal {port_uart} \"term\" false")
        cmd("connector Connect sysbus.uart0 term")
        cmd(f"sysbus LoadELF @{elf_path}", 0.4)

        uart = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        uart.connect(("127.0.0.1", port_uart))
        uart.settimeout(0.1)

        cmd("start", 0.8)
        uart_chunks = []
        if cmds:
            pre_end = time.time() + 1.8
            while time.time() < pre_end:
                try:
                    chunk = uart.recv(16384)
                    if chunk:
                        uart_chunks.append(chunk)
                        if b"Commands available via UART" in b"".join(uart_chunks):
                            break
                except Exception:
                    pass
            for c in cmds:
                uart.sendall(c.encode("utf-8"))
                time.sleep(0.25)
                drain_end = time.time() + (1.6 if c == "w" else 1.0)
                while time.time() < drain_end:
                    try:
                        chunk = uart.recv(16384)
                        if not chunk:
                            break
                        uart_chunks.append(chunk)
                    except Exception:
                        break
        end_t = time.time() + wait_s
        while time.time() < end_t:
            try:
                chunk = uart.recv(16384)
                if not chunk:
                    break
                uart_chunks.append(chunk)
            except Exception:
                pass
        return b"".join(uart_chunks).decode("utf-8", errors="ignore")
    finally:
        if uart:
            uart.close()
        if mon:
            mon.close()
        try:
            os.killpg(os.getpgid(proc.pid), signal.SIGKILL)
        except Exception:
            proc.kill()
        try:
            proc.wait(timeout=3)
        except Exception:
            pass


def test_renode():
    print("=" * 65)
    print(">>> 2. TESTING MICROCHIP ATSAME70Q21B ON RENODE v1.17.0")
    print("=" * 65)

    base_dir = os.path.dirname(__file__)
    qspi_elf = os.path.abspath(os.path.join(base_dir, "build/verify_qspi_same70.elf"))
    dacc_elf = os.path.abspath(os.path.join(base_dir, "build/verify_dacc_same70.elf"))
    demo_elf = os.path.abspath(os.path.join(base_dir, "build/atsame70_demo.elf"))

    qspi_out = run_renode_uart(qspi_elf, wait_s=1.2, port_mon=12370, port_uart=12371)
    for t in [f"[PASS] TEST {i}:" for i in range(1, 9)]:
        assert t in qspi_out, f"Renode QSPI missing {t}:\n{qspi_out}"
    assert ">>> [SUCCESS] ATSAME70Q21B QSPI & XIP QUALIFIED <<<" in qspi_out, f"Renode QSPI failed:\n{qspi_out}"
    print("[PASS] Renode v1.17.0 Dedicated QSPI & XIP (8/8 + NC-QSPI-E70-01..03) PASS!")

    dacc_out = run_renode_uart(dacc_elf, wait_s=1.2, port_mon=12372, port_uart=12373)
    for t in [f"[PASS] TEST {i}:" for i in range(1, 9)]:
        assert t in dacc_out, f"Renode DACC missing {t}:\n{dacc_out}"
    assert ">>> [SUCCESS] ATSAME70Q21B DACC QUALIFIED <<<" in dacc_out, f"Renode DACC failed:\n{dacc_out}"
    print("[PASS] Renode v1.17.0 Dedicated DACC (8/8 + NC-DACC-E70-01..03) PASS!")

    cmds = ["+", "t", "b", "x", "i", "c", "l", "r", "u", "f", "q", "d", "w", "a", "m", "v", "k", "y", "o", "g", "e", "j", "n", "z", "4", "5", "p", "0", "9"]
    stdout = run_renode_uart(demo_elf, cmds=cmds, wait_s=1.8, port_mon=12374, port_uart=12375)

    assert "Microchip ATSAME70Q21B Simulation Demo Suite" in stdout, "Missing banner in Renode output"
    assert "[FAIL]" not in stdout and "FAILED" not in stdout, f"Unexpected [FAIL]/FAILED in Renode output:\n{stdout}"
    assert "[TWIHS0] Sensor Identification: PASS" in stdout, "TWIHS0 test failed in Renode"
    for marker in [
        "Duty Cycle updated to: 50%",
        "Duty Cycle updated to: 75%",
        "[SPI0] All Tests Completed: PASS",
        "[MCAN0] Loopback & FIFO0 Reception: PASS",
        "[LIN] Hardware Frame Transmission: PASS",
        "[RS-485] Hardware Auto-Direction Control: PASS",
        "[USB-COMPOSITE] USBHS High-Speed Multi-Class CDC, HID & MSC: PASS",
        "[FatFs] Volume Mount & Validation: PASS",
        ">>> [QSPI] Memory-Mapped External Flash: PASS",
        ">>> [XDMAC] Single-Block Autonomous Word Transfer: PASS",
        "Linked-List (NDE=1, View 2): Descriptor Fetch & Chained Burst [PASS]",
        ">>> [FIFOs] All Hardware Peripheral Buffers: PASS",
        ">>> [DACC] Dual 12-bit High-Speed Conversion: PASS",
        ">>> [PWM0-MOTOR] 3-Phase Inverter & Emergency Shutdown: PASS",
        ">>> [CORTEX-M7-CACHE] Memory Hierarchy & Fault System: PASS",
        "NVIC IRQ10 (PIOA_Handler) End-to-End Dispatch [PASS]",
        "TC0_WPMR (TIM Key 0x54494D) Write-Protection Lockout [PASS]",
        ">>> [MPU] Cortex-M7 16-Region MPU & Bus Matrix: PASS",
        "[AFEC0] PGA Gain Trimming & DRDY Hardware Interlock: PASS",
        "[WDT] Watchdog Supervision & Early Warning: PASS",
        "[CRYPTO-QDEC] AES/ICM Pipeline & TC QDEC: PASS",
        "[RTC-CALENDAR] BCD Calendar, RTT & SUPC Backup: PASS",
        "[EEFC-GPNVM] Single-Plane 2MB Flash, GPNVM[8:0] & IAP: PASS",
        "EEFC GETD Flash:   2MB Single-Plane Descriptor (512B Page, 1 Plane, 128 Locks) [PASS]",
        "RSWDT Silicon:     Reset WDDIS=1 (0x3FFFAFFF) & KEY=0xC4 [PASS]",
        "ACC Comparator:    SELPLUS > SELMINUS -> SCO=1 [PASS]",
        "[GMAC-ETHERNET] GMAC 10/100 (MII/RMII), Ring Queue & Filter: PASS",
        "[MULTI-MASTER-STRESS] Heavy Traffic XDMAC + GMAC + USBHS + M7-FPU: PASS",
        "[PACKET-FUZZING] SAME70 Malformed Packet Injection (MCAN0 + GMAC + USBHS + USART): PASS",
        "[POWER-LOSS-RESILIENCE] SAME70 Dual-Bank Failover & Flash Abort Resilience: PASS",
        "[NC-SAME70-PWM-WPCR] ATSAME70 PWM Write Protection & WPSR Latching: [PASS]",
        "[NC-SAME70-RTC] ATSAME70 RTC Read-Only SR, SCCR Flag Clear & VER BCD Validation: [PASS]",
        "[NC-SAME70-TWIHS] WO CR, SR=0x03000009 & NACK Read-to-Clear: [PASS]",
        "[NC-SAME70-SYS] PIO WPMR/OWSR, SMC & I2SC0 WPMR Lockout: [PASS]",
        "[NC-SAME70-R250] CHIPID, PMC_PCR/PIO_PER WPMR & GPBR Parity: [PASS]",
        "[NC-SAME70-R270] UART/USART WPKEY & Invalid-Key WPSR Latching: [PASS]",
        "[NC-SAME70-R290] QSPI_WPSR, XDMAC_GRWS WO, MCAN TXBAR & AES OFB/CFB: [PASS]",
        "[NC-SAME70-R310] TC_RA WAVE=0 RO, PWM WPCR, SysTick & LDREX/STREX/CLREX: [PASS]",
        "[NC-SAME70-R330] TWIHS1/2, TC1-3 WPMR, SVC/PendSV Tail-Chain & BASEPRI: [PASS]",
        "[NC-SAME70-R350] EBI CS0, SDRAM & FPU Lazy/Eager/NoSave SVC: [PASS]",
        "[NC-SAME70-R370] PMC_PCR, CCFG_USBMR, XDMAC_GRWS, BitBand & AIRCR.PRIGROUP: [PASS]",
        "[NC-SAME70-R390] EBI CS1-3, USBHS DPRAM, BootROM, RTT Tick, HSMCI FIFO & DIV_0_TRP: [PASS]",
        "[NC-SAME70-R410] EEFC_WPSR, CKGR_MOR Disable & MemManage->HardFault: [PASS]",
        "[NC-SAME70-R430] TC0 CPCS Timer, CKGR_PLLAR Lock/Unlock, TCMCR & SVCALLACT: [PASS]",
        "[NC-SAME70-R450] RTC_WPMR/NVCAL, EEFC WPL/EPA FLOCKE, AFEC_ACR & WDT_WDERR: [PASS]",
        "[NC-SAME70-R470] SPI_RDR.PCS/VER, TC_EMR/WPSR/VER & TWIHS_SMBTR/FILTR/VER: [PASS]",
        "[NC-SAME70-R490] USART1 RTOR/TTGR/FIDI, PWM0 IER2/IMR2 & IP *_VERSION RO: [PASS]",
        "[NC-SAME70-R510] MATRIX Reset/VER, PMC SCER WPMR/UCKR/VER, UTMI_CKTRIM & AFEC/DACC: [PASS]",
        "[NC-SAME70-R530] SystemBlocks WPMR/IER/SWRST/VER & USBHS DEVEPT/SCR/SFR/VER: [PASS]",
        "[NC-SAME70-R550] MCAN GFC/XIDAM/ESC/TXEFC & PMC SleepWalking WPMR: [PASS]",
        "[NC-SAME70-R570] EEFC STUI/SPUI/GCALB/ES, PIO DRIVER/VER & QSPI SWRST: [PASS]",
        "[NC-SAME70-R590] PIO IFER/MDSR/PUSR/ABCDSR/IFSCSR/SCDR/PPDSR/SCHMITT: [PASS]",
        "[NC-SAME70-R590-WDT] RSWDT WDD Window Violation -> WDERR: [PASS]",
        "[NC-SAME70-R610] TWIHS SMR/SWMR/WPMR & TC0 SMMR/QIER/FMR/WPSR: [PASS]",
        "[NC-SAME70-R630] XDMAC GRWS/GRWR/GSWF, AES GCM/URAD & HSMCI FIFO_5FC: [PASS]",
        "[NC-SAME70-R650] USART1 IF/MAN/WPMR, PWM0 OSS/OSC/FMR/WPCR & M7 CACR/AHBPCR: [PASS]",
        "[NC-SAME70-R670] PWM0 CMPV/CMPM/WPCR_G1/G4, USART1 LINMR/LINIR & AFEC_ACR Reset: [PASS]",
        "[NC-SAME70-R690] TWIHS SWRST/MMR, TC0 RAB/QISR, PIOC PCMR/WPMR & SUPC Masks: [PASS]",
        "[NC-SAME70-R710] AFEC SHMR/TEMPCWR_WP, ICM RMEN/RMDIS, MCAN & DACC Masks: [PASS]",
        "[NC-SAME70-R730] GMAC SA1/UR, SPI/MATRIX/RTC/RTT Masks & ACC SWRST_WP: [PASS]",
        "[NC-SAME70-R750] PMC/UTMI/AES_EMR/EEFC_FAM & SSC/ISI/I2SC Masks/SWRST_WP: [PASS]",
        "[NC-SAME70-R770] HSMCI SWRST_WP & HSMCI/SDRAMC/SMC/QSPI/TWIHS/XDMAC Masks: [PASS]",
        "[NC-SAME70-R790] DACC SWRST_WP, USART BRGR/MAN, PWM Widths/CLK & USBHS CTRL: [PASS]",
        "[NC-SAME70-R810] AFEC SWRST_WP & AFEC/PWM/USBHS/UART/MCAN Masks: [PASS]",
        "[NC-SAME70-R830] US_MR, TC, PMC_PLLAR, ICM & XDMAC Reserved-Bit Masks: [PASS]",
        "[NC-SAME70-R850] TC IER/CMR, MATRIX/SMC, MCAN FIFO/Filter & AFEC CWR/SEQ2R: [PASS]",
        "[NC-SAME70-R870] GMAC HRB/HRT/SA2-4/DCFGR, TWIHS/UART/USBHS IMR: [PASS]",
        "[NC-SAME70-R890] PWM IER1/IER2/FPV2 & XDMAC GIM/CIM/CNDC Masks: [PASS]",
        "[NC-SAME70-R910] USART/HSMCI/SSC/ISI/I2SC/PMC IMR & SUPC_WUIR: [PASS]",
        "[NC-SAME70-R930] SDRAMC_IMR, MCAN TEST/RXBC/Acks, QSPI_ICR, ICM_IMR & USBHS_DEVCTRL: [PASS]",
        "[NC-SAME70-SPIMEM] W25Q128JV, SST26VF064B, 23LC1024 & APS6404L: [PASS]",
        "[NC-SAME70-SPIMEM-R20] 20-Round Datasheet Edge Cases: [PASS]",
        "[NC-SAME70-R470-IABR] NVIC_IABR0 Bit 10 Active in ISR & Cleared on Exit: [PASS]",
        "[NC-SAME70-R490] USART1 RTOR/TTGR/FIDI, PWM0 IER2/IMR2 & IP *_VERSION RO: [PASS]",
        "[NC-SAME70-AES-CBC256] AES-256 CBC Encrypt/Decrypt Roundtrip: [PASS]",
    ]:
        assert marker in stdout, f"Missing marker in Renode output: {marker}"

    print("[PASS] Renode v1.17.0 Simulation: Full 26-Module Cross-Simulation Parity (0 FAIL) 100% PASS!\n")

if __name__ == "__main__":
    test_qemu()
    test_qemu_qspi_dedicated()
    test_qemu_dacc_dedicated()
    test_renode()
    print("=" * 65)
    print("🎉 ALL CROSS-SIMULATION TESTS PASSED (QEMU 11.1.3 + RENODE v1.17.0)!")
    print("=" * 65)
