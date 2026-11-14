# MCU Simulation Ecosystem - Declarative Capability & Evidence Matrix
**Document Version:** 1.1.0 (Phase IV Qualification Baseline)  
**Date:** October 2026  
**Author:** Francisco Betancourt  
**Peer Reviewers & Audits:** OpenAI Codex CLI, Samantha (ChatGPT Plus), Gemini Peer  
**Qualification Scope:** Tool Validation Baseline for SIL/vHIL Regression Testing  
> [!NOTE]
> This matrix provides a structured qualification evidence baseline for software testing environments. It does not constitute an accredited or certified safety qualification under ISO 26262 Part 8 or DO-330 (which requires an approved Tool Safety Manual, formal Tool Impact / Tool Error Detection assessment, and physical HIL correlation).

---

## 1. Validation Layers & Evidence Hierarchy

To eliminate ambiguity between virtual emulation artifacts, software driver logic, and physical silicon behavior, every test result and feature claim in this ecosystem is evaluated across four distinct validation layers:

| Layer | Validation Focus | Test Vehicle | Scope & Limitations |
| :--- | :--- | :--- | :--- |
| **Layer 1: Firmware Logic** | State machines, parsers, journals, ring buffers, math algorithms, CRC/ECC routines. | QEMU TCG & Renode Translation Engine | Validates C/Assembly state machines and algorithmic logic under functional instruction execution. Does not prove hardware peripheral bus transactions when peripheral controllers are not instantiated in the emulator SoC. |
| **Layer 2: Peripheral Contract** | MMIO register semantics, W1C bit clearing, DMA descriptor handoffs, interrupt latching to NVIC/EIC/ICU. | QEMU C Models (`hw/`) & Renode PythonPeripherals | Proves that the peripheral driver conforms to the register interface, status bits, and interrupt generation expected by software in the emulator. |
| **Layer 3: System Integration** | Concurrent bus mastering, cross-peripheral interactions, descriptor exhaustion, external loopbacks. | Virtual Bus Matrix (AHB/AXI/Crossbar/APB) | Demonstrates interaction between firmware, DMA controllers, and communication pipelines under deterministic virtual time. |
| **Layer 4: Physical Characterization** | Analog slew rates, bus arbitration latency, D-cache line eviction stalls, power rail hold-up capacitors. | Physical Silicon / HIL Bench (J-Link, RTT) | **Requires physical hardware**. Virtual emulators with unified host memory and discrete instruction quanta cannot substitute for electrical characterization. |

---

## 2. Target Microcontroller Silicon Specifications & Errata

| MCU Target | Silicon Part Number | Core & Frequency | On-Chip Flash | On-Chip SRAM | Key Silicon Distinctions & Constraints |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **NXP FRDM-K64F** | `MK64FN1M0VLL12` | Cortex-M4F @ 120 MHz | 1024 KB P-Flash | 256 KB SRAM | **No dedicated FlexNVM hardware array** (present only on `FX` devices). Uses 4 KB FlexRAM as Programming Acceleration RAM with software wear-leveling journal for EEPROM emulation. |
| **NXP FRDM-K66F** | `MK66FN2M0VMD18` | Cortex-M4F @ 180 MHz | 2048 KB Dual-Bank | 256 KB SRAM | Features 3 DSPI modules (SPI0, SPI1, SPI2) and 256 KB SRAM (192 KB SRAM_L/U + 64 KB TCM). **No native QuadSPI (QSPI/XIP) hardware peripheral block in silicon** (present in K68/K8x or i.MX RT). High-Speed USB 480 Mbps with on-chip UTMI transceiver. |
| **Microchip ATSAME70** | `ATSAME70Q21B` | Cortex-M7 @ 300 MHz | 2048 KB Dual-Bank | 384 KB SRAM | **10/100 Mbps Fast Ethernet** (MII/RMII). The GMAC block does not support Gigabit Ethernet. GPNVM bits 5:2 are free; GPNVM bit 1 is Flash/ROM boot selection. **Dual-plane bank swap is managed via software bootloader logic in EEFC/Flash, not a dedicated hardware auto-swap register.** |
| **Renesas Target Board** | `R5F566NNHDFP` / `R5F566NDDFP` | RXv3 CISC @ 120 MHz | 1024/512 KB Dual-Bank | 640 KB SRAM | Includes 32 KB dedicated Data Flash with Background Operation (BGO) and dual-bank swap via `FBKSEL`. In QEMU, core execution is provided by an adapted `TYPE_RX62N_CPU` core wrapper for functional instruction execution. |
| **STMicroelectronics** | `STR710FZ2T6` | ARM7TDMI @ 66 MHz | 272 KB Flash | 64 KB SRAM | Embedded Interrupt Controller (EIC), Bosch C_CAN, BSPI, APB1/APB2 bridges. In QEMU, the SoC model instantiates an `arm926` core type as an execution placeholder mapped to the STR710 memory map. **No Ethernet MAC, No Hardware MPU, No DAC, No Hardware CRC, No Central DMA Controller** (relies on BSPI/UART peripheral FIFOs). |
| **Microchip SAM D20** | `ATSAMD20E18A` | Cortex-M0+ @ 48 MHz | 256 KB Flash | 32 KB SRAM | Silicon Truth: DSU DID `0x10001400`, GCLK v1, NVMCTRL v1 with CMDEX key protection, TC0..TC5 (COUNT8/16/32 with mandatory `READREQ` synchronization), single-IRQ SERCOM. **No USB controller, No DMAC in physical die.** |
| **Microchip SAM D51** | `ATSAMD51P19A` | Cortex-M4F @ 120 MHz | 512 KB Flash | 192 KB SRAM | Silicon Truth: DSU DID `0x60060005`, GCLK v2, MCLK, NVMCTRL v2, 32-Channel DMAC with SRAM linked descriptors, SERCOM0..7 (SPI/I2C/USART with 4 discrete IRQs), Dual ADC0/1 with hardware accumulation, EVSYS v2, USB Full-Speed device, TC0..7 (v2 MPWM) and TCC0..4 (v2 6-channel Dual-Slope with WEXCTRL dead-time). |
| **Microchip PIC32CX-SG** | `PIC32CX1025SG41128T-I/Z2X` | Cortex-M4F @ 120 MHz | 1024 KB Dual-Panel | 256 KB ECC SRAM | Silicon Truth: DSU DID `0x61870005` (Rev B1), GCLK v2, MCLK, NVMCTRL v2, 32-Channel DMAC with linked descriptors, SERCOM0..7 (SERCOM3 UART console @ 0x41014000 with 4 discrete IRQs: 58..61), Dual ADC0/1 with hardware accumulation, Dual 12-bit DAC, EVSYS v2, USB Full-Speed, TC0..3 & TCC0..2, TRNG, and 16MB QSPI AHB XIP window at `0x04000000` with unenabled access rejection. |

