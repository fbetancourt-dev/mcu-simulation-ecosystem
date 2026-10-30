# QEMU Architecture Patches and Tree Overlays

This directory provides both unified `.patch` diff files and direct **Tree Overlay** source files representing where each file belongs in a standard upstream QEMU source tree.

## Directory Structure (Overlay)

To manually apply or inspect files as they sit in the QEMU source tree:

```text
patches/qemu/tree-overlay/
├── hw/
│   ├── arm/
│   │   ├── sam_pio.c           # Microchip SAM Parallel I/O Controller (PIO with GPIO in/out)
│   │   ├── sam_uart.c          # Microchip SAM UART/USART Serial Controller Model
│   │   ├── sam_pwm.c           # Microchip SAM PWM Controller Model (PWM0)
│   │   ├── atsame70_soc.c      # Microchip ATSAME70Q21B SoC Model (Cortex-M7)
│   │   └── sam_e70_xplained.c  # SAM E70 Xplained Ultra Machine Model
│   └── rx/
│       ├── rx_port.c           # Renesas RX I/O Port Peripheral (PDR, PODR, PIDR, PMR)
│       ├── rx66n.c             # Renesas RX66N MCU SoC (2MB Flash, 1MB RAM, IRQ)
│       └── target-board-rx66n.c # Target Board for RX66N Machine Model
└── include/
    └── hw/
        ├── arm/
        │   ├── sam_pio.h       # SAM PIO controller definitions
        │   ├── sam_uart.h      # SAM UART controller definitions
        │   ├── sam_pwm.h       # SAM PWM controller definitions
        │   └── atsame70_soc.h  # ATSAME70 SoC definitions
        └── rx/
            ├── rx_port.h       # Header for RX GPIO Port
            └── rx66n.h         # Header for RX66N MCU SoC
```

## Patch Files

- `0003-qemu-rx66n-target-board.patch`: Full unified diff against QEMU v11.1.3 for Renesas RX66N and Target Board.
- `0004-qemu-atsame70-soc-and-board.patch`: Full unified diff against QEMU v11.1.3 adding Microchip ATSAME70Q21B SoC (ARM Cortex-M7 @ 300MHz), SAM PIO Controller (GPIO in/out), SAM UART/USART, SAM PWM0, and SAM E70 Xplained Ultra machine board.
- `0005-qemu-kinetis-k64-k65-k66.patch`: Full unified diff against QEMU v11.1.3 adding NXP Kinetis K64/K65/K66 SoCs (Cortex-M4F), PORT, GPIO, UART+IRQ, FTM PWM, DSPI, I2C, and FlexCAN.
- `0006-qemu-str710-eval.patch`: Full unified diff against QEMU v11.1.3 adding STMicroelectronics STR710RZ SoC (ARM7TDMI / ARMv4T @ 66MHz) and STR710-EVAL evaluation board model.

## How to Apply

From the root of `simulators/qemu` (or an upstream QEMU checkout):

```bash
git apply ../../patches/qemu/0003-qemu-rx66n-target-board.patch
git apply ../../patches/qemu/0004-qemu-atsame70-soc-and-board.patch
git apply ../../patches/qemu/0005-qemu-kinetis-k64-k65-k66.patch
git apply ../../patches/qemu/0006-qemu-str710-eval.patch
```

Or copy the overlay directly:

```bash
cp -r ../../patches/qemu/tree-overlay/* .
```
