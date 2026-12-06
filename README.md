# MCU Simulation Ecosystem

A unified, multi-architecture emulation laboratory and development suite for microcontrollers using **QEMU 11.1.3** and **Renode v1.17.0**.

This repository centralizes simulator source code, architecture port patches, peripheral models, platform descriptions, bare-metal demonstration firmware, and automated test harnesses across multiple embedded architectures.

---

## Supported Architectures & Targets

| Target MCU | Core Architecture | QEMU 11.1.3 Support | Renode v1.17.0 Support | Key Demos & Dashboards |
| :--- | :--- | :--- | :--- | :--- |
| **Renesas RX66N** (`RTK5RX66N0C00000BJ`) | Renesas RXv3 CISC (120 MHz) | ✅ Native Machine & SoC (`target-board-rx66n`), RXv3 MPU, FACI Dual-Bank Flash, MTU3, POE3, DMACA, DTC, SCI, S12AD, ELC | ✅ Native TLIB RXv3 support & REPL (`rx66n_blinky.repl`) | Blinky (LED0/1), ST7565 LCD + Keypad GUI, Desktop GUI Dashboard |
| **Microchip ATSAME70Q21B** (SAM E70 Xplained) | ARM Cortex-M7 (300 MHz) with FPU/MPU | ✅ Native Machine & SoC (`sam-e70-xplained`), L1 Cache IDs (`CLIDR`/`CTR`/`CCSIDR`), 16-Region PMSAv7 MPU, 3-bit NVIC, MATRIX (`0x40088000`) + WPMR, Single-Plane 2MB EEFC + GPNVM[8:0], QSPI XIP (`0x80000000`), DACC, AFEC0..1, ACC, PWM0..1, XDMAC, GMAC, MCAN0..1, USBHS, AES-128/192/256/TRNG/ICM, HSMCI, SPI0..1, TWIHS0..2 + FXOS8700, TC0..3 + WPMR, UART0..4, USART0..2, PIOA..E + WPMR/OWSR, SMC, SSC, ISI, SDRAMC, I2SC0..1, UTMI, GPBR | ✅ Platform (`atsame70q21b.repl`), 16-Region MPU, 3-bit NVIC, Full C# Peripherals (PMC, MATRIX, EEFC, WDT/RSWDT, RTC, RTT, SUPC, RSTC, PIOA..E + WPMR/OWSR, UART0..4, USART0..2, PWM0..1, AFEC0..1, DACC, ACC, XDMAC, QSPI+XIP, HSMCI, USBHS, MCAN0..1, TRNG, AES-128/192/256, ICM, GMAC, SPI0..1, TWIHS0..2 + FXOS8700, TC0..3 + WPMR, SMC, SSC, ISI, SDRAMC, I2SC0..1, UTMI, GPBR) | Comprehensive 26-Module Bare-Metal Suite + Dedicated QSPI/DACC Qualification + Dual-Engine Desktop GUI |
| **NXP Kinetis K64** (`FRDM-K64F`) | ARM Cortex-M4F (120 MHz) | ✅ Native Machine (`frdm-k64f`, `mk64f12`), AXBS Crossbar Switch, FTFE Dual-Bank Swap, PORT, GPIO, UART0+IRQ, FTM0, DSPI0 4-word circular FIFOs, FlexCAN0, SDHC Host Controller (`0x400B1000`), USB0 FS OTG (`0x40072000`) | ✅ Autonomous Platform (`frdm_k64f.repl`), Native K6xF UART, SIM, MCG, Python GPIO/WDOG/FTM0/DSPI0/I2C0/FlexCAN0 | Interactive Testbench (RGB LED Blending, SW2/SW3 Buttons, UART0, FTM0 PWM Scope, SPI, I2C, CAN, LIN, 485, USB, FatFs) + Dual-Engine Desktop GUI |
| **NXP Kinetis K65 / K66** (`FRDM-K66F`, `MK66FN2M0`) | ARM Cortex-M4F (180 MHz) | ✅ Native Machines (`mk65`, `mk66fn2m0`), AXBS, FTFE Swap, PORT, GPIO, UART0+IRQ, FTM0, DSPI0 4-word circular FIFOs, FlexCAN0, ENET IEEE 1588 PTP | ✅ Autonomous Platform (`frdm_k66f.repl`), 256KB aligned SRAM, Native K6xF UART, SIM, MCG, GPIO/WDOG/FTM0/DSPI0 | Interactive Testbench (RGB LED Blending, SW2/SW3 Buttons, UART0, FTM0 PWM Scope, SPI, I2C, CAN, LIN, 485, USB, FatFs) + Dual-Engine Desktop GUI |
| **ST STR710RZ** (`STR710FZ2T6`) | ARM7TDMI / ARMv4T (66 MHz) | ✅ Native Machine (`str710-eval`), SoC (`str71x-soc`), IOPORT0 (RGB LEDs/Buttons), TIM0 PWM, UART0+IRQ, BSPI0, C_CAN, APB clock gating | ✅ Platform (`str710_demo.repl`), ARM7TDMI core, IOPORT0, TIM0, BSPI0, I2C0, CAN, USB | Comprehensive Demo (RGB LEDs, SW0/SW1 Buttons, UART0, TIM0 PWM Scope, SPI, I2C, CAN, LIN, 485, USB, FatFs) + Dual-Engine Desktop GUI |
| **Microchip SAM D20 / SAM D51** (`ATSAMD20E18A` / `ATSAMD51P19A`) | ARM Cortex-M0+ (48 MHz) & Cortex-M4F (120 MHz) | ✅ Native SoCs (`atsamd20-soc`, `atsamd51-soc`), HMATRIX HSB Crossbar (`0x4100C000`), AES-128/192/256 Hardware Accelerator (`0x42002400`), PM, SYSCTRL, PORT, DSU (CRC32), NVMCTRL, EIC, GCLK, SERCOM, ADC, DAC, WDT, TRNG, QSPI XIP | ✅ Platform REPLs (`samd20.repl`, `samd51.repl`), discrete 4-line SERCOM UART (`SAMD5_UART.cs`) | Unified Master Regressions (`verify_full_samd20.elf`, `verify_full_samd51.elf`), 100% SVD Cross-Parity Verified |
| **Microchip PIC32CX-SG** (`PIC32CX1025SG41128`) | ARM Cortex-M4F (120 MHz) with ECC SRAM | ✅ Native SoC (`pic32cx-sg-soc`), Board (`pic32cx-sg41-cult`), HMATRIX HSB Crossbar (`0x4100C000`), AES-128/192/256 Hardware Accelerator (`0x42002400`), DSU DID `0x61870005`, 138 NVIC IRQs, Cadence GEM GMAC 10/100, QSPI XIP (0x04000000) | ✅ Platform (`pic32cx1025sg.repl`), discrete 4-line SERCOM UART, TC0, DMAC, QSPI | Bare-Metal Qualification Suite (11/11 PASS) + Credibility Gates (16/16 PASS) |

