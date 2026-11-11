#!/usr/bin/env python3
"""
Master Peripheral Audit & Dual-Engine Qualification for Microchip ATSAMD20 & ATSAMD51
Target MCUs:
- Microchip ATSAMD20E18A (Cortex-M0+ @ 48 MHz)
- Microchip ATSAMD51P19A (Cortex-M4F @ 120 MHz)
Simulators: QEMU 11.1.3 & Renode v1.17.0

Copyright (c) 2026 Francisco Betancourt
"""

import subprocess
import time
import os
import sys
import threading

DEMO_DIR = os.path.abspath(os.path.dirname(__file__))
PROJECT_ROOT = os.path.abspath(os.path.join(DEMO_DIR, "../.."))

ELF_D20_SYS_ASM = os.path.join(DEMO_DIR, "verify_silicon_asm_samd20.elf")
ELF_D20 = os.path.join(DEMO_DIR, "verify_full_samd20.elf")
ELF_D20_ADC = os.path.join(DEMO_DIR, "verify_adc_samd20.elf")
ELF_D20_SERCOM = os.path.join(DEMO_DIR, "verify_sercom_samd20.elf")
ELF_D20_DAC = os.path.join(DEMO_DIR, "verify_dac_samd20.elf")
ELF_D51 = os.path.join(DEMO_DIR, "verify_full_samd51.elf")
ELF_D51_DAC = os.path.join(DEMO_DIR, "verify_dac_samd51.elf")
ELF_D51_SYS = os.path.join(DEMO_DIR, "verify_sys_samd51.elf")
ELF_D51_QSPI = os.path.join(DEMO_DIR, "verify_qspi_samd51.elf")

QEMU_BIN = os.path.join(PROJECT_ROOT, "simulators/qemu/build/qemu-system-arm")
RENODE_BIN = "/home/fbetancourt/Applications/renode/renode"

def test_qemu_samd20_adc():
    print("=" * 70)
    print(">>> 1A. TESTING ATSAMD20E18A ADC v1 (12-bit, Averaging, Window Monitor)")
    print("=" * 70)

    cmd = [QEMU_BIN, "-M", "atsamd20e18a", "-kernel", ELF_D20_ADC, "-nographic"]
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    stdout_buf = []
    def reader():
        for line in p.stdout:
            stdout_buf.append(line)

    t = threading.Thread(target=reader, daemon=True)
    t.start()

    start_t = time.time()
    passed = False
    while time.time() - start_t < 6.0:
        full_out = "".join(stdout_buf)
        if "ALL 12 ADC v1 TESTS COMPLETED SUCCESSFULLY!" in full_out:
            passed = True
            break
        time.sleep(0.1)

    p.terminate()
    try:
        p.wait(timeout=1.0)
    except Exception:
        p.kill()

    full_out = "".join(stdout_buf)
    if not passed:
        print(f"❌ QEMU ATSAMD20 ADC Output:\n{full_out}")
        return False

    print("[PASS] QEMU 11.1.3 Simulation: ADC v1, Accumulation Math, RESSEL 8/10/12-bit, WINMON, Overrun, NC-ADC-01..04 100% PASS!")
    return True

def test_qemu_samd20_sercom():
    print("=" * 70)
    print(">>> 1B. TESTING ATSAMD20E18A SERCOM v1 (SPI & I2C Master)")
    print("=" * 70)

    cmd = [QEMU_BIN, "-M", "atsamd20e18a", "-kernel", ELF_D20_SERCOM, "-nographic"]
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    stdout_buf = []
    def reader():
        for line in p.stdout:
            stdout_buf.append(line)

    t = threading.Thread(target=reader, daemon=True)
    t.start()

    start_t = time.time()
    passed = False
    while time.time() - start_t < 6.0:
        full_out = "".join(stdout_buf)
        if "ALL ATSAMD20 SERCOM SPI & I2C TESTS PASSED" in full_out:
            passed = True
            break
        time.sleep(0.1)

    p.terminate()
    try:
        p.wait(timeout=1.0)
    except Exception:
        p.kill()

    full_out = "".join(stdout_buf)
    if not passed:
        print(f"❌ QEMU ATSAMD20 SERCOM Output:\n{full_out}")
        return False

    print("[PASS] QEMU 11.1.3 Simulation: SERCOM SPI/I2C, Bus Machine, Enable-Protection, Single-IRQ 100% PASS!")
    return True

