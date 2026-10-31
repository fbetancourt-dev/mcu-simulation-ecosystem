# MCU Simulation Ecosystem - Complete Architecture & Qualification Walkthrough
**Document Version:** 2.0.0 (Comprehensive Multi-Phase Qualification Baseline)  
**Date:** October 2026  
**Author:** Francisco Betancourt  
**Independent Peer Auditors:** OpenAI Codex CLI, Samantha (ChatGPT Plus), Gemini Peer  
**Target Microcontrollers:**
1. **NXP FRDM-K64F** (`MK64FN1M0VLL12`, Cortex-M4F @ 120 MHz)
2. **NXP FRDM-K66F** (`MK66FN2M0VMD18`, Cortex-M4F @ 180 MHz)
3. **Microchip ATSAME70Q21B** (`ATSAME70Q21B`, Cortex-M7 @ 300 MHz)
4. **Renesas Target Board RX66N** (`R5F566NNHDFP` / `R5F566NDDFP`, RXv3 CISC @ 120 MHz)
5. **STMicroelectronics STR710RZ** (`STR710FZ2T6`, ARM7TDMI / ARMv4T @ 66 MHz)
**Simulation Engines:** **QEMU 11.1.3** and **Renode v1.17.0**

---

## 1. Executive Summary & Qualification Baseline

The **MCU Simulation Ecosystem** is an open-source, dual-simulator software-in-the-loop (SIL) and virtual hardware-in-the-loop (vHIL) engineering testbench. It coordinates **QEMU 11.1.3** (for full-peripheral MMIO emulation, DMA controllers, and communication buses) and **Renode v1.17.0** (for multi-node step clocking, memory mapping, and snapshot checkpointing).

### Qualification Scope & Engineering Integrity
> [!NOTE]
> Following peer reviews and audits by **OpenAI Codex CLI**, **Samantha (ChatGPT Plus)**, and **Gemini Peer**, this ecosystem provides a **Tool Validation Evidence Baseline for SIL/vHIL Regression Testing**.
> In adherence to safety-critical engineering standards, it is transparently documented that running these automated testbenches establishes regression evidence for software drivers, but does not constitute an accredited tool certification under ISO 26262 Part 8 TCL or DO-330 (which requires formal Tool Safety Plans, Tool Impact/Error Detection assessments, and physical HIL correlation).

---

## 2. Phase-by-Phase Architectural Progression

### Phase I: Foundations & Basic Peripherals
- **Core CPU & Memory Models**: Validated instruction execution across ARMv7-M (Cortex-M4F, Cortex-M7), RXv3 (CISC), and ARMv4T (ARM7TDMI).
- **Core Buses & Interconnects**: Mapped peripheral address spaces for AHB, APB, Crossbar, and AXI matrix interconnects.
- **Fundamental Peripherals**: Verified MMIO register access, GPIO toggling, pushbuttons, UART serial consoles (115200 8N1), timers, and interrupt vector tables.

### Phase II: Advanced Communication & Storage Peripherals
- **Networking Block (Option B)**:
  - *FRDM-K64F*: ENET 10/100 MAC with circular buffer descriptors and MAC filtering.
  - *FRDM-K66F*: Enhanced 32-byte buffer descriptors, IEEE 1588 PTP timer capture, and checksum offload.
  - *ATSAME70*: GMAC 10/100 (Fast Ethernet) with ring queue buffer descriptors (`RBQB`/`TBQB`).
  - *RX66N*: ETHERC and EDMAC circular descriptor chains with DMA ownership handoff.
  - *STR710*: Audited silicon non-presence (hardware lacks internal MAC; requires external SPI/USB NIC).
- **Modular USB Stacks**: Implemented 7 discrete USB device profiles (Solo Keyboard, Solo Mouse, Combo Keyboard+Mouse, Solo Mass Storage, Solo CDC-ACM, DAPLink Debugger, and Composite CDC+HID+MSC).
- **Embedded File Systems**: Validated FatFs FAT32 file volume mounting, file creation, read/write verification, and sector sync.
- **Analog & Motion Control**: Validated 12-bit DAC waveform generation, ADC multichannel acquisition, and motor control PWM with hardware fault-brake shutoff (FTM0, MTU3+POE3, PWM0).

### Phase III: Robustness, Faults, Stress & Recovery (Blocks 1 to 5)
- **Block 1 (Fault Diagnostics & Exceptions)**: Handled BusFault, UsageFault, and HardFault traps, dumping stacked CPU register frames (R0-R3, R12, LR, PC, xPSR) to UART.
- **Block 2 (Memory Protection Unit - MPU)**: Configured background and privileged regions to isolate privileged kernel space from unprivileged user tasks.
- **Block 3 (Concurrent Multi-Master Stress - DEMO_ONLY)**: Simulated software benchmark loops executing concurrent CPU math, DMA buffer descriptors, and serial communication (demonstrates driver task cooperation under software scheduling without full physical crossbar arbitration modeling).
- **Block 4 (Protocol Malformed Fuzzing - DEMO_ONLY)**: Ingested illustrative malformed diagnostic commands (truncated CAN frames, oversized Ethernet payloads, malformed USB descriptors) to demonstrate software containment paths.
- **Block 5 (Power-Loss Recovery - DEMO_ONLY)**: Demonstrated illustrative non-volatile flash abort simulation, dual-bank boot swap flags, and power-cut journal recovery routines.

