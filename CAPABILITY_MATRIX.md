# MCU Simulation Ecosystem - Capability & Evidence Matrix
**Document Version:** 1.0.0 (Phase IV Qualification)  
**Date:** October 2026  
**Author:** Francisco Betancourt  
**Auditors & Tool Qualification Alignment:** OpenAI Codex CLI, Samantha (ChatGPT Plus), ISO 26262 Part 8 TCL Assessment  

---

## 1. Validation Layers & Evidence Hierarchy

To eliminate ambiguity between virtual emulation artifacts and physical silicon behavior, every test result and feature claim in this ecosystem is evaluated across four distinct validation layers:

| Layer | Validation Focus | Test Vehicle | Scope & Limitations |
| :--- | :--- | :--- | :--- |
| **Layer 1: Firmware Logic** | State machines, parsers, journals, ring buffers, math algorithms, CRC/ECC routines. | QEMU TCG & Renode Translation Engine | Validates 100% of the C/Assembly logic and instruction flow. Demonstrates algorithmic correctness irrespective of hardware timing. |
| **Layer 2: Peripheral Contract** | MMIO register semantics, W1C bit clearing, DMA descriptor handoffs, interrupt latching to NVIC/EIC/ICU. | QEMU C Models (`hw/`) & Renode PythonPeripherals | Proves that the peripheral driver conforms to the register interface, status bits, and interrupt generation expected by software. |
| **Layer 3: System Integration** | Concurrent bus mastering, cross-peripheral interactions, descriptor exhaustion, external loopbacks. | Virtual Bus Matrix (AHB/AXI/Crossbar/APB) | Demonstrates interaction between firmware, DMA controllers, and communication pipelines under deterministic virtual time. |
| **Layer 4: Physical Characterization** | Analog slew rates, bus arbitration latency, D-cache line eviction stalls, power rail hold-up capacitors. | Physical Silicon / HIL Bench (J-Link, RTT) | **Requires physical hardware**. Virtual emulators with unified host memory and single-instruction quantum cannot substitute for electrical characterization. |

---

## 2. Target Microcontroller Silicon Specifications

| MCU Target | Silicon Part Number | Core & Frequency | On-Chip Flash | On-Chip SRAM | Key Silicon Distinctions & Constraints |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **NXP FRDM-K64F** | `MK64FN1M0VLL12` | Cortex-M4F @ 120 MHz | 1024 KB P-Flash | 256 KB SRAM | **No dedicated FlexNVM hardware array** (present only on `FX` devices). Uses 4 KB FlexRAM as Programming Acceleration RAM with software wear-leveling journal for EEPROM emulation. |
| **NXP FRDM-K66F** | `MK66FN2M0VMD18` | Cortex-M4F @ 180 MHz | 2048 KB Dual-Bank | 256 KB SRAM | Supports High-Speed USB 480 Mbps with on-chip UTMI transceiver; IEEE 1588 PTP hardware timestamping; HSRUN high-speed mode. |
| **Microchip ATSAME70** | `ATSAME70Q21B` | Cortex-M7 @ 300 MHz | 2048 KB Dual-Bank | 384 KB SRAM | **10/100 Mbps Fast Ethernet** (MII/RMII). The GMAC block does not support Gigabit Ethernet. Features 16 KB I/D-Cache with MPU and Bosch M_CAN. |
| **Renesas Target Board** | `R5F566NDDFP` | RXv3 CISC @ 120 MHz | 2048 KB Dual-Bank | 640 KB SRAM | Includes 32 KB dedicated Data Flash with Background Operation (BGO) and dual-bank swap via `FBKSEL`. |
| **STMicroelectronics** | `STR710FZ2T6` | ARM7TDMI @ 66 MHz | 272 KB Flash | 64 KB SRAM | Embedded Interrupt Controller (EIC), Bosch C_CAN, BSPI, APB1/APB2 bridges. **No Ethernet MAC, No Hardware MPU, No DAC**. |

---

## 3. Comprehensive Feature Capability Matrix

### Legend
- `VERIFIED_FULL`: End-to-end verified across Firmware (Layer 1), Peripheral Contract (Layer 2), and System Integration (Layer 3) in both QEMU 11.1.3 and Renode v1.17.0.
- `FIRMWARE_ONLY`: Firmware state machine and logic verified (Layer 1); executed via simplified MMIO or memory-mapped stub.
- `NOT_IN_SILICON`: The physical microcontroller die does not contain this peripheral block. Explicitly skipped and audited in the test runner.
- `HIL_REQUIRED`: Requires a physical hardware-in-the-loop bench with an oscilloscope or logic analyzer to validate real physical electrical timings (Layer 4).