---

## 3. Granular Feature Capability Matrix

### Classification Statuses
- `VERIFIED_HW_EMULATED`: Core controller state machine and transfer execution emulated in C (QEMU or Renode) and verified by driver transactions against observable register state/RAM. Specific tested operational modes are documented per peripheral.
- `FIRMWARE_ONLY`: Software driver logic, protocol state machines, and algorithmic calculations verified in firmware; peripheral controller is either uninstantiated or uses a memory-mapped stub in the emulator.
- `DEMO_ONLY`: Feature demonstrated via illustrative diagnostic prints without an active emulator hardware peripheral model.
- `NOT_IN_SILICON`: Physical MCU die does not contain this peripheral block. Explicitly audited and skipped in the test harness.
- `HIL_REQUIRED`: Physical timing, analog slew rates, and electrical margins require physical testbench characterization.

| Feature / Peripheral Module | NXP FRDM-K64F (`MK64FN1M0`) | NXP FRDM-K66F (`MK66FN2M0`) | Microchip ATSAME70 (`ATSAME70Q21B`) | Renesas RX66N (`R5F566ND/NN`) | ST STR710RZ (`STR710FZ2`) | Microchip SAM D20 (`ATSAMD20E18A`) | Microchip SAM D51 (`ATSAMD51P19A`) | Microchip PIC32CX-SG (`PIC32CX1025SG`) |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **1. GPIO & Pin Routing** | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` (PORT A) | `VERIFIED_HW_EMULATED` (PORT A-D) | `VERIFIED_HW_EMULATED` (PORT A-D) |
| **2. Timers & PWM Generation** | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` (TC0..5 v1) | `VERIFIED_HW_EMULATED` (TC0..7 v2 + TCC0..4 6-CH) | `VERIFIED_HW_EMULATED` (TC0..3 + TCC0..2 6-CH) |
| **3. Serial UART / USART / SCI** | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` (SERCOM0 UART) | `VERIFIED_HW_EMULATED` (SERCOM0..7 USART) | `VERIFIED_HW_EMULATED` (SERCOM0..7 USART) |
| **4. High-Speed SPI / BSPI** | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` (SERCOM1 SPI Master) | `VERIFIED_HW_EMULATED` (SERCOM0 SPI Master) | `VERIFIED_HW_EMULATED` (SERCOM0 SPI Master) |
| **5. I2C Bus & Sensor Telemetry** | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` (SERCOM1 I2C Master) | `VERIFIED_HW_EMULATED` (SERCOM I2C Master) | `VERIFIED_HW_EMULATED` (SERCOM I2C Master) |
| **6. CAN Bus (FlexCAN/M_CAN/C_CAN)**| `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `NOT_IN_SILICON` | `NOT_IN_SILICON` (CAN on D51G/J/P only) | `VERIFIED_HW_EMULATED` (MCAN0/1) |
| **7. LIN Bus Framing** | `FIRMWARE_ONLY` | `FIRMWARE_ONLY` | `FIRMWARE_ONLY` | `FIRMWARE_ONLY` | `FIRMWARE_ONLY` | `FIRMWARE_ONLY` | `FIRMWARE_ONLY` | `FIRMWARE_ONLY` |
| **8. RS-485 Half-Duplex Handshake** | `FIRMWARE_ONLY` | `FIRMWARE_ONLY` | `FIRMWARE_ONLY` | `FIRMWARE_ONLY` | `FIRMWARE_ONLY` | `FIRMWARE_ONLY` | `FIRMWARE_ONLY` | `FIRMWARE_ONLY` |
| **9. USB Controller (FS/HS OTG)** | `FIRMWARE_ONLY` (Stack/Stub)| `FIRMWARE_ONLY` (Stack/Stub)| `FIRMWARE_ONLY` (Stack/Stub)| `VERIFIED_HW_EMULATED` (USB0 / USBb)| `FIRMWARE_ONLY` (Stack/Stub)| `NOT_IN_SILICON` (D20 No USB) | `VERIFIED_HW_EMULATED` (USB FS Device) | `VERIFIED_HW_EMULATED` (USB FS Device) |
| **10. FatFs Storage Stack** | `FIRMWARE_ONLY` (RAM Disk) | `FIRMWARE_ONLY` (RAM Disk) | `DEMO_ONLY` (Diagnostic Banner) | `FIRMWARE_ONLY` (RAM Disk) | `FIRMWARE_ONLY` (RAM Disk) | `FIRMWARE_ONLY` (RAM Disk) | `FIRMWARE_ONLY` (RAM Disk) | `FIRMWARE_ONLY` (RAM Disk) |
| **11. QSPI Flash Interface** | `NOT_IN_SILICON` | `NOT_IN_SILICON` | `VERIFIED_HW_EMULATED` (QSPI Serial Memory + 16MB AHB XIP) | `DEMO_ONLY` (Diagnostic Banner) | `NOT_IN_SILICON` | `NOT_IN_SILICON` | `VERIFIED_HW_EMULATED` (QSPI Serial Memory + 16MB AHB XIP) | `VERIFIED_HW_EMULATED` (QSPI Serial Memory + 16MB AHB XIP) |
| **12. DMA Autonomous Transfer** | `VERIFIED_HW_EMULATED` (eDMA) | `VERIFIED_HW_EMULATED` (eDMA) | `VERIFIED_HW_EMULATED` (XDMAC)| `VERIFIED_HW_EMULATED` (DMACA + DTC) | `NOT_IN_SILICON` | `NOT_IN_SILICON` (D20 No DMA) | `VERIFIED_HW_EMULATED` (DMAC 32-CH Linked SRAM) | `VERIFIED_HW_EMULATED` (DMAC 32-CH Linked SRAM) |
| **13. Hardware FIFO Management** | `FIRMWARE_ONLY` (Queue Logic)| `FIRMWARE_ONLY` (Queue Logic)| `FIRMWARE_ONLY` (Queue Logic)| `FIRMWARE_ONLY` (Queue Logic)| `VERIFIED_HW_EMULATED` (BSPI0 FIFO)| `FIRMWARE_ONLY` (Queue Logic) | `FIRMWARE_ONLY` (Queue Logic) | `FIRMWARE_ONLY` (Queue Logic) |
| **14. Digital-to-Analog Converter** | `VERIFIED_HW_EMULATED` (12-bit)| `VERIFIED_HW_EMULATED` (12-bit)| `VERIFIED_HW_EMULATED` (Dual 12-bit DACC + FIFO + XDMAC) | `VERIFIED_HW_EMULATED` (12-bit)| `NOT_IN_SILICON` | `VERIFIED_HW_EMULATED` (10-bit DAC v1) | `VERIFIED_HW_EMULATED` (Dual 12-bit DAC v2) | `VERIFIED_HW_EMULATED` (Dual 12-bit DAC v2) |
| **15. Motor Control & Fault Brake** | `VERIFIED_HW_EMULATED` (FTM0) | `VERIFIED_HW_EMULATED` (FTM0) | `VERIFIED_HW_EMULATED` (PWM0) | `VERIFIED_HW_EMULATED` (MTU3+POE3+ELC)| `VERIFIED_HW_EMULATED` (TIM0) | `FIRMWARE_ONLY` | `VERIFIED_HW_EMULATED` (TCC0 WEXCTRL Dead-Time) | `VERIFIED_HW_EMULATED` (TCC0 WEXCTRL Dead-Time) |
| **16. Nested Vectored Interrupts** | `VERIFIED_HW_EMULATED` (NVIC) | `VERIFIED_HW_EMULATED` (NVIC) | `VERIFIED_HW_EMULATED` (NVIC) | `VERIFIED_HW_EMULATED` (ICU+ELC) | `VERIFIED_HW_EMULATED` (EIC+XTI) | `VERIFIED_HW_EMULATED` (NVIC 32 IRQ) | `VERIFIED_HW_EMULATED` (NVIC 137 IRQ) | `VERIFIED_HW_EMULATED` (NVIC 138 IRQ) |
| **17. Memory Protection Unit (MPU)** | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` (ARMv7E-M PMSAv7 MPU) | `VERIFIED_HW_EMULATED` (RXv3 MPU 8-Region) | `NOT_IN_SILICON` | `NOT_IN_SILICON` (M0+ No MPU) | `VERIFIED_HW_EMULATED` (ARMv7E-M MPU) | `VERIFIED_HW_EMULATED` (ARMv7E-M MPU) |
| **18. Analog-to-Digital Converter**| `VERIFIED_HW_EMULATED` (ADC0/1+PDB0)| `VERIFIED_HW_EMULATED` (Dual ADC+PDB)| `VERIFIED_HW_EMULATED` (AFEC0+XDMAC)| `VERIFIED_HW_EMULATED` (S12ADFA 12-bit)| `VERIFIED_HW_EMULATED` (4-CH 12-bit ADC)| `VERIFIED_HW_EMULATED` (12-bit ADC + 16x Accum + Window Mon)| `VERIFIED_HW_EMULATED` (Dual ADC0/1 + 16x Accum) | `VERIFIED_HW_EMULATED` (Dual ADC0/1 + 16x Accum) |
| **19. Watchdog Supervision** | `VERIFIED_HW_EMULATED` (WDOG) | `VERIFIED_HW_EMULATED` (EWM) | `VERIFIED_HW_EMULATED` (WDT) | `VERIFIED_HW_EMULATED` (IWDT) | `VERIFIED_HW_EMULATED` (WDG+PRCCU) | `VERIFIED_HW_EMULATED` (WDT v1 Window+EW) | `VERIFIED_HW_EMULATED` (WDT v2 Clear 0x0C + ALWAYSON) | `VERIFIED_HW_EMULATED` (WDT v2 Clear 0x0C + ALWAYSON) |
| **20. Hardware CRC & Cryptography** | `VERIFIED_HW_EMULATED` (CRC32+RNGA)| `VERIFIED_HW_EMULATED` (CRC32+RNGA)| `VERIFIED_HW_EMULATED` (AES-128+TRNG+ICM SHA-256)| `VERIFIED_HW_EMULATED` (CRC32)| `FIRMWARE_ONLY` (SW CRC32; No HW CRC) | `NOT_IN_SILICON` | `VERIFIED_HW_EMULATED` (TRNG 32-bit + DSU CRC32) | `VERIFIED_HW_EMULATED` (TRNG 32-bit + DSU CRC32) |
| **21. Power Management & RTC** | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` | `VERIFIED_HW_EMULATED` (32-bit RTC) | `VERIFIED_HW_EMULATED` (PM + RTC) | `VERIFIED_HW_EMULATED` (MCLK + RTC) | `VERIFIED_HW_EMULATED` (MCLK + RTC) |
| **22. Non-Volatile Flash & Boot Swap** | `VERIFIED_HW_EMULATED` (FTFE Dual-Bank Swap 0x46)| `VERIFIED_HW_EMULATED` (FTFE Dual-Bank Swap 0x46)| `VERIFIED_HW_EMULATED` (EEFC GPNVM Dual-Bank) | `VERIFIED_HW_EMULATED` (FACI Dual-Bank FBKMON) | `VERIFIED_HW_EMULATED` (BOOTCR Remap)| `VERIFIED_HW_EMULATED` (NVMCTRL v1 CMDEX) | `VERIFIED_HW_EMULATED` (NVMCTRL v2 512KB) | `VERIFIED_HW_EMULATED` (NVMCTRL v2 1024KB Dual-Panel) |
| **23. Ethernet MAC & Descriptors** | `VERIFIED_HW_EMULATED` (ENET+PTP)| `VERIFIED_HW_EMULATED` (ENET+PTP)| `VERIFIED_HW_EMULATED` (GMAC GEM)| `VERIFIED_HW_EMULATED` (EDMAC+ETHERC)| `NOT_IN_SILICON` | `NOT_IN_SILICON` | `NOT_IN_SILICON` | `VERIFIED_HW_EMULATED` (Cadence GEM GMAC 10/100) |
| **24. Multi-Master Stress Campaign** | `VERIFIED_HW_EMULATED` (AXBS Crossbar Switch)| `VERIFIED_HW_EMULATED` (AXBS Crossbar Switch)| `DEMO_ONLY` (Stress Loop)| `DEMO_ONLY` (Stress Loop)| `DEMO_ONLY` (Stress Loop)| `DEMO_ONLY` (Stress Loop) | `DEMO_ONLY` (Stress Loop) | `DEMO_ONLY` (Stress Loop) |
| **25. Protocol Malformed Fuzzing** | `DEMO_ONLY` (Illustrative Ingestion)| `DEMO_ONLY` (Illustrative Ingestion)| `DEMO_ONLY` (Illustrative Ingestion)| `DEMO_ONLY` (Illustrative Ingestion)| `DEMO_ONLY` (Illustrative Ingestion)| `DEMO_ONLY` (Illustrative Ingestion) | `DEMO_ONLY` (Illustrative Ingestion) | `DEMO_ONLY` (Illustrative Ingestion) |
| **26. Power-Loss Recovery Suite** | `DEMO_ONLY` (Illustrative Journal)| `DEMO_ONLY` (Illustrative Journal)| `DEMO_ONLY` (Illustrative Journal)| `DEMO_ONLY` (Illustrative Journal)| `DEMO_ONLY` (Illustrative Journal)| `DEMO_ONLY` (Illustrative Journal) | `DEMO_ONLY` (Illustrative Journal) | `DEMO_ONLY` (Illustrative Journal) |

