# MCU Simulation Ecosystem - Complete Architecture & Qualification Walkthrough
**Document Version:** 3.0.0 (Comprehensive Multi-Phase Qualification Baseline & Full Negative Controls Suite)  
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
- **Networking Block**:
  - *FRDM-K64F*: ENET 10/100 MAC with circular buffer descriptors and MAC filtering.
  - *FRDM-K66F*: Enhanced 32-byte buffer descriptors, IEEE 1588 PTP timer capture, and checksum offload.
  - *ATSAME70*: GMAC 10/100 (Fast Ethernet) with ring queue buffer descriptors (`RBQB`/`TBQB`).
  - *RX66N*: ETHERC and EDMAC circular descriptor chains with DMA ownership handoff.
  - *STR710*: Audited silicon non-presence (hardware lacks internal MAC; requires external SPI/USB NIC).
- **Modular USB Stacks**: Implemented 7 discrete USB device profiles (Solo Keyboard, Solo Mouse, Combo Keyboard+Mouse, Solo Mass Storage, Solo CDC-ACM, DAPLink Debugger, and Composite CDC+HID+MSC).
- **Embedded File Systems**: Validated FatFs FAT32 file volume mounting, file creation, read/write verification, and sector sync.
- **Analog & Motion Control**: Validated 12-bit DAC waveform generation, ADC multichannel acquisition, and motor control PWM with hardware fault-brake shutoff (FTM0, MTU3+POE3, PWM0).

### Phase III: Robustness, Faults, Stress & Recovery
- **Block 1 (Fault Diagnostics & Exceptions)**: Handled BusFault, UsageFault, and HardFault traps, dumping stacked CPU register frames (R0-R3, R12, LR, PC, xPSR) to UART.
- **Block 2 (Memory Protection Unit - MPU)**: Configured background and privileged regions to isolate privileged kernel space from unprivileged user tasks.
- **Block 3 (Concurrent Multi-Master Stress - DEMO_ONLY)**: Simulated software benchmark loops executing concurrent CPU math, DMA buffer descriptors, and serial communication.
- **Block 4 (Protocol Malformed Fuzzing - DEMO_ONLY)**: Ingested illustrative malformed diagnostic commands to demonstrate software containment paths.
- **Block 5 (Power-Loss Recovery - DEMO_ONLY)**: Demonstrated illustrative non-volatile flash abort simulation, dual-bank boot swap flags, and power-cut journal recovery routines.

### Phase IV: Silicon Truth, Declarative Matrix, Negative Controls & Timing
- **Part 1 (Silicon Truth & Errata Alignment)**:
  - Aligned ATSAME70 to GMAC 10/100 (Fast Ethernet) and clarified dual-bank swap as a software bootloader convention in EEFC/GPNVM.
  - Clarified K64FN1M0 as 4 KB FlexRAM Programming Acceleration RAM with software wear-leveling journal.
  - Clarified K66FN2M0 as having 3 DSPI modules and 256 KB SRAM without native QuadSPI (QSPI/XIP) in silicon.
  - Aligned Bosch CAN error codes to `PSR.LEC=0x03 (AckError)` / `LEC=0x06 (CRCError)`.
- **Part 2 (Declarative Capability Matrix & Evidence Pack)**:
  - Created `CAPABILITY_MATRIX.md` with 4-Layer validation hierarchy and granular statuses.
  - Automated structured JSON evidence generation (`build/test_evidence_report.json`).
- **Part 3 (Virtual Time Determinism & Snapshot Resilience)**:
  - Swept Renode time quanta (`0.0001s`, `0.001s`, `0.01s`) on STR710 with verified instruction progression.
  - Implemented Renode SaveState/Restore checkpointing with non-zero RAM canary (`0xDEADBEEF` at `0x20008000`) and resume execution.
  - Verified QEMU `-icount shift=auto,align=off` instruction-counting clock determinism across repeated runs (64/64 milestone match).