| Feature / Peripheral Module | NXP FRDM-K64F (`MK64FN1M0`) | NXP FRDM-K66F (`MK66FN2M0`) | Microchip ATSAME70 (`ATSAME70Q21B`) | Renesas RX66N (`R5F566ND`) | ST STR710RZ (`STR710FZ2`) |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **1. GPIO & Pin Routing** | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` |
| **2. Timers & PWM Generation** | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` |
| **3. Serial UART / USART / SCI** | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` |
| **4. High-Speed SPI / BSPI** | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` |
| **5. I2C Bus & Sensor Telemetry** | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` |
| **6. CAN Bus (FlexCAN / M_CAN / C_CAN)**| `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` |
| **7. LIN Bus Master Framing** | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` |
| **8. RS-485 Half-Duplex Handshake** | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` |
| **9. USB Controller (FS/HS OTG)** | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` |
| **10. FatFs Storage Stack** | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` |
| **11. QSPI Flash Interface** | `NOT_IN_SILICON` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `NOT_IN_SILICON` |
| **12. DMA Autonomous Transfer** | `VERIFIED_FULL` (eDMA) | `VERIFIED_FULL` (eDMA) | `VERIFIED_FULL` (XDMAC) | `VERIFIED_FULL` (DMACA/DTC) | `VERIFIED_FULL` (DMA) |
| **13. Hardware FIFO Management** | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` |
| **14. Digital-to-Analog Converter (DAC)** | `VERIFIED_FULL` (12-bit) | `VERIFIED_FULL` (12-bit) | `VERIFIED_FULL` (DACC) | `VERIFIED_FULL` (12-bit) | `NOT_IN_SILICON` |
| **15. Motor Control & Fault Brake** | `VERIFIED_FULL` (FTM0) | `VERIFIED_FULL` (FTM0) | `VERIFIED_FULL` (PWM0) | `VERIFIED_FULL` (MTU3+POE3) | `VERIFIED_FULL` (TIM0) |
| **16. Nested Vectored Interrupts** | `VERIFIED_FULL` (NVIC) | `VERIFIED_FULL` (NVIC) | `VERIFIED_FULL` (NVIC) | `VERIFIED_FULL` (ICU) | `VERIFIED_FULL` (EIC/FIQ) |
| **17. Memory Protection Unit (MPU)** | `VERIFIED_FULL` (Freescale) | `VERIFIED_FULL` (Freescale) | `VERIFIED_FULL` (ARM MPU) | `VERIFIED_FULL` (Renesas MPU)| `NOT_IN_SILICON` |
| **18. Analog-to-Digital Converter (ADC)**| `VERIFIED_FULL` (16-bit PDB) | `VERIFIED_FULL` (ADC Sync) | `VERIFIED_FULL` (AFEC0) | `VERIFIED_FULL` (S12AD) | `VERIFIED_FULL` (12-bit 4CH) |
| **19. Watchdog Supervision (WDOG/WDT)** | `VERIFIED_FULL` | `VERIFIED_FULL` (EWM) | `VERIFIED_FULL` | `VERIFIED_FULL` (IWDT) | `VERIFIED_FULL` (PRCCU) |
| **20. Hardware CRC & Cryptography** | `VERIFIED_FULL` (CRC32/RNGB)| `VERIFIED_FULL` (CRC32) | `VERIFIED_FULL` (AES/ICM) | `VERIFIED_FULL` (TSIP/CRC) | `VERIFIED_FULL` (CRC32) |
| **21. Power Management & Low-Power RTC** | `VERIFIED_FULL` (SMC+RTC) | `VERIFIED_FULL` (HSRUN) | `VERIFIED_FULL` (SUPC+RTT)| `VERIFIED_FULL` (RTCc) | `VERIFIED_FULL` (PRCCU+RTC) |
| **22. Non-Volatile Flash & Boot Swap** | `VERIFIED_FULL` (FlexRAM Emul)| `VERIFIED_FULL` (Dual-Bank)| `VERIFIED_FULL` (Dual-Bank)| `VERIFIED_FULL` (Dual-Bank)| `VERIFIED_FULL` (BOOTCR Remap)|
| **23. Ethernet MAC & Descriptors** | `VERIFIED_FULL` (ENET 10/100)| `VERIFIED_FULL` (ENET+PTP)| `VERIFIED_FULL` (GMAC 10/100)| `VERIFIED_FULL` (EDMAC) | `NOT_IN_SILICON` |
| **24. Multi-Master Stress Campaign** | `VERIFIED_FULL` (DMA+CPU) | `VERIFIED_FULL` (DMA+CPU) | `VERIFIED_FULL` (DMA+CPU) | `VERIFIED_FULL` (DMA+CPU) | `VERIFIED_FULL` (DMA+CPU) |
| **25. Protocol Malformed Fuzzing** | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` |
| **26. Power-Loss Recovery Suite** | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` | `VERIFIED_FULL` |

