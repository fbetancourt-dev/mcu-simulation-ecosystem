# MCU Simulation Ecosystem

A unified, multi-architecture emulation laboratory and development suite for microcontrollers using **QEMU 11.1.3** and **Renode v1.17.0**.

This repository centralizes simulator source code, architecture port patches, peripheral models, platform descriptions, bare-metal demonstration firmware, and automated test harnesses across multiple embedded architectures.

---

## Supported Architectures & Targets

| Target MCU | Core Architecture | QEMU 11.1.3 Support | Renode v1.17.0 Support | Key Demos & Dashboards |
| :--- | :--- | :--- | :--- | :--- |
| **Renesas RX66N** (`RTK5RX66N0C00000BJ`) | Renesas RXv3 CISC (120 MHz) | ✅ Native Machine & SoC model (`target-board-rx66n`) | ✅ Native TLIB RXv3 support & C# Port model | Blinky (LED0/1), ST7565 LCD + Keypad GUI, Desktop GUI Dashboard |
| **Microchip ATSAME70Q21B** (SAM E70 Xplained) | ARM Cortex-M7 (300 MHz) with FPU/MPU | ✅ Native Machine, SoC (`sam-e70-xplained`), PIO, UART, PWM0, SPI, TWIHS (I2C), MCAN, LIN, RS485, USBHS, FatFs | ✅ Platform (`atsame70q21b.repl`), PIOA, UART0, USART1, PWM0 | Comprehensive Hardware Demo (LED, Button SW0, UART, PWM0 Scope, SPI, TWIHS, MCAN, LIN, 485, USB, FatFs) + Dual-Engine Desktop GUI |
| **NXP Kinetis K64** (`FRDM-K64F`) | ARM Cortex-M4F (120 MHz) | ✅ Native Machine (`frdm-k64f`, `mk64f12`), SoC, PORT, GPIO, UART0+IRQ, FTM0 PWM, DSPI0, I2C0, FlexCAN0, LIN, RS485, USB0, FatFs | ✅ Autonomous Platform (`frdm_k64f.repl`), Native K6xF UART, SIM, MCG, Python GPIO/WDOG/FTM0/DSPI0/I2C0/FlexCAN0 | Interactive Testbench (RGB LED Blending, SW2/SW3 Buttons, UART0, FTM0 PWM Scope, SPI, I2C, CAN, LIN, 485, USB, FatFs) + Dual-Engine Desktop GUI |
| **NXP Kinetis K65 / K66** (`FRDM-K66F`, `MK66FN2M0`) | ARM Cortex-M4F (180 MHz) | ✅ Native Machines (`mk65`, `mk66fn2m0`), SoC, PORT, GPIO, UART0+IRQ, FTM0 PWM, DSPI0, I2C0, FlexCAN0, LIN, RS485, USB0, FatFs | ✅ Autonomous Platform (`frdm_k66f.repl`), Native K6xF UART, SIM, MCG, Multi-port GPIO/WDOG/FTM0/DSPI0/I2C0/FlexCAN0 | Interactive Testbench (RGB LED Blending, SW2/SW3 Buttons, UART0, FTM0 PWM Scope, SPI, I2C, CAN, LIN, 485, USB, FatFs) + Dual-Engine Desktop GUI |
| **ST STR710RZ** (`STR710FZ2T6`) | ARM7TDMI / ARMv4T (66 MHz) | ✅ Native Machine (`str710-eval`), SoC (`str71x-soc`), IOPORT0 (RGB LEDs/Buttons), TIM0 PWM, UART0+IRQ, BSPI0 (Winbond Flash), I2C0 (FXOS8700CQ), Bosch C_CAN, LIN, RS485, USB0, FatFs | ✅ Platform (`str710_demo.repl`), ARM7TDMI core, IOPORT0, TIM0, BSPI0, I2C0, CAN, USB | Comprehensive Demo (RGB LEDs, SW0/SW1 Buttons, UART0, TIM0 PWM Scope, SPI, I2C, CAN, LIN, 485, USB, FatFs) + Dual-Engine Desktop GUI |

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
- **Run Full Master Peripheral Audit (All 5 MCUs + 28 Negative Controls + Timing Sweeps):**
  ```bash
  ./tools/ecosystem_launcher.py --audit
  # Or run directly:
  python3 verify_all_ecosystem_peripherals.py
  ```
- **Run Standalone Negative Controls Credibility Gate (NC-1 to NC-28):**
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

To prove that the simulation test harness does not produce false-passes under broken hardware or corrupted firmware states, the ecosystem enforces **28 Negative Controls (NC-1 to NC-28)** covering all 5 architectures:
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