### Phase IV: Silicon Truth, Declarative Matrix, Negative Controls & Timing
- **Part 1 (Silicon Truth & Errata Alignment)**:
  - Aligned ATSAME70 to GMAC 10/100 (Fast Ethernet) and clarified dual-bank swap as a software bootloader convention in EEFC/GPNVM.
  - Clarified K64FN1M0 as 4 KB FlexRAM Programming Acceleration RAM with software wear-leveling journal (no dedicated FlexNVM array).
  - Clarified K66FN2M0 as having 3 DSPI modules and 256 KB SRAM without native QuadSPI (QSPI/XIP) in silicon.
  - Aligned Bosch CAN error codes to `PSR.LEC=0x03 (AckError)` / `LEC=0x06 (CRCError)`.
- **Part 2 (Declarative Capability Matrix & Evidence Pack)**:
  - Created `CAPABILITY_MATRIX.md` with 4-Layer validation hierarchy and granular statuses (`VERIFIED_HW_EMULATED`, `FIRMWARE_ONLY`, `DEMO_ONLY`, `NOT_IN_SILICON`).
  - Automated structured JSON evidence generation (`build/test_evidence_report.json`).
- **Part 3 (Negative Controls Credibility Gate)**:
  - Built `verify_negative_controls.py` evaluating 4 negative control oracles (NC-1: ATSAME70 plane rejection, NC-2: K64F USB truncated packet STALL, NC-3: STR710 CAN AckError latching, NC-4: RX66N corrupted swap abort).
  - Confirmed absence of false passes across all 4 controls.
- **Part 4 (Virtual Time Determinism & Snapshot Resilience)**:
  - Built `verify_quantum_and_snapshots.py` sweeping Renode time quanta (`0.0001s`, `0.001s`, `0.01s`) on STR710, validating active instruction progress without fallback (`delta_inst > 0` via `sysbus.cpu ExecutedInstructions`, executing 300,000+ to 600,000+ instructions per quantum).
  - Implemented Renode SaveState/Restore checkpointing on STR710 with verified register banks (PC/SP), instruction count, non-zero RAM canary (`0xDEADBEEF` at `0x20008000` outside all mode stacks), explicit Clear verification, and normal execution continuation post-restore (`inst_resumed > inst_after`).
  - Verified QEMU `-icount shift=auto,align=off` instruction-counting virtual clock determinism across repeated runs with zero FAIL tolerance, explicit subsystem coverage (PWM0, AFEC0, GMAC, Power-Loss, DACC), and 100% exact 57-event manifest matching (57 vs 57 verified milestones).

### Phase V: Authentic Hardware Peripheral Models (Closing Emulation Stubs)
- **Slice 1 (NXP Kinetis eDMA Engine)**:
  - Implemented native `kinetis_edma.c` QOM C model with 16 channels and Transfer Control Descriptors (TCDs).
  - Executed autonomous physical memory transfers via `address_space_read` and `address_space_write` over `&address_space_memory`, with ATTR transfer sizing (8/16/32-bit), per-transfer SOFF/DOFF step progression, major loop final adjustment (SLAST/DLASTSGA), bus fault detection, and sub-word MMIO register packing.
  - Updated FRDM-K64F and FRDM-K66F firmwares to configure 32-bit TCDs, trigger transfers via `SSRT`, wait on bounded `DONE` loops, and assert `DMA_INT` interrupt flags.
- **Slice 2 (Microchip ATSAME70 AFEC0 & XDMAC Controllers)**:
  - Implemented native `sam_xdmac.c` QOM C model with 24 channels, memory-to-memory block transfers, and peripheral-triggered microblock transfers via physical address space.
  - Implemented native `sam_afec.c` QOM C model with 12-bit SAR ADC, software conversion triggers, `LCDR` (Last Converted Data) read side-effect (clearing `DRDY`), and named GPIO `"dma-req"` output line (PERID 35).
  - Wired AFEC0 and XDMAC into `atsame70_soc.c` with NVIC IRQs 29 and 34, connecting `afec0` `"dma-req"` directly to `xdmac` `"request"` line 35.
  - Updated `demos/atsame70q21b_demo/src/main.c` to perform real MMIO transactions against XDMAC (Channel 0 word transfer with `BIS` verification) and AFEC0 (PGA gain, software trigger, `DRDY` assertion and side-effect clearing).
