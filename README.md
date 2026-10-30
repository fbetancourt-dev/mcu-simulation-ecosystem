# MCU Simulation Ecosystem

A unified, multi-architecture emulation laboratory and development suite for microcontrollers using **QEMU** and **Renode**.

This repository centralizes simulator source code, architecture port patches, peripheral models, platform descriptions, bare-metal demonstration firmware, and automated test harnesses across multiple embedded architectures.

---

## Supported Architectures & Targets

| Target MCU | Core Architecture | QEMU Support | Renode Support | Key Demos |
| :--- | :--- | :--- | :--- | :--- |
| **Renesas RX66N** (`RTK5RX66N0C00000BJ`) | Renesas RXv3 CISC (120 MHz) | ✅ Native Machine & SoC model (`target-board-rx66n`) | ✅ Native TLIB RXv3 support & C# Port model | Blinky (LED0/1), ST7565 LCD + Keypad GUI |
| **Microchip ATSAME70Q21B** (SAM E70 Xplained) | ARM Cortex-M7 (300 MHz) with FPU/MPU | ⚠️ Core only (No board model upstream) | ✅ Platform (`sam_e70.repl`) + `SAM4S_PIO` | Bare-metal LED blink (PA5) |
| **Renesas RX66N / R5F566NNHxFC** | Renesas RXv3 | 🔄 Under expansion | 🔄 Under expansion | Evaluation & memory mapping |

---

## Repository Structure

```text
mcu-simulation-ecosystem/
├── simulators/
│   ├── qemu/                  # Full source code of QEMU 11.1.3 + Renesas RX66N
│   ├── renode/                # Full source code of Renode + native RXv3 in tlib
│   └── patches/               # Standalone patches & tree-overlay sources
│       ├── README.md          # Guide on applying patches to clean upstream repos
│       ├── qemu/              # QEMU patches & hw/rx/ include/hw/rx tree-overlay
│       └── renode/            # Renode patches & C# / tlib arch/rx tree-overlay
├── targets/
│   ├── renesas_rx/
│   │   └── rx66n/             # REPL, RESC, QEMU models, and C# peripherals
│   └── microchip_arm/
│       └── atsame70q21b/      # REPL, RESC, and peripheral stubs
├── demos/
│   ├── rx66n_blinky/          # Register-level LED blink for Target Board RX66N
│   ├── rx66n_gui_keypad/      # ST7565 128x64 Graphic LCD + 4x4 Keypad demo
│   └── atsame70q21b_blinky/   # ARM Cortex-M7 bare-metal PA5 blink demo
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

#### ATSAME70Q21B (ARM Cortex-M7) in Renode:
```bash
cd demos/atsame70q21b_blinky
make clean && make
python3 verify_led.py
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