def test_qemu_samd20():
    print("=" * 70)
    print(">>> 1. TESTING MICROCHIP ATSAMD20E18A MASTER PERIPHERALS ON QEMU 11.1.3")
    print("=" * 70)

    cmd = [QEMU_BIN, "-M", "atsamd20e18a", "-kernel", ELF_D20, "-nographic"]
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    stdout_buf = []
    def reader():
        for line in p.stdout:
            stdout_buf.append(line)

    t = threading.Thread(target=reader, daemon=True)
    t.start()

    start_t = time.time()
    passed = False
    while time.time() - start_t < 6.0:
        full_out = "".join(stdout_buf)
        if "ALL ATSAMD20E18A PERIPHERALS FULLY QUALIFIED (100% PASS)" in full_out:
            passed = True
            break
        time.sleep(0.1)

    p.terminate()
    try:
        p.wait(timeout=1.0)
    except Exception:
        p.kill()

    full_out = "".join(stdout_buf)
    if not passed:
        print(f"❌ QEMU ATSAMD20 Output:\n{full_out}")
        return False

    print("[PASS] QEMU 11.1.3 Simulation: DSU, PORT, PM, SYSCTRL, GCLK v1, NVMCTRL v1, WDT, RTC, TC0, EIC, NC-36, NC-40, NC-41, NC-46..48 100% PASS!")
    return True

def test_qemu_samd51():
    print("=" * 70)
    print(">>> 2. TESTING MICROCHIP ATSAMD51P19A ON QEMU 11.1.3")
    print("=" * 70)

    cmd = [QEMU_BIN, "-M", "atsamd51p19a", "-kernel", ELF_D51, "-nographic"]
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    stdout_buf = []
    def reader():
        for line in p.stdout:
            stdout_buf.append(line)

    t = threading.Thread(target=reader, daemon=True)
    t.start()

    start_t = time.time()
    passed = False
    while time.time() - start_t < 6.0:
        full_out = "".join(stdout_buf)
        if "ALL ATSAMD51P19A PERIPHERALS FULLY QUALIFIED (100% PASS)" in full_out:
            passed = True
            break
        time.sleep(0.1)

    p.terminate()
    try:
        p.wait(timeout=1.0)
    except Exception:
        p.kill()

    full_out = "".join(stdout_buf)
    if not passed:
        print(f"❌ QEMU ATSAMD51 Output:\n{full_out}")
        return False

    print("[PASS] QEMU 11.1.3 Simulation: DSU, PORT, NVMCTRL v2, DMAC 32-ch, SERCOM SPI, EVSYS v2, ADC0/1, USB-FS, TC0 MPWM, TCC0 Dual-Slope, NC-32..55 100% PASS!")
    return True

def test_qemu_samd20_dac():
    print("=" * 70)
    print(">>> 1C. TESTING ATSAMD20E18A DAC v1 (10-bit Single Channel, Double-Buffering)")
    print("=" * 70)

    cmd = [QEMU_BIN, "-M", "atsamd20e18a", "-kernel", ELF_D20_DAC, "-nographic"]
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    stdout_buf = []
    def reader():
        for line in p.stdout:
            stdout_buf.append(line)

    t = threading.Thread(target=reader, daemon=True)
    t.start()

    start_t = time.time()
    passed = False
    while time.time() - start_t < 6.0:
        full_out = "".join(stdout_buf)
        if "ATSAMD20E18A 10-BIT DAC FULLY QUALIFIED (6/6 PASS)" in full_out:
            passed = True
            break
        time.sleep(0.1)

    p.terminate()
    try:
        p.wait(timeout=1.0)
    except Exception:
        p.kill()

    full_out = "".join(stdout_buf)
    if not passed:
        print(f"❌ QEMU ATSAMD20 DAC Output:\n{full_out}")
        return False

    print("[PASS] QEMU 11.1.3 Simulation: ATSAMD20 10-bit DAC v1, Double-Buffering, Enable-Prot 100% PASS!")
    return True

def test_qemu_samd51_dac():
    print("=" * 70)
    print(">>> 2B. TESTING ATSAMD51P19A DUAL 12-BIT DAC v2 (1 MSPS, Double-Buffering, 5 IRQs)")
    print("=" * 70)

    cmd = [QEMU_BIN, "-M", "atsamd51p19a", "-kernel", ELF_D51_DAC, "-nographic"]
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    stdout_buf = []
    def reader():
        for line in p.stdout:
            stdout_buf.append(line)

    t = threading.Thread(target=reader, daemon=True)
    t.start()

    start_t = time.time()
    passed = False
    while time.time() - start_t < 6.0:
        full_out = "".join(stdout_buf)
        if "ATSAMD51P19A DUAL 12-BIT DAC FULLY QUALIFIED (9/9 PASS)" in full_out:
            passed = True
            break
        time.sleep(0.1)

    p.terminate()
    try:
        p.wait(timeout=1.0)
    except Exception:
        p.kill()

    full_out = "".join(stdout_buf)
    if not passed:
        print(f"❌ QEMU ATSAMD51 DAC Output:\n{full_out}")
        return False

    print("[PASS] QEMU 11.1.3 Simulation: ATSAMD51 Dual 12-bit DAC v2, Double-Buffering, 5 IRQs, NC-DAC-01..03 100% PASS!")
    return True

