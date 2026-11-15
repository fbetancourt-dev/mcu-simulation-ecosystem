# Embedded Simulators: QEMU & Renode

This directory contains full in-tree source code for **QEMU** and **Renode** configured and pre-patched with all architectural extensions, as well as the **patches/** directory containing standalone diffs and tree-overlay sources.

---

## Directory Structure

```text
simulators/
├── qemu/                  # Full source code of QEMU 11.1.3 + RX66N + ATSAME70 + Kinetis K6x + SAMD51 + PIC32CX
├── renode/                # Full source code of Renode + native RXv3 in tlib + SAM/K6xF peripherals
└── patches/               # Standalone patches & tree-overlay sources
    ├── README.md          # Guide on applying patches to clean upstream repos
    ├── qemu/              # QEMU patches & tree-overlays
    └── renode/            # Renode patches & C# / tlib arch/rx tree-overlay
```

---

## 1. QEMU (`simulators/qemu`)

- **Base Version:** QEMU v11.1.3
- **Architectures Included:**
  - Standard targets: `arm`, `aarch64`, `riscv32`, `riscv64`, `i386`, `x86_64`, `rx`, etc.
  - **Custom Extensions & Silicon Models:**
    - `hw/rx/rx_port.c`: Renesas RX I/O Port Peripheral (PDR, PODR, PIDR, PMR).
    - `hw/rx/rx66n.c`: Renesas RX66N SoC with 2MB Flash ROM, 1MB RAM, and 120 MHz clocking.
    - `hw/rx/target-board-rx66n.c`: Target Board for RX66N machine model (`-machine target-board-rx66n`) with LED0/LED1 telemetry.
    - `hw/arm/sam_matrix.c`: Microchip ATSAME70 MATRIX AHB Bus Matrix (`0x40088000`) & PIC32CX/SAMD51 HMATRIX HSB Crossbar (`0x4100C000`) with Round-Robin/Fixed Priority arbitration and WPMR write protection.
    - `hw/arm/samd_aes.c`: Microchip SAMD51 & PIC32CX-SG AES Hardware Accelerator (`0x42002400`) supporting AES-128/192/256 ECB/CBC/CTR, GF($2^{128}$) GFMUL, CTRLA Enable-Protection, and write gating.
    - `hw/arm/kinetis_sdhc.c`: NXP Kinetis K64F SD Host Controller (`0x400B1000`) with clock gating, command response engine, and block transfer FIFOs.
    - `hw/arm/kinetis_usb.c`: NXP Kinetis K64F USB0 Full-Speed OTG Controller (`0x40072000`) with USBEN enable gating and bus reset latching.
    - `hw/arm/kinetis_spi.c`: NXP Kinetis DSPI0 with 4-word circular TX/RX FIFOs and MDIS/HALT write gating.
    - `hw/arm/atsame70_soc.c` & `sam_e70_xplained.c`: Microchip ATSAME70Q21B SoC and board with PMSAv7 MPU, EEFC GPNVM swap, QSPI XIP.
    - `hw/arm/kinetis_k6x_soc.c` & `frdm_k64f.c`: NXP K64F/K65/K66 SoCs and evaluation boards.
    - `hw/arm/pic32cx_sg_soc.c` & `pic32cx_sg41_cult.c`: Microchip PIC32CX1025SG41128 SoC and Curiosity board.
    - `hw/arm/atsamd51_soc.c`: Microchip ATSAMD51P19A SoC with SERCOM, TRNG, DSU CRC32, AES, and HMATRIX.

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