---

## Repository Structure

```text
mcu-simulation-ecosystem/
├── simulators/
│   ├── qemu/                  # Full source code of QEMU 11.1.3 + RX66N + ATSAME70 + Kinetis K6x
│   ├── renode/                # Full source code of Renode v1.17.0 + native RXv3 in tlib + SAM/K6xF peripherals
│   └── patches/               # Standalone patches & tree-overlay sources
│       ├── README.md          # Guide on applying patches to clean upstream repos
│       ├── qemu/              # QEMU 11.1.3 patches (RX66N, ATSAME70, Kinetis K6x) & tree-overlays
│       └── renode/            # Renode v1.17.0 patches (RXv3 tlib & build system) & tree-overlays
├── targets/
│   ├── renesas_rx/
│   │   └── rx66n/             # REPL, RESC, QEMU models, and C# peripherals
│   ├── microchip_arm/
│   │   └── atsame70q21b/      # REPL, RESC, and peripheral models
│   └── nxp_kinetis/
│       ├── k64f/              # REPL, RESC, and peripheral models for FRDM-K64F
│       └── k66f/              # REPL, RESC, and platform profiles for FRDM-K66F
├── demos/
│   ├── rx66n_blinky/          # Dual LED blink + Dual-Engine GUI Dashboard + Automated verification
│   ├── rx66n_gui_keypad/      # ST7565 128x64 Graphic LCD + 4x4 Keypad demo
│   ├── atsame70q21b_blinky/   # ARM Cortex-M7 bare-metal PA5 blink demo
│   ├── atsame70q21b_demo/     # Comprehensive Demo (LED, Button, UART, PWM Scope) + Dual-Engine Desktop GUI
│   ├── frdm_k64f_demo/        # Interactive Testbench (RGB LED, Buttons, UART0, FTM0 Scope) + Dual-Engine Desktop GUI
│   ├── frdm_k66f_demo/        # Interactive Testbench (RGB LED, Buttons, UART0, FTM0 Scope) + Dual-Engine Desktop GUI
│   └── str710_demo/           # ST STR710RZ ARM7TDMI Comprehensive Testbench + Dual-Engine Desktop GUI
├── tools/
│   ├── ecosystem_launcher.py  # Unified Control Center & Multi-Target Launcher
│   └── lcd_gui_visualizer.py  # Interactive graphical terminal visualizer
└── docs/                      # Technical documentation and memory maps
```