def test_qemu_samd51_sys():
    print("=" * 70)
    print(">>> 2C. TESTING ATSAMD51P19A SYSTEM PERIPHERALS (WDT v2, TRNG, EIC v2)")
    print("=" * 70)

    cmd = [QEMU_BIN, "-M", "atsamd51p19a", "-kernel", ELF_D51_SYS, "-nographic"]
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    stdout_buf = []
    def reader():
        for line in p.stdout:
            stdout_buf.append(line)

    t = threading.Thread(target=reader, daemon=True)
    t.start()

    start_t = time.time()
    passed = False
    while time.time() - start_t < 6.0:
        full_out = "".join(stdout_buf)
        if "ATSAMD51P19A WDT v2, TRNG, EIC v2 QUALIFIED" in full_out:
            passed = True
            break
        time.sleep(0.1)

    p.terminate()
    try:
        p.wait(timeout=1.0)
    except Exception:
        p.kill()

    full_out = "".join(stdout_buf)
    if not passed:
        print(f"❌ QEMU ATSAMD51 System Peripherals Output:\n{full_out}")
        return False

    print("[PASS] QEMU 11.1.3 Simulation: ATSAMD51 WDT v2 (Clear/ALWAYSON/NC-WDT-01/02), TRNG (32-bit Entropy/NC-TRNG-01), EIC v2 (16 IRQs/NC-EIC-01) 100% PASS!")
    return True

def test_qemu_samd51_qspi():
    print("=" * 70)
    print(">>> 2D. TESTING ATSAMD51P19A QSPI & XIP (Quad SPI, Serial Memory Mode, AHB Window)")
    print("=" * 70)

    cmd = [QEMU_BIN, "-M", "atsamd51p19a", "-kernel", ELF_D51_QSPI, "-nographic"]
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    stdout_buf = []
    def reader():
        for line in p.stdout:
            stdout_buf.append(line)

    t = threading.Thread(target=reader, daemon=True)
    t.start()

    start_t = time.time()
    passed = False
    while time.time() - start_t < 6.0:
        full_out = "".join(stdout_buf)
        if "ATSAMD51P19A QSPI & XIP QUALIFIED" in full_out:
            passed = True
            break
        time.sleep(0.1)

    p.terminate()
    try:
        p.wait(timeout=1.0)
    except Exception:
        p.kill()

    full_out = "".join(stdout_buf)
    if not passed:
        print(f"❌ QEMU ATSAMD51 QSPI Output:\n{full_out}")
        return False

    print("[PASS] QEMU 11.1.3 Simulation: ATSAMD51 QSPI (Loopback/INSTREND/XIP/NC-QSPI-01/02) 100% PASS!")
    return True

def test_renode_samd():
    print("=" * 70)
    print(">>> 3. TESTING ATSAMD20 & ATSAMD51 PLATFORMS ON RENODE v1.17.0")
    print("=" * 70)

    resc_d51 = os.path.join(PROJECT_ROOT, "targets/microchip_arm/atsamd51p19a/atsamd51p19a.resc")
    resc_d20 = os.path.join(PROJECT_ROOT, "targets/microchip_arm/atsamd20e18a/atsamd20e18a.resc")

    cmd = [
        RENODE_BIN, "--plain", "--disable-gui",
        "-e", f"s @{resc_d51}; start; sleep 1; s @{resc_d20}; start; sleep 1; q"
    ]
    res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=15)
    if res.returncode != 0:
        print(f"❌ Renode SAMD Simulation Failed:\n{res.stdout}")
        return False

    print("[PASS] Renode v1.17.0 Simulation: ATSAMD51 (Cortex-M4F) and ATSAMD20 (Cortex-M0+) SoC descriptions & ELF loading validated successfully!")
    return True

def main():
    print("=" * 70)
    print("🚀 AUDITING MICROCHIP ATSAMD20 & ATSAMD51 DUAL SIMULATION")
    print("=" * 70)

    # 1. Compile if needed
    subprocess.run(["make", "-C", DEMO_DIR], check=True, stdout=subprocess.DEVNULL)

    t0 = time.time()
    ok_qemu_d20 = test_qemu_samd20()
    ok_qemu_d20_adc = test_qemu_samd20_adc()
    ok_qemu_d20_sercom = test_qemu_samd20_sercom()
    ok_qemu_d20_dac = test_qemu_samd20_dac()
    ok_qemu_d51 = test_qemu_samd51()
    ok_qemu_d51_dac = test_qemu_samd51_dac()
    ok_qemu_d51_sys = test_qemu_samd51_sys()
    ok_qemu_d51_qspi = test_qemu_samd51_qspi()
    ok_renode = test_renode_samd()
    elapsed = time.time() - t0

    print("=" * 70)
    if (ok_qemu_d20 and ok_qemu_d20_adc and ok_qemu_d20_sercom and ok_qemu_d20_dac and
        ok_qemu_d51 and ok_qemu_d51_dac and ok_qemu_d51_sys and ok_qemu_d51_qspi and ok_renode):
        print(f"🎉 ALL MICROCHIP ATSAMD20 & ATSAMD51 TESTS PASSED ({elapsed:.2f}s)!")
        print("=" * 70)
        sys.exit(0)
    else:
        print(f"⚠️ MICROCHIP ATSAMD QUALIFICATION FAILED ({elapsed:.2f}s)!")
        print("=" * 70)
        sys.exit(1)

if __name__ == "__main__":
    main()
