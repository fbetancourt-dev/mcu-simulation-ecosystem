# Embedded Simulators: QEMU & Renode

This directory contains full in-tree source code for **QEMU** and **Renode** configured and pre-patched with all architectural extensions, as well as the **patches/** directory containing standalone diffs and tree-overlay sources.

---

## Directory Structure

```text
simulators/
├── qemu/                  # Full source code of QEMU 11.1.3 + Renesas RX66N
├── renode/                # Full source code of Renode + native RXv3 in tlib
└── patches/               # Standalone patches & tree-overlay sources
    ├── README.md          # Guide on applying patches to clean upstream repos
    ├── qemu/              # QEMU patches & hw/rx/ include/hw/rx tree-overlay
    └── renode/            # Renode patches & C# / tlib arch/rx tree-overlay
```

---

## 1. QEMU (`simulators/qemu`)

- **Base Version:** QEMU v11.1.3
- **Architectures Included:**
  - Standard targets: `arm`, `aarch64`, `riscv32`, `riscv64`, `i386`, `x86_64`, `rx`, etc.
  - **Custom Extensions:**
    - `hw/rx/rx_port.c`: Renesas RX I/O Port Peripheral (PDR, PODR, PIDR, PMR).
    - `hw/rx/rx66n.c`: Renesas RX66N SoC with 2MB Flash ROM, 1MB RAM, and 120 MHz clocking.
    - `hw/rx/target-board-rx66n.c`: Target Board for RX66N machine model (`-machine target-board-rx66n`) with LED0/LED1 telemetry.

### Building QEMU:
```bash
cd simulators/qemu
mkdir -p build && cd build
../configure --target-list=rx-softmmu,arm-softmmu --enable-debug
make -j$(nproc)
```

---

## 2. Renode (`simulators/renode`)

- **Base Version:** Antmicro Renode v1.17.0+
- **Architectures Included:**
  - ARM Cortex-M (`cortex-m7` for Microchip ATSAME70Q21B, `cortex-m4`, `cortex-m3`).
  - RISC-V, SPARC, PowerPC, Xtensa.
  - **Custom Extensions:**
    - Native Renesas RX (RXv3) architecture in `src/Infrastructure/src/Emulator/Cores/tlib/arch/rx/`.
    - 64-bit host TCG fixes preventing register clobber aborts.
    - C# peripheral model `RX66N_Port.cs` in `src/Infrastructure/src/Emulator/Peripherals/Peripherals/GPIOPort/`.

### Building Renode:
```bash
cd simulators/renode
./build.sh --skip-fetch
```

---

## 3. Applying Patches to Fresh Upstream Repositories

See [`patches/README.md`](patches/README.md) for full step-by-step instructions on cloning clean upstream checkouts of QEMU or Renode and applying these patches.