---

## Getting Started

### 1. Unified Control Center & Launcher

The repository includes a comprehensive control center (`tools/ecosystem_launcher.py`) to launch dashboards, trigger automated verifications, and rebuild firmware across all target MCUs in both **QEMU 11.1.3** and **Renode v1.17.0**:

- **Launch Interactive Desktop Control Center:**
  ```bash
  ./tools/ecosystem_launcher.py
  ```
- **Run Full Master Peripheral Audit (All 7 MCUs + 80 Negative Controls + Timing Sweeps):**
  ```bash
  ./tools/ecosystem_launcher.py --audit
  # Or run directly:
  python3 verify_all_ecosystem_peripherals.py
  ```
- **Run Standalone Negative Controls Credibility Gate (NC-1 to NC-80):**
  ```bash
  python3 verify_negative_controls.py
  ```
- **CLI Mode for Specific Target (e.g. verify or rebuild):**
  ```bash
  ./tools/ecosystem_launcher.py --verify str710
  ./tools/ecosystem_launcher.py --rebuild str710
  ```

---

### 2. Qualification Baseline & Negative Controls Gate

To prove that the simulation test harness does not produce false-passes under broken hardware or corrupted firmware states, the ecosystem enforces **80 Negative Controls (NC-1 to NC-80)** covering all 7 architectures:
- Detailed status by peripheral and qualification layer: [`CAPABILITY_MATRIX.md`](CAPABILITY_MATRIX.md)
- Complete narrative and architecture audit walkthrough: [`WALKTHROUGH.md`](WALKTHROUGH.md)

---

### 3. Simulators & Patches

The simulator sources in `simulators/qemu` and `simulators/renode` already have all architecture extensions integrated.

If you ever need to apply these patches to a fresh upstream repository of **QEMU 11.1.3** and **Renode v1.17.0**, refer to:
- [`simulators/patches/README.md`](simulators/patches/README.md)

---

### 4. Building and Simulating Individual Demos

#### NXP FRDM-K64F (ARM Cortex-M4F @ 120MHz):
- **Interactive Dual-Engine Desktop GUI (QEMU 11.1.3 & Renode v1.17.0):**
  ```bash
  cd demos/frdm_k64f_demo
  ./gui_demo.py
  ```
- **QEMU 11.1.3 (Console / Serial stdio):**
  ```bash
  simulators/qemu/build/qemu-system-arm \
    -M frdm-k64f \
    -kernel demos/frdm_k64f_demo/build/frdm_k64f_demo.elf \
    -nographic
  ```
- **Renode v1.17.0 Simulation & Analysis:**
  ```bash
  renode demos/frdm_k64f_demo/frdm_k64f_demo.resc
  ```