- **Slice 3 (Renesas RX66N DMACA Controller)**:
  - Implemented native `rx_dmaca.c` QOM C model (`TYPE_RX_DMACA`) with 8 independent DMA channels and module master enable (`DMAST`).
  - Modeled authentic Renesas RX DMACA register map: `DMSAR` (0x00), `DMDAR` (0x04), `DMCRA` (0x08), `DMCRB` (0x0C), `DMTMD` (0x10), `DMINT` (0x13), `DMAMD` (0x14), `DMOFR` (0x18), `DMCNT` (0x1C), `DMREQ` (0x1D), and `DMSTS` (0x1E), along with complete `VMState` serialization.
  - Executed autonomous physical memory transfers via `address_space_read` and `address_space_write` over `&address_space_memory`, with configurable transfer size (8/16/32-bit via `DMTMD.SZ`), source/destination address indexing (increment/decrement/fixed via `DMAMD.SM`/`DM`), transfer count decrement, auto-clear on completion (`DTE`/`SWREQ`), status latching (`DMSTS.DTIF`), and ICU interrupt signal assertion.
  - Integrated into `rx66n.c` at base address `0x00082000` with 8 channel interrupts mapped to ICU IRQs 198..205.
  - Updated `demos/rx66n_blinky/src/main.c` to configure Channel 0 for a 64-byte block transfer (16x 32-bit words), trigger via software request (`DMREQ.SWREQ`), wait on transfer completion flag (`DMSTS.DTIF`), verify destination RAM integrity, and acknowledge transfer completion.
- **Slice 4 (STMicroelectronics STR710 BSPI 10-Word Hardware FIFOs)**:
  - Upgraded STR710 APB1 BSPI0 model in `str71x_soc.c` with authentic 10-word transmit and receive FIFO hardware queues (`uint16_t bspi0_rx_fifo[10]`, `bspi0_tx_fifo[10]`).
  - Implemented hardware control and status registers `BSPI0_CSR1` (0x08), `BSPI0_CSR2` (0x0C), and `BSPI0_CLK` (0x10), dynamically managing `TFF` (Transmit FIFO Full, bit 3), `RFF` (Receive FIFO Full, bit 2), `RFNE` (Receive FIFO Not Empty, bit 4), and `TFNE` (Transmit FIFO Not Empty, bit 1).
  - Modeled circular pointer mechanics with automated empty resets and multi-byte JEDEC SPI flash ID sequencing (`0xEF4018`).
  - Updated `demos/str710_demo/src/main.c` (`test_fifos()`) to execute an authentic 10-word hardware burst against `BSPI0_TxR`, assert `BSPI0_CSR2` flags (`RFF` and `RFNE`), pop all 10 words sequentially from `BSPI0_RxR` with value matching, and assert that the FIFO is empty (`RFNE == 0`).

---

## 3. Master Testbench Validation Summary

Executing the master qualification runner (`python3 verify_all_ecosystem_peripherals.py`):

```text
======================================================================
      MCU SIMULATION ECOSYSTEM - MASTER PERIPHERAL AUDIT
      Emulators: QEMU 11.1.3 & Renode v1.17.0
======================================================================

📊 MASTER PERIPHERAL VALIDATION SUMMARY:
 - NXP FRDM-K64F (MK64FN1M0)               : PASSED (100% in 17.19s)
 - NXP FRDM-K66F (MK66FN2M0)               : PASSED (100% in 17.19s)
 - Microchip ATSAME70Q21B (SAM E70)        : PASSED (100% in 13.82s)
 - Renesas Target Board RX66N (R5F566ND)   : PASSED (100% in 13.79s)
 - STMicroelectronics STR710RZ (STR710FZ2) : PASSED (100% in 11.88s)

🔒 NEGATIVE CONTROLS VALIDATION SUMMARY:
 - NC-1 (ATSAME70 Dual-Bank Corrupted Rejection)          : PASSED
 - NC-2 (NXP K64F Malformed Packet & Input Containment)   : PASSED
 - NC-3 (ST STR710 C_CAN AckError & Safe Table Rollback)  : PASSED
 - NC-4 (Renesas RX66N Boundary Check & Swap Abort)       : PASSED

⏱️ VIRTUAL TIME & SNAPSHOT RESILIENCE SUMMARY:
 - renode_quantum_str710 (0.0001s, 0.001s, 0.01s)        : PASSED
 - renode_snapshot_restore (Save/Load/Canary/Resume)      : PASSED
 - qemu_icount_determinism (Repeated Runs 57==57)         : PASSED

📁 Structured Evidence Pack Generated: build/test_evidence_report.json
🎉 COMPLETE HARDENING VALIDATION PASSED: POSITIVE TESTS, NEGATIVE CONTROLS & VIRTUAL TIME SWEEPS (100% PASS)!
```

---

## 4. Key Files & Artifact Reference

| File | Purpose |
| :--- | :--- |
| `CAPABILITY_MATRIX.md` | Canonical feature capability matrix with 4 validation layers and silicon errata notes. |
| `WALKTHROUGH.md` | Complete narrative walkthrough of all phases, architecture decisions, and peer audit findings. |
| `verify_all_ecosystem_peripherals.py` | Master testbench runner validating all positive tests, negative controls, and timing sweeps. |
| `verify_negative_controls.py` | Negative controls test suite validating fault rejection and fail-safe oracles. |
| `verify_quantum_and_snapshots.py` | Virtual time quantum sensitivity sweeps and Renode VM serialization test suite. |
| `build/test_evidence_report.json` | Structured JSON evidence pack containing complete execution metrics and results. |