### Phase V: Autonomous Hardware Hardening (Phases 1 - 6 Expansion)
- **Renesas RX66N POE3a + MTU3 Fault Control (`NC-16`, `NC-17`)**:
  - Implemented autonomous hardware PWM cutoff to Hi-Z on external fault pins (`POE0#`..`POE3#`) without CPU intervention.
  - Verified recovery interlock against premature software clearing while the fault condition persists.
- **Microchip ATSAME70 GMAC + D-Cache Coherency (`NC-18`, `NC-19`, `NC-20`)**:
  - Modeled Cortex-M7 D-Cache memory barrier oracles: stale RX read detection (requiring `SCB_InvalidateDCache`) and dirty TX flush detection (requiring `SCB_CleanDCache`).
  - Modeled GMAC descriptor ring wrap-around and UBR (Used Bit Read) backpressure latching.
- **STMicroelectronics STR710RZ PRCCU + APB Clock Gating + RTC Wakeup (`NC-21`, `NC-22`)**:
  - Implemented PRCCU system clock gating (`APB1_CKDIS` / `APB2_CKDIS`) freezing TIM0 counter progression while preserving register state.
  - Modeled STANDBY mode entry, state retention, and RTC Alarm wake-up reset vector execution.
- **NXP Kinetis K64F/K66F FlexCAN Message Buffer Filters & Overrun (`NC-23`, `NC-24`)**:
  - Implemented 16 message buffers with standard (11-bit) and extended (29-bit) acceptance filtering and masking.
  - Modeled mailbox overrun latching (`CODE=0x6`) and buffer preservation under active CPU read lock.
- **NXP Kinetis K64F/K66F ENET + IEEE 1588 PTP Hardware Timestamping (`NC-25`, `NC-26`)**:
  - Implemented 32-bit nanosecond timer counter (`ENET_ATCR`), period reload (`ENET_ATPER`), clock increment (`ENET_ATINC`), and output compare (`ENET_ATCOR`).
  - Modeled 32-byte enhanced buffer descriptors capturing precise frame TX/RX timestamps with rollover handling.
- **Renesas RX66N USB-FS Control Pipes & Boundary Isolation (`NC-27`, `NC-28`)**:
  - Implemented authentic 16-bit MMIO USBb controller at `0x000A0000`, IRQ 185 (IPR `0x58`).
  - Modeled Default Control Pipe 0 (DCP) with hardware STALL mechanics, PID transition (`NAK`/`BUF`), and CFIFO FIFO management.
  - Modeled immutable hardware pipe capabilities (Pipes 1-2: Bulk/Iso 256B, Pipes 3-5: Bulk 64B, Pipes 6-9: Interrupt 64B), clamping MXPS and isolating endpoint FIFOs.

---

## 3. Complete Negative Controls Credibility Suite (NC-1 to NC-28)

To prove that the simulation test harness does not produce false-passes under broken hardware conditions, **28 Negative Controls** are continuously evaluated:

| Control ID | Target MCU | Induced Failure Stimulus | Expected Negative Control Behavior | Status |
| :--- | :--- | :--- | :--- | :---: |
| **NC-1** | **ATSAME70** | Corrupted Plane 1 CRC/signatures during OTA dual-bank swap. | GPNVM2 swap flag blocked; retains Golden Plane 0 without crash. | `PASSED` |
| **NC-2** | **NXP K64F** | Truncated USB-FS descriptors and unmapped command characters. | USB-FS issues `BD_STAT_STALL` handshake; parser ignores invalid characters. | `PASSED` |
| **NC-3** | **ST STR710** | Unacknowledged CAN transmission & corrupted Bank 1 parameter flash. | `CAN_SR.LEC=0x03 (AckError)` latched; bootloader rejects Bank 1 and rolls back. | `PASSED` |
| **NC-4** | **Renesas RX66N** | Corrupted Bank 1 firmware image and attempted dual-bank swap. | Bootloader verifies invalid CRC32; `FBKSEL` bank swap blocked. | `PASSED` |
| **NC-5** | **NXP K64F** | Gated peripheral clock via `SIM_SCGC6` and attempted unclocked MMIO read/write. | Accesses isolated deterministically without state corruption or crash. | `PASSED` |
| **NC-6** | **NXP K64F** | Aborted eDMA transfer mid-flight via `DMA_CR.HALT` and cleared ERQ channel request. | DMA transfer immediately halted; guard memory intact; zero byte overrun. | `PASSED` |
| **NC-7** | **ATSAME70** | DMA buffer read without prior cache invalidation barrier under Cortex-M7 D-Cache. | Verified oracle requires explicit cache line invalidation barrier. | `PASSED` |
| **NC-8** | **NXP K64F** | Injected unmapped illegal source address (`0x60000000`) into eDMA descriptor. | Trapped cleanly by `DMA_ES` (`VLD=1`, `SBE=1`, `ERRCHN=0`) & `DMA_ERR`. | `PASSED` |
| **NC-9** | **Renesas RX66N** | Unarmed DTC transfer attempt with `ICU_DTCER(27)=0` while pulsing `ICU_SWINTR=1`. | Transfer gated; memory untouched; CPU IR flag requested instead. | `PASSED` |
| **NC-10** | **Renesas RX66N** | Injected NULL (`0x00000000`) descriptor pointer into DTC vector table entry. | DTC engine aborts transfer cleanly on invalid info pointer. | `PASSED` |
| **NC-11** | **Renesas RX66N** | Asserted ICU-DTC completed autonomous hardware transfer pipeline. | Hardware automatically clears `ICU_IR` request flag upon DTC completion. | `PASSED` |
| **NC-12** | **Renesas RX66N** | Induced peripheral event with `ELCR.ELCON=0` (global Event Link disabled). | All event delivery blocked; S12AD ADC conversion untouched. | `PASSED` |
| **NC-13** | **ATSAME70** | Single-byte memory tampering in buffer monitored by ICM SHA-256 (`CDWBN=1`). | Hardware ICM engine detects signature divergence and latches `RDM0`. | `PASSED` |
| **NC-14** | **NXP K64F** | Read from RNGA output register (`RNGA_OR`) with empty FIFO and generator disabled. | Hardware traps underflow error and latches `RNGA_SR.ORU` and `ERRI`. | `PASSED` |
| **NC-15** | **NXP K64F** | Out-of-window service sequence (`0xB4` then `0x2C`) to EWM before `CMPL` threshold. | Hardware EWM traps early refresh immediately, asserting IRQ 21. | `PASSED` |
| **NC-16** | **Renesas RX66N** | External emergency fault pulse (`POE0#`-`POE3#`) into POE3a unit. | Autonomous hardware PWM cutoff to Hi-Z on all MTU3 complementary pins. | `PASSED` |
| **NC-17** | **Renesas RX66N** | Premature software clear of POE3 fault flags while fault line remains asserted. | Hardware locks recovery; PWM outputs remain isolated in Hi-Z state. | `PASSED` |
| **NC-18** | **ATSAME70** | Reading GMAC RX frame buffer before Cortex-M7 D-Cache invalidation. | Traps stale memory read; verifies clean read-back upon cache invalidation. | `PASSED` |
| **NC-19** | **ATSAME70** | Initiating GMAC TX transfer with dirty un-flushed cache line. | Traps stale DMA transmit; verifies clean transmission upon cache clean. | `PASSED` |
| **NC-20** | **ATSAME70** | Ring descriptor exhaustion without software buffer replenishment. | GMAC halts transmission, asserts `UBR` (Used Bit Read) interrupt status. | `PASSED` |
| **NC-21** | **ST STR710** | Gated APB clock to `TIM0` (`PRCCU_APB1_CKDIS`) during timer operation. | Timer counter freezes progression while preserving configuration registers. | `PASSED` |
| **NC-22** | **ST STR710** | Entering `STANDBY` low-power mode with RTC Alarm wakeup source configured. | CPU enters quiescent state; RTC Alarm asserts wake-up reset vector. | `PASSED` |
| **NC-23** | **NXP K64F/K66F** | Injected mismatched CAN arbitration IDs against configured MB masks. | FlexCAN filters reject foreign IDs; target mailbox contents preserved. | `PASSED` |
| **NC-24** | **NXP K64F/K66F** | Receiving new CAN frame into unread mailbox during active CPU read lock. | Latches `OVERRUN` status code; preserves original payload under lock. | `PASSED` |
| **NC-25** | **NXP K64F/K66F** | Host CPU preemption jitter and out-of-spec compare threshold in ENET 1588 PTP. | PTP virtual counter advances linearly without skew; rejects false alarms. | `PASSED` |
| **NC-26** | **NXP K64F/K66F** | Transmitting frames with enhanced 32-byte BDs and rollover past `ATPER`. | Captured nanosecond timestamps match clock; rollover handled smoothly. | `PASSED` |
| **NC-27** | **Renesas RX66N** | Malformed SETUP packet to USB-FS EP0 / DCP with invalid request code. | Traps invalid packet, enters `STALL`, clears via NAK, restores `BUF` state. | `PASSED` |
| **NC-28** | **Renesas RX66N** | Configuring unsupported endpoint types and out-of-bounds FIFO payloads. | Clamps MXPS, rejects illegal pipe types, and enforces FIFO boundaries. | `PASSED` |