---

## 4. Emulator Discrepancies & Tool Qualification Notes

1. **Host-Target Accidental Coherency:**
   - Both QEMU and Renode execute virtual target instructions in host user-space memory where CPU caches are coherent by default.
   - While drivers execute explicit `SCB_CleanInvalidateDCache` and `SCB_InvalidateDCache` commands, the emulation environment does not natively simulate dirty cache line overwrite bugs unless instrumented via Negative Controls (see Phase IV Part 3).
2. **Instant Peripheral Completion:**
   - Simulated DMA transfers and Flash commands execute in zero or discrete virtual cycles. Timeouts, polling loops, and ISR latency must be tested using virtual clock steps and timer events.
3. **Silicon Errata Awareness:**
   - Real-world errata (e.g. ATSAME70 GMAC transmit buffer wrap errata, K64F FlexCAN wake-up glitch) are not modeled in baseline QEMU/Renode peripherals and require target-specific software workarounds.

---

## 5. Negative Controls & Credibility Gates (ISO 26262 Part 8 / DO-330)

To prove that the test suite does not produce vacuous passes, the following Negative Controls are systematically evaluated by `verify_negative_controls.py`:

| Control ID | Target MCU | Induced Failure Stimulus | Expected Negative Control Behavior | Status |
| :--- | :--- | :--- | :--- | :---: |
| **NC-1** | **ATSAME70** | Injected corrupted Plane 1 CRC/signatures during OTA dual-bank swap. | GPNVM2 bit swap is blocked; system aborts swap and retains Golden Plane 0 without crash. | `PASSED` |
| **NC-2** | **NXP K64F** | Injected truncated USB-FS descriptors and unmapped command characters. | USB-FS issues `BD_STAT_STALL` handshake; parser ignores invalid characters without false peripheral PASS. | `PASSED` |
| **NC-3** | **ST STR710** | Injected unacknowledged CAN transmission & corrupted Bank 1 parameter flash. | `CAN_SR.LEC=0x03 (AckError)` latched; bootloader rejects Bank 1 and reverts to Bank 0 safe calibration table. | `PASSED` |
| **NC-4** | **Renesas RX66N** | Corrupted Bank 1 firmware image and attempted dual-bank swap. | Bootloader verifies invalid CRC32; `FBKSEL` bank swap is blocked; execution continues safely in Bank 0. | `PASSED` |

---

## 6. Virtual Time Determinism & Snapshot Resilience (ISO 26262 Part 8 TCL / DO-330)

To guarantee that the virtual execution environment is robust against temporal jitter, quantum granularity shifts, and VM checkpointing, the testbench systematically validates:

| Validation Test | Emulation Engine | Test Methodology & Range | Qualification Assertion | Status |
| :--- | :--- | :--- | :--- | :---: |
| **Time Quantum Sensitivity** | **Renode v1.17.0** | Sweeps global time quanta across `0.0001s` (Fine), `0.001s` (Standard), and `0.01s` (Coarse) on ATSAME70 and FRDM-K64F. | Zero deadlocks, invariant CPU instruction pointer progression, and orderly interrupt dispatch. | `PASSED` |
| **Deterministic Clocking** | **QEMU 11.1.3** | Executes under `-icount shift=auto,align=off` instruction-counting virtual clock. | Fully deterministic instruction progression decoupled from host CPU clock frequency and scheduling jitter. | `PASSED` |
| **State Snapshot & Restore** | **Renode v1.17.0** | Saves complete VM memory, CPU register banks, and peripheral states to disk via `Save`, resets the simulator, and reloads via `Load`. | Pre-snapshot and post-restore `PC` and `SP` state matches 100% without dropped transactions. | `PASSED` |