- **Automated Cross-Emulator Verification Suite:**
  ```bash
  ./demos/frdm_k64f_demo/verify_full_demo.py
  ```

#### NXP FRDM-K66F / MK65 / MK66 (ARM Cortex-M4F @ 180MHz):
- **Interactive Dual-Engine Desktop GUI (QEMU 11.1.3 & Renode v1.17.0):**
  ```bash
  cd demos/frdm_k66f_demo
  ./gui_demo.py
  ```
- **QEMU 11.1.3 (Console / Serial stdio):**
  ```bash
  simulators/qemu/build/qemu-system-arm \
    -M mk66fn2m0 \
    -kernel demos/frdm_k66f_demo/build/frdm_k66f_demo.elf \
    -nographic
  ```
- **Renode v1.17.0 Simulation & Analysis:**
  ```bash
  renode demos/frdm_k66f_demo/frdm_k66f_demo.resc
  ```
- **Automated Cross-Emulator Verification Suite:**
  ```bash
  ./demos/frdm_k66f_demo/verify_full_demo.py
  ```

#### Microchip ATSAME70Q21B (ARM Cortex-M7 @ 300MHz):
- **Interactive Dual-Engine Desktop GUI (QEMU 11.1.3 & Renode v1.17.0):**
  ```bash
  cd demos/atsame70q21b_demo
  ./gui_demo.py
  ```
- **QEMU 11.1.3 (Console / Serial stdio):**
  ```bash
  simulators/qemu/build/qemu-system-arm \
    -M sam-e70-xplained \
    -kernel demos/atsame70q21b_demo/build/atsame70_demo.elf \
    -nographic
  ```
- **Renode v1.17.0 Simulation & Analysis:**
  ```bash
  renode demos/atsame70q21b_demo/atsame70q21b_demo.resc
  ```
- **Automated Cross-Emulator Verification Suite:**
  ```bash
  ./demos/atsame70q21b_demo/verify_full_demo.py
  ```

#### Renesas Target Board RX66N (Renesas RXv3 @ 120MHz):
- **Interactive Dual-Engine Desktop GUI (QEMU 11.1.3 & Renode v1.17.0):**
  ```bash
  cd demos/rx66n_blinky
  ./gui_demo.py
  ```
- **QEMU 11.1.3 Simulation:**
  ```bash
  qemu-system-rx -M target-board-rx66n -bios demos/rx66n_blinky/build/rx66n_blinky.bin -nographic
  ```
- **Renode v1.17.0 Simulation:**
  ```bash
  renode -e "s @demos/rx66n_blinky/rx66n_blinky.resc; start"
  ```
- **Automated Cross-Emulator Verification Suite:**
  ```bash
  ./demos/rx66n_blinky/verify_full_demo.py
  ```

---

## 🔒 Verification & Tool Qualification Gates

The ecosystem enforces a strict 5-Phase Qualification Lifecycle (`mcu-emulator-architect`) across all silicon models:

1. **Master Ecosystem Peripheral Audit (7 Targets):**
   ```bash
   python3 verify_all_ecosystem_peripherals.py
   ```
2. **Negative Controls Credibility Gate (83 Traps):**
   ```bash
   python3 verify_negative_controls.py
   ```
   *Guarantees zero false-passes by trapping illegal memory access, clock-gating violations, uninitialized XIP, and buffer overruns.*
3. **Automated SVD Cross-Parity Engine:**
   ```bash
   python3 scripts/verify_svd_parity.py
   ```
   *Validates MMIO base addresses and NVIC vector assignments directly against official vendor CMSIS-SVD files.*
4. **Virtual Time & Snapshot Determinism:**
   ```bash
   python3 verify_quantum_and_snapshots.py
   ```

---

## 📚 Documentation & Specifications

- **[CAPABILITY_MATRIX.md](CAPABILITY_MATRIX.md):** Formal Phase IV Declarative Truth specification tracking peripheral implementation fidelity.
- **[CHANGELOG.md](CHANGELOG.md):** Semantic version history detailing all architectures, models, and bugfixes.
- **[docs/](docs/):** Architecture design records, memory maps, and silicon datasheets.