---

## 4. Emulator Discrepancies & Tool Qualification Notes

1. **Host-Target Accidental Coherency:**
   - Both QEMU and Renode execute virtual target instructions in host user-space memory where CPU caches are coherent by default.
   - While drivers execute explicit `SCB_CleanInvalidateDCache` and `SCB_InvalidateDCache` commands, the emulation environment does not natively simulate dirty cache line overwrite bugs unless instrumented via Negative Controls.
2. **Instant Peripheral Completion:**
   - Simulated DMA transfers and Flash commands execute in zero or discrete virtual cycles. Timeouts, polling loops, and ISR latency must be tested using virtual clock steps and timer events.
3. **Silicon Errata Awareness:**
   - Real-world errata (e.g. ATSAME70 GMAC transmit buffer wrap errata, K64F FlexCAN wake-up glitch) are not modeled in baseline QEMU/Renode peripherals and require target-specific software workarounds.
4. **Dual-Simulator Target Partitioning:**
   - **QEMU 11.1.3**: Serves as the primary multi-peripheral and bus-master validation platform (modeling EDMAC, CAN, UART, Timers, MPU, ADC, and system peripherals).
   - **Renode v1.17.0**: Serves as the multi-node, clock-step, and state-snapshot validation platform (modeling SoC cores, memory maps, system clocking, interrupt controllers, and basic GPIO/UART/PWM peripherals). Peripherals not yet instantiated in specific `.repl` descriptions are evaluated in QEMU.

