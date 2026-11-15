# Architecture Patches & Upstream Integration Guide

This directory contains standalone `.patch` diff files and mirror **Tree Overlays** designed to reproduce all custom architecture additions directly onto clean upstream checkouts of **QEMU 11.1.3** and **Renode v1.17.0**.

---

## 1. QEMU 11.1.3 Upstream Patching Guide

### Target:
- **Baseline:** Upstream QEMU 11.1.3 v11.1.3 (or master)
- **Target Microcontrollers:** Renesas RX66N (RXv3 core) & Target Board for RX66N

### Files Provided:
- Unified patch: `simulators/patches/qemu/0003-qemu-rx66n-target-board.patch`
- In-tree mirror: `simulators/patches/qemu/tree-overlay/`
  - `hw/rx/rx_port.c`
  - `hw/rx/rx66n.c`
  - `hw/rx/target-board-rx66n.c`
  - `include/hw/rx/rx_port.h`
  - `include/hw/rx/rx66n.h`

### How to apply from a clean upstream QEMU 11.1.3 repo:

```bash
# 1. Clone clean upstream QEMU 11.1.3
git clone https://github.com/qemu/qemu.git qemu-clean
cd qemu-clean
git checkout v11.1.3 -b rx66n-support

# 2. Apply patch:
git apply /path/to/mcu-simulation-ecosystem/simulators/patches/qemu/0003-qemu-rx66n-target-board.patch

# Alternatively, copy the tree-overlay files manually:
# cp -r /path/to/mcu-simulation-ecosystem/simulators/patches/qemu/tree-overlay/* .

# 3. Commit the changes:
git add hw/rx/ include/hw/rx/
git commit -m "feat(rx): add Renesas RX66N SoC and Target Board machine model"

# 4. Configure & Build:
./configure --target-list=rx-softmmu --enable-debug
make -j$(nproc)
```

---

## 2. Renode v1.17.0 & TLIB Upstream Patching Guide

### Target:
- **Baseline:** Antmicro Renode v1.17.0 master (commit `55e6d9d9b` or later) + `tlib` submodule
- **Target Architectures:** Native Renesas RX (RXv3) execution in TLIB + C# `RX66N_Port` peripheral

### Files Provided:
- `simulators/patches/renode/0001-tlib-rx-and-tcg-fixes.patch`: Native RX target, instruction decoders, and TCG register safety fixes.
- `simulators/patches/renode/0002-renode-build-script.patch`: Enables `rx.le` in the Renode v1.17.0 build pipeline.
- In-tree mirror: `simulators/patches/renode/tree-overlay/`
  - `src/Infrastructure/src/Emulator/Peripherals/Peripherals/GPIOPort/RX66N_Port.cs`
  - `src/Infrastructure/src/Emulator/Cores/tlib/arch/rx/*`

### How to apply from a clean upstream Renode v1.17.0 repo:

```bash
# 1. Clone clean upstream Renode v1.17.0 with submodules:
git clone --recursive https://github.com/renode/renode.git renode-clean
cd renode-clean
git checkout -b renesas-rx-support

# 2. Apply Renode v1.17.0 build script patch:
git apply /path/to/mcu-simulation-ecosystem/simulators/patches/renode/0002-renode-build-script.patch
git add build.sh
git commit -m "build: add rx.le core to default tlib compilation list"

# 3. Apply C# peripheral model:
cp /path/to/mcu-simulation-ecosystem/simulators/patches/renode/tree-overlay/src/Infrastructure/src/Emulator/Peripherals/Peripherals/GPIOPort/RX66N_Port.cs \
   src/Infrastructure/src/Emulator/Peripherals/Peripherals/GPIOPort/
git add src/Infrastructure/src/Emulator/Peripherals/Peripherals/GPIOPort/RX66N_Port.cs
git commit -m "feat(rx): add C# model for Renesas RX66N I/O Port peripheral"

# 4. Apply TLIB patches to tlib submodule:
cd src/Infrastructure/src/Emulator/Cores/tlib
git checkout -b renesas-rx-support
git apply /path/to/mcu-simulation-ecosystem/simulators/patches/renode/0001-tlib-rx-and-tcg-fixes.patch
git add .
git commit -m "feat(rx): add native Renesas RX (RXv3) architecture support to tlib"

# 5. Build Renode v1.17.0 with native RX and ARM-M support:
cd /path/to/renode-clean
./build.sh --skip-fetch
```

---

## 3. Summary of Patches & Architectures Added

| Patch ID | Component | Architecture / Micro | Description |
| :--- | :--- | :--- | :--- |
| `0003-qemu-rx66n-target-board.patch` | QEMU 11.1.3 (`hw/rx/`) | Renesas RX66N | Adds `rx_port.c` GPIO peripheral, `rx66n.c` SoC, and `target-board-rx66n.c` evaluation board. |
| `0004-qemu-atsame70-soc-and-board.patch` | QEMU 11.1.3 (`hw/arm/`) | Microchip ATSAME70Q21B | Adds `atsame70_soc.c` SoC (Cortex-M7 @ 300MHz), `sam_pio.c` GPIO, `sam_uart.c` Serial, `sam_pwm.c` PWM0, and `sam_e70_xplained.c` board. |
| `0005-qemu-kinetis-k64-k65-k66.patch` | QEMU 11.1.3 (`hw/arm/`) | NXP Kinetis K64/K65/K66 | Adds `kinetis_k6x_soc.c` SoC (Cortex-M4F @ 120/180MHz), `kinetis_gpio.c` GPIO, `kinetis_port.c` Pinmux, `kinetis_uart.c` UART0, `kinetis_ftm.c` FlexTimer PWM, `kinetis_spi.c` DSPI0 with 4-word circular FIFOs, `kinetis_i2c.c` I2C0, `kinetis_flexcan.c` FlexCAN0, `kinetis_sdhc.c` SDHC Host Controller, `kinetis_usb.c` USB0 FS OTG, and `frdm_k64f.c` boards (`frdm-k64f`, `mk64f12`, `mk65`, `mk66fn2m0`). |
| `sam_matrix.c` / `sam_matrix.h` | QEMU 11.1.3 (`hw/arm/`) | ATSAME70 / PIC32CX / SAMD51 | Implements MATRIX AHB Bus Matrix (`0x40088000`) and HMATRIX HSB Crossbar (`0x4100C000`) with Round-Robin / Fixed Priority arbitration and `WPMR` write protection. |
| `samd_aes.c` / `samd_aes.h` | QEMU 11.1.3 (`hw/arm/`) | Microchip SAMD51 / PIC32CX | Implements AES Hardware Accelerator (`0x42002400`) supporting AES-128/192/256 ECB/CBC/CTR, GF($2^{128}$) GFMUL, and CTRLA Enable-Protection. |
| `0001-tlib-rx-and-tcg-fixes.patch` | Renode v1.17.0 / TLIB | Renesas RXv3 | Implements instruction decoders, TCG register allocations, and prevents x86_64 TCG clobbers. |
| `0002-renode-build-script.patch` | Renode v1.17.0 Build | Build system | Adds `rx.le` target to the automated core build matrix. |