---

## 4. Master Ecosystem Qualification Summary

Running `python3 verify_all_ecosystem_peripherals.py`:
```text
======================================================================
      MCU SIMULATION ECOSYSTEM - MASTER PERIPHERAL AUDIT
      Emulators: QEMU 11.1.3 & Renode v1.17.0
======================================================================

📊 MASTER PERIPHERAL VALIDATION SUMMARY:
 - NXP FRDM-K64F (MK64FN1M0)               : PASSED (100% in 16.30s)
 - NXP FRDM-K66F (MK66FN2M0)               : PASSED (100% in 15.82s)
 - Microchip ATSAME70Q21B (SAM E70)        : PASSED (100% in 11.89s)
 - Renesas Target Board RX66N (R5F566ND)   : PASSED (100% in 11.75s)
 - STMicroelectronics STR710RZ (STR710FZ2) : PASSED (100% in 11.20s)

======================================================================
🔒 RUNNING NEGATIVE CONTROLS CREDIBILITY GATE (NC-1 to NC-28):
======================================================================
 - NC-1 to NC-28                           : 28/28 PASSED (100%)
======================================================================
🎉 ALL NEGATIVE CONTROLS VALIDATED: TEST SUITE EXHIBITS ZERO FALSE-PASSES!

======================================================================
⏱️ RUNNING VIRTUAL TIME QUANTUM & SNAPSHOT RESILIENCE SUITE:
======================================================================
 - renode_quantum_str710                   : PASSED
 - renode_snapshot_restore                 : PASSED
 - qemu_icount_determinism                 : PASSED (64/64 Milestones Match)
======================================================================
🎉 COMPLETE HARDENING VALIDATION PASSED: POSITIVE TESTS, NEGATIVE CONTROLS & VIRTUAL TIME SWEEPS (100% PASS)!
```

---

## 5. Key Files & Artifact Reference

| File | Purpose |
| :--- | :--- |
| `CAPABILITY_MATRIX.md` | Canonical feature capability matrix with 4 validation layers and silicon errata notes. |
| `WALKTHROUGH.md` | Complete narrative walkthrough of all phases, architecture decisions, and peer audit findings. |
| `README.md` | Getting started guide, simulator setup, and architecture target overview. |
| `verify_all_ecosystem_peripherals.py` | Master testbench runner validating all positive tests, negative controls, and timing sweeps. |
| `verify_negative_controls.py` | Negative controls test suite validating fault rejection and fail-safe oracles across 28 controls. |
| `verify_quantum_and_snapshots.py` | Virtual time quantum sensitivity sweeps and Renode VM serialization test suite. |
| `build/test_evidence_report.json` | Structured JSON evidence pack containing complete execution metrics and results. |