---

## 5. Negative Controls Credibility Suite

To prove that the test suite does not produce false-passes under broken conditions, the following Negative Controls are evaluated by `verify_negative_controls.py`:

| Control ID | Target MCU | Induced Failure Stimulus | Expected Negative Control Behavior | Status in Evaluated Suite |
| :--- | :--- | :--- | :--- | :---: |
| **NC-1** | **ATSAME70** | Injected corrupted Plane 1 CRC/signatures during OTA dual-bank swap. | GPNVM2 swap flag is blocked; system aborts swap and retains Golden Plane 0 without crash. | `PASSED (No False-Passes Observed)` |
| **NC-2** | **NXP K64F** | Injected truncated USB-FS descriptors and unmapped command characters. | USB-FS issues `BD_STAT_STALL` handshake; parser ignores invalid characters without false peripheral PASS. | `DEMO_ONLY (Firmware Parser Narrative)` |
| **NC-3** | **ST STR710** | Injected unacknowledged CAN transmission & corrupted Bank 1 parameter flash. | `CAN_SR.LEC=0x03 (AckError)` latched; bootloader rejects Bank 1 and reverts to Bank 0 safe calibration table. | `DEMO_ONLY (Firmware Protocol Narrative)` |
| **NC-4** | **Renesas RX66N** | Corrupted Bank 1 firmware image and attempted dual-bank swap. | Bootloader verifies invalid CRC32; `FBKSEL` bank swap is blocked; execution continues safely in Bank 0. | `PASSED (No False-Passes Observed)` |
| **NC-5** | **NXP K64F** | Gated peripheral clock via SIM_SCGC6 and attempted unclocked MMIO read/write. | Accesses isolated deterministically without state corruption or crash; normal operation restored upon ungate. | `VERIFIED_HW_CONTRACT (SIM Gate)` |
| **NC-6** | **NXP K64F** | Aborted eDMA transfer mid-flight via DMA_CR.HALT and cleared ERQ channel request. | DMA transfer immediately halted; guard memory intact; zero byte overrun or pointer desync. | `VERIFIED_HW_CONTRACT (eDMA HALT)` |
| **NC-7** | **ATSAME70** | Injected DMA buffer read without prior cache invalidation barrier under Cortex-M7 D-Cache. | Verified oracle requires explicit cache line invalidation barrier (`SCB_InvalidateDCache`) before reading DMA receive buffers. | `PASSED (No False-Passes Observed)` |
| **NC-8** | **NXP K64F** | Injected unmapped illegal source address (0x60000000) into eDMA transfer descriptor. | Trapped cleanly by DMA_ES (VLD=1, SBE=1, ERRCHN=0) & DMA_ERR without host VM crash or runaway. | `VERIFIED_HW_EMULATED` |
| **NC-9** | **Renesas RX66N** | Unarmed DTC transfer attempt with `ICU_DTCER(27)=0` while pulsing `ICU_SWINTR=1`. | Transfer gated; memory destination untouched; CPU IR flag requested instead of triggering DTC engine. | `PASSED (No False-Passes Observed)` |
| **NC-10** | **Renesas RX66N** | Injected NULL (0x00000000) descriptor pointer into DTC vector table entry. | DTC engine aborts transfer cleanly on invalid info pointer without bus lockup or memory corruption. | `PASSED (No False-Passes Observed)` |
| **NC-11** | **Renesas RX66N** | Asserted ICU-DTC completed autonomous hardware transfer pipeline. | Hardware automatically clears `ICU_IR` request flag upon DTC completion, suppressing spurious CPU interrupts. | `PASSED (No False-Passes Observed)` |
| **NC-12** | **Renesas RX66N** | Induced peripheral event with `ELCR.ELCON=0` (global Event Link Controller disabled). | All event delivery to peripheral destinations blocked; S12AD ADC conversion untouched (sentinel `0x0000` retained). | `PASSED (No False-Passes Observed)` |
| **NC-13** | **ATSAME70** | Injected single-byte memory tampering into memory buffer monitored by ICM SHA-256 compare mode (`CDWBN=1`). | Hardware ICM engine detects signature divergence and latches `RDM0` (Region 0 Digest Mismatch) interrupt status. | `PASSED (No False-Passes Observed)` |
| **NC-14** | **NXP K64F** | Attempted read from RNGA output register (`RNGA_OR`) with empty FIFO and generator disabled (`GO=0`). | Hardware engine traps underflow error and latches `RNGA_SR.ORU` (bit 2) and `RNGA_SR.ERRI` (bit 3). | `PASSED (No False-Passes Observed)` |
| **NC-15** | **NXP K64F** | Attempted out-of-window service sequence (`0xB4` then `0x2C`) to EWM before counter reached `CMPL` threshold. | Hardware EWM traps early refresh violation immediately, latching fault output and asserting IRQ 21 before timeout. | `PASSED (No False-Passes Observed)` |
| **NC-16** | **Renesas RX66N** | Induced external physical fault on POE3 while CPU interrupts are masked (`clrpsw i`). | Hardware POE3 autonomously forces MTU3 PWM outputs to Hi-Z (`TOERA_EFF=0x00`) with zero ISR latency. | `PASSED (No False-Passes Observed)` |
| **NC-17** | **Renesas RX66N** | Software attempted to clear `POE0F` and re-enable `TOERA` while physical fault input is held active. | Hardware interlock blocks W0C write, keeping `POE0F=1` and forcing outputs to remain in Hi-Z until fault pin is released. | `PASSED (No False-Passes Observed)` |
| **NC-18** | **ATSAME70** | CPU reads GMAC RX buffer without executing `SCB_InvalidateDCache` (`DCIMVAC`) after DMA packet reception. | Hardware D-cache model intercepts memory read, traps stale cached data read (`SR_STALE_RX_READ`), and verifies that `DCIMVAC` restores fresh DMA payload. | `INSTRUMENTED_CONTRACT (Instrumented D-Cache Window)` |
| **NC-19** | **ATSAME70** | DMA / GMAC transmits packet from cacheable SRAM without CPU prior `SCB_CleanDCache` (`DCCMVAC`) barrier. | Hardware D-cache model intercepts DMA bus access, traps uncleaned SRAM read (`SR_DIRTY_TX_DMA_READ`), and verifies that `DCCMVAC` flushes dirty CPU cache to physical memory. | `INSTRUMENTED_CONTRACT (Instrumented D-Cache Window)` |
| **NC-20** | **ATSAME70** | GMAC transmitter streams 8 consecutive frames across a 4-descriptor ring buffer with backpressure. | Cadence GEM hardware engine reloads `TBQB` on descriptor `WRAP=1`, detects unserviced descriptor `USED=1`, latches `TSR.UBR` backpressure, and resumes cleanly without memory overrun. | `PASSED (No False-Passes Observed)` |
| **NC-21** | **ST STR710** | Clock-gated active timer via `APB2_CKDIS` bit 0 while counting and verified freeze/resume without phase drift. | Timer counter `TIM0_CNTR` halts progress immediately while gated; resumes cleanly upon ungate without lost cycles or state jump. | `PASSED (No False-Passes Observed)` |
| **NC-22** | **ST STR710** | Transitioned system into STANDBY mode via `PCU_PWRCR` bit 15 and waited for RTC alarm target match. | CPU undergoes hardware reset through vector with `RCCU_CFR=0x00008088`, preserving backup domain registers (`RTC_PRL`, `RTC_CNT`, `RTC_ALR`). | `PASSED (No False-Passes Observed)` |
| **NC-23** | **NXP K64F/K66F** | Injected mismatched CAN IDs and validated range masks (`RXMGMASK`). | Hardware FlexCAN engine silently rejects mismatched IDs (`IFLAG1` untouched); matches only within valid unmasked range. | `PASSED (No False-Passes Observed)` |
| **NC-24** | **NXP K64F/K66F** | Overran unserviced FULL mailbox and injected concurrent frame during CPU `MB1_CS` read lock. | Mailbox code transitions to `OVERRUN (0x06)`; CPU read lock prevents payload corruption until unlocked via `CAN_TIMER`. | `PASSED (No False-Passes Observed)` |
| **NC-25** | **NXP K64F/K66F** | Evaluated IEEE 1588 PTP timer rate scaling via `ENET_ATINC` and clock isolation under virtual time. | Hardware timer isolates virtual time deterministically from host jitter, scales rate proportionately with `ATINC`, and stops cleanly on `ATCR.OFF=0`. | `PASSED (No False-Passes Observed)` |
| **NC-26** | **NXP K64F/K66F** | Transmitted frames with and without enhanced buffer descriptor timestamping (`TSE`), and evaluated `ATPER` rollover. | Hardware captures nanosecond timestamps in 32-byte BD word 4 (`timestamp`) and `ATSTMP` only when `TSE=1`; non-TSE frames leave timestamps untouched; `ATPER` rollover asserts `EIR.TS_TIMER` deterministically. | `PASSED (No False-Passes Observed)` |
| **NC-27** | **Renesas RX66N** | Injected malformed/unsupported SETUP request token (`bRequest=0xFF`) to Control Pipe (EP0) and evaluated recovery. | Firmware state machine traps unsupported request, asserts STALL (`DCPCTR.PID=0x02`), preserves canary buffers without memory corruption, clears STALL on subsequent valid SETUP (`GET_DESCRIPTOR`), and resumes normal control transactions. | `PASSED (No False-Passes Observed)` |
| **NC-28** | **Renesas RX66N** | Attempted invalid transfer type assignment (Isochronous on Pipe 6) and buffer over-allocation (DBLB=1, MXPS=256 on Pipe 8). | Hardware model enforces immutable silicon capabilities table: rejects invalid pipe type assignments (`PIPECFG.TYP` masked), clamps over-capacity MXPS to hardware maximum (64B), and isolates CFIFO buffer windows preventing cross-pipe memory contamination. | `PASSED (No False-Passes Observed)` |
| **NC-29** | **Microchip PIC32CX** | Validated DID trap, NVMCTRL unkeyed lockout, QSPI window, SRAM 256KB boundary, and GMAC alignment. | Hardware registers reject unkeyed service, enforce silicon boundaries, and isolate queues cleanly without corruption. | `PASSED (No False-Passes Observed)` |
| **NC-30** | **NXP K64F / Ecosistema** | Injected direct DMA write targeting Read-Only Flash memory space (0x00000000) without sequencer. | Trapped cleanly by bus master error logic: `DMA_ES` asserts `VLD=1` & `DBE=1` (Destination Bus Error) with zero false-passes. | `PASSED (No False-Passes Observed)` |
| **NC-31** | **Cortex-M Generic** | Tested WFI/WFE interrupt wakeup while `PRIMASK=1` and `SCR.SEVONPEND=1`. | CPU core cleanly resumes execution without executing vector handler until PRIMASK cleared. | `PASSED` |
| **NC-32** | **Network & DMA** | Evaluated DMA Buffer Descriptor misaligned base addresses (`addr & 0x07 != 0`). | Low bits masked enforcing strict 8-byte hardware boundary alignment. | `PASSED` |
| **NC-33** | **NXP K64F / K66F** | Evaluated eDMA minor loop signed offset (`MLOFFYES`) with `SMLOE`/`DMLOE` strides. | Accurate signed 20-bit address accumulation with negative wrapping. | `PASSED` |
| **NC-34** | **Microchip ATSAME70** | Tested Watchdog Timer `WDT_MR` Write-Once-After-Reset semantics. | Bootloader writes accepted once; secondary reconfiguration strictly discarded by silicon. | `PASSED` |
| **NC-35** | **Renesas RX66N** | Tested System Controller `MSTPCRA-D` clock gating with `PRCR` unlock key (`0xA500`). | Clock gating writes without PRCR unlock rejected; OSCOVFSR stabilization enforced. | `PASSED` |
| **NC-36** | **ST STR710RZ** | Tested RCCU clock switching `CFR.CSU_CKSEL` with unlocked PLL1 (`LOCK=0`). | Glitch-free clock switch rejected until CFR.LOCK=1; automated fallback on shutdown. | `PASSED` |
| **NC-37** | **Microchip PIC32CX / SAMD51** | Tested TC0 CDC synchronization (`TC0_SYNCBUSY`) and write collision discard. | Secondary writes during in-flight synchronization safely discarded per DS60001507. | `PASSED` |
| **NC-38** | **Microchip ATSAME70** | Tested EEFC Flash command execution with invalid key (`FKEY != 0x5A`). | Execution rejected, `FCMDE` error bit latched in `EEFC_FSR`, and cleared on read (RC). | `PASSED` |
| **NC-39** | **NXP K64F / K66F** | Tested FTFE flash command launch with active `ACCERR`/`FPVIOL` and contention. | CCIF launch blocked until W1C error clearing; in-flight FCCOB writes trapped. | `PASSED` |
| **NC-40** | **Microchip ATSAME70** | Tested ICM configuration modification while active (`ICM_SR.ENABLE=1`). | Modification blocked; `URAD` (bit 24) latched in `ICM_ISR`, `UASR.URAT=1`, and reset via `SWRST`. | `PASSED` |
| **NC-41** | **Microchip PIC32CX / SAMD51** | Tested SERCOM0 SPI receiver buffer overrun without consuming `DATA`. | Overrun latches `STATUS.BUFOVF=1` and `INTFLAG.ERROR=1`; cleared via W1C or `RXEN=0`. | `PASSED` |
| **NC-42** | **Microchip ATSAME70** | Tested PMC Write Protection Mode (`PMC_WPMR`) and Status (`PMC_WPSR`) with key `0x504D43`. | Unkeyed writes rejected; protected register writes blocked; `WPVS` and `WPVSRC` latched and cleared on read (RC). | `PASSED` |
| **NC-43** | **NXP K64F / K66F** | Tested SMC Power Mode Protection (`SMC_PMPROT`) mode gating and write-once lock. | Writes to `PMPROT` locked after first write; disallowed `VLPR` transition blocked in `PMCTRL`; `PMSTAT` preserved. | `PASSED` |
| **NC-44** | **ST STR710** | Tested BSPI0 RX FIFO Overrun (`ROFL`) latching on 10-word buffer overflow and clearance. | Full FIFO push sets `ROFL` in `BSPI0_CSR2`; reading `CSR2` followed by popping `RxR` clears `ROFL`. | `PASSED` |
| **NC-45** | **Renesas RX66N** | Tested Watchdog Timer (WDT) 2-step refresh sequence (`0x00` then `0xFF`) and `REFE` error. | Valid refresh reloads counter; invalid second byte latches `WDTSR.REFE=1`; cleared via W0C. | `PASSED` |
| **NC-46** | **ATSAME70** | Tested DACC Write Protection Mode (`WPMR`) with key `0x444143` and disabled channel gating. | Unkeyed writes rejected; protected register writes blocked; `WPSR` violation latched and cleared on read (RC). | `PASSED` |
| **NC-47** | **Microchip PIC32CX / SAMD51** | Tested TRNG Enable Gating, manual W1S injection rejection, and `DATARDY` auto-clear. | Disabled reads return zero; manual flag setting rejected (W1C); reading `DATA` atomically clears `DATARDY`. | `PASSED` |
| **NC-48** | **ATSAME70** | Tested TRNG 0x524E47 (`"RNG"`) key enforcement and Read-to-Clear `DATRDY` in `ISR`. | Unkeyed writes to `CR` rejected; disabled reads return zero; reading `ISR` atomically clears `DATRDY`. | `PASSED` |
| **NC-49** | **NXP K64F / K66F** | Tested WDOG 2-step `0xC520`->`0xD928` unlock sequence and protected register write gating. | Writes to `STCTRLH` or `TOVAL` without unlock sequence rejected by hardware; 2-step refresh verified. | `PASSED` |
| **NC-50** | **ST STR710** | Tested Bosch C_CAN Bit Timing Register (`BTR`/`BRPE`) write protection gating. | Writes to `BTR` and `BRPE` strictly require both `Init=1` and `CCE=1` in `CAN_CR` (`0x0041`); uninitialized writes discarded. | `PASSED` |
| **NC-51** | **Microchip PIC32CX / SAMD51** | Tested NVMCTRL `CTRLB` command key enforcement (`CMDEX = 0xA5`) and `PROGE` latching/W1C. | Unkeyed command execution rejected; `INTFLAG.PROGE` (bit 2) asserted and cleared via W1C. | `PASSED` |
| **NC-52** | **ATSAME70** | Tested AES Unspecified Register Access Detection (`URAD`) and SWRST clearing. | Premature `ODATAR` read asserts `AES_ISR.URAD=1` (`URAT=1`); cleared strictly via `AES_CR.SWRST` (bit 8). | `PASSED` |
| **NC-53** | **NXP K64F / K66F** | Tested RTC Time Invalid Flag (`TIF`) invariant, counter freeze, and `TSR` initialization. | `TIF=1` freezes `TSR` counter at zero; direct `SR` writes rejected; cleared upon programming `TSR`. | `PASSED` |
| **NC-54** | **Microchip PIC32CX / SAMD51** | Tested Dual DAC channel gating via `DACCTRLx.ENABLE`, conversion suppression and `STATUS.READY`. | Writes to disabled channel `DATA` discarded; `STATUS.READY` follows `(CTRLA.ENABLE && DACCTRL.ENABLE)`. | `PASSED` |
| **NC-55** | **Renesas RX66N** | Tested Independent Watchdog (IWDT @ `0x00088030`) 2-step refresh sequence (`0x00` then `0xFF`) and `REFE` latch. | Valid refresh reloads counter; invalid second byte latches `IWDTSR.REFEF=1` (bit 15); cleared via W0C. | `PASSED` |
| **NC-56** | **ATSAME70** | Tested PWM Write Protection Controller (`PWM_WPCR` @ `0xE4`) with key `0x50574D` and `PWM_WPSR` latching. | Unkeyed writes rejected; protected register writes blocked; `WPSR.WPVS` and `WPVSRC` latched and cleared on read (RC). | `PASSED` |
| **NC-57** | **NXP K64F / K66F** | Tested Low-Leakage Wakeup Unit (LLWU @ `0x4007C000`) pin/filter flags and Write-1-to-Clear (W1C). | External detector flags latched on arming; writing 0 preserves flags; writing 1 clears flags atomically. | `PASSED` |
| **NC-58** | **ST STR710** | Tested UART0 Inactive Gating (`Run=0` in `UART_CR`), Read-Only `UART_SR`, and `TxRSTR`/`RxRSTR` FIFO reset. | Inactive TX discarded; direct writes to `UART_SR` rejected; `TxRSTR` restores `TxEmpty/HalfEmpty`; `RxRSTR` empties FIFO and clears errors. | `PASSED` |
| **NC-59** | **NXP K64F / K66F** | Tested RNGA Cold Reset State (`OREG_LVL=0`), Output Underflow Error Latching, and `CR[CLRI]` W1C handshake. | Cold reset starts with empty FIFO; empty read asserts `ORU` + `ERRI` and triggers IRQ; `ORU` cleared on read; `ERRI` cleared via `CR[CLRI]`. | `PASSED` |

