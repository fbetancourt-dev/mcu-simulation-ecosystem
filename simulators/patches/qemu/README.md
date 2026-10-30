# QEMU Architecture Patches and Tree Overlays

This directory provides both unified `.patch` diff files and direct **Tree Overlay** source files representing where each file belongs in a standard upstream QEMU source tree.

## Directory Structure (Overlay)

To manually apply or inspect files as they sit in the QEMU source tree:

```text
patches/qemu/tree-overlay/
├── hw/
│   └── rx/
│       ├── rx_port.c           # Renesas RX I/O Port Peripheral (PDR, PODR, PIDR, PMR)
│       ├── rx66n.c             # Renesas RX66N MCU SoC (2MB Flash, 1MB RAM, IRQ)
│       └── target-board-rx66n.c # Target Board for RX66N Machine Model
└── include/
    └── hw/
        └── rx/
            ├── rx_port.h       # Header for RX GPIO Port
            └── rx66n.h         # Header for RX66N MCU SoC
```

## Patch Files

- `0003-qemu-rx66n-target-board.patch`: Full unified diff against QEMU v11.1.3 (modifies `hw/rx/Kconfig` and `hw/rx/meson.build`, and adds the above files).

## How to Apply

From the root of `simulators/qemu` (or an upstream QEMU checkout):

```bash
git apply ../../patches/qemu/0003-qemu-rx66n-target-board.patch
```

Or copy the overlay directly:

```bash
cp -r ../../patches/qemu/tree-overlay/* .
```
