# MCU Simulation Ecosystem

A unified, multi-architecture emulation laboratory and development suite for microcontrollers using **QEMU** and **Renode**.

This repository centralizes simulator source code, architecture port patches, peripheral models, platform descriptions, bare-metal demonstration firmware, and automated test harnesses across multiple embedded architectures.

---

## Supported Architectures & Targets

| Target MCU | Core Architecture | QEMU Support | Renode Support | Key Demos |
| :--- | :--- | :--- | :--- | :--- |
| **Renesas RX66N** (`RTK5RX66N0C00000BJ`) | Renesas RXv3 CISC (120 MHz) | ✅ Native Machine & SoC model (`target-board-rx66n`) | ✅ Native TLIB RXv3 support & C# Port model | Blinky (LED0/1), ST7565 LCD + Keypad GUI |
| **Microchip ATSAME70Q21B** (SAM E70 Xplained) | ARM Cortex-M7 (300 MHz) with FPU/MPU | ✅ Native Machine, SoC (`sam-e70-xplained`), PIO, UART, PWM0 | ✅ Platform (`atsame70q21b.repl`), PIOA, UART0, USART1, PWM0 | Comprehensive Hardware Demo (LED, Button SW0, UART, PWM) + Desktop GUI |
| **NXP Kinetis K64 / K65 / K66** (`FRDM-K64F`, `MK66F`) | ARM Cortex-M4F (120 / 180 MHz) | ✅ Native Machines (`frdm-k64f`, `mk64f12`, `mk65`, `mk66fn2m0`), SoC, PORT, GPIO, UART0, FTM0 PWM | ✅ Autonomous Platform (`frdm_k64f.repl`), Native K6xF UART, SIM, MCG, Python GPIO/WDOG/FTM0 | Interactive Testbench (RGB LED, SW2/SW3 Buttons, UART0, FTM0 PWM) + Desktop GUI |

---

## Repository Structure

```text
mcu-simulation-ecosystem/
├── simulators/
│   ├── qemu/                  # Full source code of QEMU 11.1.3 + RX66N + ATSAME70 + Kinetis K6x
│   ├── renode/                # Full source code of Renode + native RXv3 in tlib + SAM/K6xF peripherals
│   └── patches/               # Standalone patches & tree-overlay sources
│       ├── README.md          # Guide on applying patches to clean upstream repos
│       ├── qemu/              # QEMU patches (RX66N, ATSAME70, Kinetis K6x) & tree-overlays
│       └── renode/            # Renode patches (RXv3 tlib & build system) & tree-overlays
├── targets/
│   ├── renesas_rx/
│   │   └── rx66n/             # REPL, RESC, QEMU models, and C# peripherals
│   ├── microchip_arm/
│   │   └── atsame70q21b/      # REPL, RESC, and peripheral models
│   └── nxp_kinetis/
│       ├── k64f/              # REPL, RESC, and peripheral models for FRDM-K64F
│       └── k66f/              # REPL and platform profiles for K66
├── demos/
│   ├── rx66n_blinky/          # Register-level LED blink for Target Board RX66N
│   ├── rx66n_gui_keypad/      # ST7565 128x64 Graphic LCD + 4x4 Keypad demo
│   ├── atsame70q21b_blinky/   # ARM Cortex-M7 bare-metal PA5 blink demo
│   ├── atsame70q21b_demo/     # Comprehensive Demo (LED, Button, UART, PWM) + Desktop GUI
│   └── frdm_k64f_demo/        # Interactive Testbench (RGB LED, Buttons, UART0, FTM0) + Desktop GUI
├── tools/
│   └── lcd_gui_visualizer.py  # Interactive graphical terminal visualizer
└── docs/                      # Technical documentation and memory maps
```

---

## Getting Started

### 1. Simulators & Patches

The simulator sources in `simulators/qemu` and `simulators/renode` already have all architecture extensions integrated.

If you ever need to apply these patches to a fresh upstream repository, refer to:
- [`simulators/patches/README.md`](simulators/patches/README.md)

### 2. Building and Simulating Demos

#### ATSAME70Q21B Comprehensive Demo (ARM Cortex-M7):

- **Interactive Desktop GUI Testbench:**
  ```bash
  cd demos/atsame70q21b_demo
  ./gui_demo.py
  ```

- **QEMU (Console / Serial stdio):**
  ```bash
  simulators/qemu/build/qemu-system-arm \
    -M sam-e70-xplained \
    -kernel demos/atsame70q21b_demo/build/atsame70_demo.elf \
    -nographic
  ```

- **Renode Simulation & Analysis:**
  ```bash
  renode demos/atsame70q21b_demo/atsame70q21b_demo.resc
  ```

- **Automated Verification Suite:**
  ```bash
  ./demos/atsame70q21b_demo/verify_full_demo.py
  ```

#### NXP FRDM-K64F / K66F (ARM Cortex-M4F):

- **Interactive Desktop GUI Testbench:**
  ```bash
  cd demos/frdm_k64f_demo
  ./gui_demo.py
  ```

- **QEMU (Console / Serial stdio):**
  ```bash
  simulators/qemu/build/qemu-system-arm \
    -M frdm-k64f \
    -kernel demos/frdm_k64f_demo/build/frdm_k64f_demo.elf \
    -nographic
  ```

- **Renode Simulation & Analysis:**
  ```bash
  renode demos/frdm_k64f_demo/frdm_k64f_demo.resc
  ```

- **Automated Cross-Emulator Verification Suite:**
  ```bash
  ./demos/frdm_k64f_demo/verify_full_demo.py
  ```

#### Renesas RX66N (RXv3) in QEMU:
```bash
cd demos/rx66n_blinky
make clean && make
./simulate.sh
```

#### Renesas RX66N in Renode:
```bash
renode -e "s @targets/renesas_rx/rx66n/target_board_rx66n.resc; start"
```