---

## 6. Virtual Time Determinism & Snapshot Resilience

| Validation Test | Emulation Engine | Test Methodology & Range | Qualification Assertion | Status |
| :--- | :--- | :--- | :--- | :---: |
| **Time Quantum Sensitivity** | **Renode v1.17.0** | Sweeps global time quanta across `0.0001s` (Fine), `0.001s` (Standard), and `0.01s` (Coarse) on STR710. | Verified native instruction progress (`delta_inst > 0` via `sysbus.cpu ExecutedInstructions`, executing 300,000+ instructions per quantum). | `PASSED` |
| **Deterministic Clocking** | **QEMU 11.1.3** | Repeated independent executions under `-icount shift=auto,align=off` instruction-counting virtual clock. | 100% exact match across all 67 events in manifest (`len(diag1) == 67` and `diag1 == diag2`), with zero FAIL tolerance. | `PASSED` |
| **State Snapshot & Restore** | **Renode v1.17.0** | Saves complete VM state via `Save`, resets simulator, reloads via `Load`, and resumes normal execution. | Pre-snapshot and post-restore `PC`, `SP`, `ExecutedInstructions`, and nonzero RAM canary (`0xDEADBEEF` @ `0x20008000`) match 100%; CPU resumes normal execution post-restore (`inst_resumed > inst_after`). | `PASSED` |
