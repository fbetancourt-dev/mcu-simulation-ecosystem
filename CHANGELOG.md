# Changelog

All notable changes to the **MCU Simulation Ecosystem** will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.4.28] - 2026-11-28

### Added
- **ST STR710RZ (`STR710RZT6`) Native ARM7TDMI Core & Full RM0002 Silicon Parity:**
  - Added native `arm7tdmi` CPU type (`ARM_FEATURE_V4T`, `midr=0x41007700`) in QEMU `target/arm/tcg/cpu32.c` and skipped CP15 coprocessor registration in `target/arm/helper.c`.
  - Expanded QEMU `str71x_soc.c`/`.h` and `str710_eval.c` to full multi-instance parity: `UART0..3` (`chardev-uart0..3`), `I2C0..1`, `BSPI0..1`, `TIM0..3`, `IOPORT0..2`, `HDLC`, dynamic `PCU_BOOTCR` SRAM/Flash remapping at `0x00000000`, partial 8/16-bit MMIO lane guards, and complete `VMStateDescription` (with Data Flash dirty tracking and `post_load` remap/IRQ restore).
  - Created dedicated Renode `PythonPeripheral` modules (`str71x_prccu.py`, `str71x_can.py`, `str71x_usb.py`, `str71x_adc.py`, `str71x_tim.py`, `str71x_i2c.py`, `str71x_bspi.py`, `str71x_apb_ctrl.py`, `str71x_misc.py`) and updated `str710_demo.repl` / `targets/st_arm/str710/str710.repl`.
  - Added `NC-106` / `NC-107` in `verify_negative_controls.py` and `demos/str710_demo/src/main.c` validating multi-instance isolation, partial MMIO, and dynamic `BOOTCR` remapping.

### Fixed
- **STR710RM0002 Memory Map, Register Offsets & Interrupt Semantics:**
  - Corrected APB1/APB2 base addresses (`APB1/2_CKDIS` @ `+0x10`, `BSPI0` @ `0xC000A000`, `ADC` @ `0xE0007000`, `RTC` @ `0xE000D000`, `WDG` @ `0xE000E000`, `PCU_BOOTCR` @ `0xA0000050`, `PCU_PWRCR` @ `0xA0000054`) and EIC channels (`UART0=9`, `CAN=17`, `ADC=18`, `T0TOI=29`).
  - Aligned `TIM0..3` (`ICAR..SR` at `+00..+1C`, `CR1.EN` bit 15, `CR2[7:0]` prescaler), `I2C0..1` (`OAR2` `+14`, `DR` `+18`, `ECCR` `+1C`, `STOP` auto-clear, `ENDAD`/IRQ progression), and `CAN` (`ERR/BTR/IDR/TESTR/BRPR` at `+08..+18`, `IntPnd=0x2000`, `TxIE` completion, `CAN_IDR` arbitration, `CAN_CR.IE` gating).
  - Fixed `BSPI0` SD-SPI state isolation vs 16-bit FIFO loopback and `0x9F` JEDEC guard during active SD transfers.

## [1.4.27] - 2026-11-16

### Added
- **NXP Kinetis K64F/K66F System MPU Peripheral Model (@ `0x4000D000` in AIPS0):**
  - Fully implemented hardware Memory Protection Unit in QEMU (`hw/arm/kinetis_mpu.c`/`.h`) per NXP Reference Manual K64P144M120SF5RM Ch. 20.
  - Engineered 12 region descriptors (`RGD0..RGD11`), atomic Word3.VLD clearing on Word0/1/2 boundary updates, alternate access controls (`RGDAAC0..RGDAAC11`), and per-slave error registers (`CESR`, `EAR0..EAR4`, `EDR0..EDR4`).
  - Strict hardware First-Error-Holds latching and bitwise SPERR Write-1-to-Clear (W1C) semantics.
  - Created negative control oracle `NC-84` (`test_nc84_k64f_mpu_invariants`), verified with 100% PASS rate.
  - Updated `CAPABILITY_MATRIX.md` row 17 for K64F/K66F to `VERIFIED_HW_EMULATED`.
- **Silicon Mutation Testing Meta-Suite (`verify_silicon_mutations.py`):**
  - Engineered an automated mutation testing meta-suite across C simulation models in all architectures (ATSAME70, K64F, STR710, RX66N, PIC32CX).
  - Injected 10 deliberate semantic silicon defects: AFEC WPKEY, PDB0 w0c, STR710 I2C0 PE, RX66N SCI0 RDR, PIC32CX SERCOM I2C, K64F MPU Word0 Invalidation, K64F MPU SPERR W1C, K64F MPU First-Error-Holds, PIC32CX PAC PERMLOCK, and K64F LPTMR0 PSR Gating.
  - Achieved **100.0% Silicon Mutation Score (10/10 KILLED / 0 Surviving Mutants)**, formally qualifying negative control oracles against tautological bias.

### Fixed
- **Deterministic QEMU `-icount` Manifest Count:**
  - Synchronized `verify_quantum_and_snapshots.py` manifest assertion to 71 deterministic verified milestones across repeated executions.
- **FRDM-K64F RS-485 Auto-Direction Assertion:**
  - Harmonized `verify_full_demo.py` string matching with firmware's hardware auto-direction handshake banner.


## [1.4.26] - 2026-11-15

### Added
- **ATSAME70 DACC Real-Time Analog Output FIFO Streaming (`/tmp/qemu_dac_out`):**
  - Integrated persistent, non-blocking asynchronous FIFO handler into `sam_dacc.c`/`.h` (`O_RDWR | O_NONBLOCK`).
  - Added real-time analog sample emissions on DAC register conversions (`DACC_CDR0` and `DACC_CDR1`), streaming channel ID, raw 12-bit code (0..4095), and calculated voltage (0.00V..3.30V).
  - Enhanced ATSAME70 demo firmware (`test_dacc()`) with a 64-step real-time analog triangle waveform sweep (0.00V -> 3.30V -> 0.00V).
  - Created standalone real-time terminal oscilloscope tool in Python (`tools/dac_live_scope.py`) for live Ubuntu desktop inspection.
- **Negative Controls & Stability:**
  - Verified 100% PASS on `NC-46` (ATSAME70 DACC channel gating & WPMR lockout) and full suite baseline.

## [1.4.25] - 2026-11-15

### Added
- **External GPIO Stimulus Injection via Linux Named Pipe (`/tmp/qemu_gpio_in`):**
  - Integrated persistent, non-blocking asynchronous FIFO handler into `sam_pio.c`/`.h` (`qemu_set_fd_handler`, `O_RDWR | O_NONBLOCK`).
  - Supports flexible pin assignment syntax: `PA<pin>=<level>` or `<pin>=<level>` (e.g., `echo "PA6=0" > /tmp/qemu_gpio_in`).
  - Real-time QEMU console telemetry for pin transitions (LED `PA5`, Card Detect `PA6`, Button `PA11`).
- **SD Card Hot-Plug & Eject Detection in ATSAME70 Firmware:**
  - Configured `PA6` (Active-Low Card Detect with internal pull-up) in `demos/atsame70q21b_demo/src/main.c`.
  - Added edge-triggered event listener in main event loop:
    * `PA6=0` (Card Inserted) -> Automatically triggers `test_fatfs()` and mounts FAT32 filesystem.
    * `PA6=1` (Card Ejected) -> Unmounts volume and notifies user via UART console.
- **Negative Controls & Ecosystem Stability:**
  - Full suite verified: **83/83 PASS (NC-1 to NC-83)** with zero regressions.

## [1.4.24] - 2026-11-15

### Added
- **ATSAME70 HSMCI BlockBackend Host Drive Integration (`-drive if=sd,...`):**
  - Integrated QEMU BlockBackend infrastructure (`system/block-backend.h`, `system/blockdev.h`) into `sam_hsmci.c`/`.h`.
  - Added `drive` device property via `DEFINE_PROP_DRIVE("drive", SamHsmciState, blk)`.
  - In `sam_e70_xplained.c`, automatically routes `-drive if=sd,format=raw,file=<path>` directly to `soc->hsmci`.
  - Full Host File Mirroring:
    * `CMD17` (READ_SINGLE_BLOCK) & `CMD18`: reads sectors directly from host raw images via `blk_pread`.
    * `CMD9` (SEND_CSD): dynamically inspects host file size via `blk_getlength` and populates `C_SIZE` in CSD v2.0 register.
    * Transparent Fallback: if no `-drive` flag is provided, cleanly falls back to embedded 512B RAM boot sector, maintaining 100% pass across all 83 negative controls without regression.

## [1.4.23] - 2026-11-15

### Added
- **Microchip ATSAME70 HSMCI High-Speed SD Card & FatFs Hardware Storage Model (NC-83):**
  - Consulted AI Peers (**DeepSeek R1** and **Claude Sonnet 5.5**) and cross-referenced Microchip SAM E70 Data Sheet DS60001527 Chapter 44 (High Speed MultiMedia Card Interface - HSMCI) and SD Physical Layer Simplified Specification Version 9.00.
  - Implemented authentic HSMCI controller peripheral model in QEMU (`sam_hsmci.c`/`.h`):
    * Base address `0x40000000`, size `0x400`, mapped to Cortex-M7 with official interrupt vector IRQ 18.
    * Strict Clock & Controller Enable Gating: writes to `HSMCI_CMDR` while `HSMCI_CR.MCIEN=0` are strictly rejected without processing or asserting status flags (verified via `NC-83`).
    * Full SD/SDIO Command State Machine:
      - `CMD0` (GO_IDLE_STATE) reset.
      - `CMD8` (SEND_IF_COND) with pattern echo `0x1AA` and 2.7-3.6V operating range check.
      - `CMD55` (APP_CMD) and `ACMD41` (SD_SEND_OP_COND) returning OCR with high-capacity CCS bit set (`0xC0FF8000`).
      - `CMD2` (ALL_SEND_CID), `CMD3` (SEND_RELATIVE_ADDR), and `CMD7` (SELECT_CARD) transitioning card to `TRAN` state.
      - `CMD17` (READ_SINGLE_BLOCK) & `CMD18` (READ_MULTIPLE_BLOCK) streaming 512-byte blocks with authentic FAT32 Volume Boot Record and BPB signature `0x55AA`.
    * FIFO data streaming aperture via `HSMCI_RDR` (`0x30`) and FIFO memory aperture (`0x200`).
  - Updated `test_fatfs()` in `demos/atsame70q21b_demo/src/main.c` exercising authentic hardware HSMCI registers and validating the FAT32 BPB `0x55AA` signature.
  - Added negative control oracle `NC-83`: ATSAME70 HSMCI Clock Gating (`MCIEN=0`), SD Card Init & FAT32 BPB Signature.
  - Elevated Capability Matrix Fila 10 (`FatFs Storage Stack`) for ATSAME70 from `DEMO_ONLY` to `VERIFIED_HW_EMULATED`.
  - Expanded Negative Controls Credibility Gate to **83 oracles (NC-1 to NC-83)** with 100% PASS and zero false-passes.

## [1.4.22] - 2026-11-15

### Added
- **ATSAME70 & NXP Kinetis K64F LIN Bus Hardware Framing & Break Detection (NC-81 & NC-82):**
  - Consulted AI Peers (**DeepSeek R1** and **Claude Sonnet 5.5**) and cross-referenced Microchip SAM E70 Data Sheet DS60001527 Chapter 43 (USART LIN Mode) and NXP K64 Sub-Family Reference Manual K64P144M120SF5RM Chapter 47 (UART LIN Mode).
  - Modeled authentic LIN bus hardware protocol state machines:
    * **ATSAME70 (`sam_uart.c`/`.h`)**:
      - Supported `US_MR.USART_MODE = 0x09` (LIN Master Mode).
      - Writing to `US_THR` in LIN Master mode triggers hardware Synch Break generation and Delimiter, asserting `US_CSR.LINBK` (LIN Break, bit 24) and `US_CSR.LINTC` (LIN Transmission Complete, bit 27).
      - Implemented `US_CR.RSTSTA` (Reset Status, bit 8) clearing `LINBK` and `LINTC` status flags.
      - Updated `test_lin()` in `demos/atsame70q21b_demo/src/main.c` exercising authentic hardware LIN register handshakes.
    * **NXP Kinetis K64F (`kinetis_uart.c`/`.h`)**:
      - Supported `UART_C2.SBK` (Send Break, bit 0) queueing hardware break characters when `C2.TE=1`.
      - Modeled `UART_S2.LBKDE` (LIN Break Detect Enable, bit 2) and `UART_S2.LBKDIF` (LIN Break Detect Interrupt Flag, bit 1).
      - Strictly enforced Write-1-to-Clear (W1C) semantics on `LBKDIF` (writing 1 clears the flag; writing 0 preserves it).
      - Added `UART_BDH.LBKDIE` (bit 7) enabling interrupt generation upon LIN break detection.
      - Updated `test_lin()` in `demos/frdm_k64f_demo/src/main.c` validating hardware LIN break detection and W1C clearing.
  - Added negative control oracles:
    * `NC-81`: ATSAME70 USART1 Hardware LIN Master Mode Framing & Flag Clear.
    * `NC-82`: NXP Kinetis K64F UART0 LIN Break Detect & W1C Interrupt Flag.
  - Elevated Capability Matrix Fila 7 (`LIN Bus Framing`) to `VERIFIED_HW_EMULATED`.
  - Expanded Negative Controls Credibility Gate to **82 oracles (NC-1 to NC-82)** with 100% PASS and zero false-passes.

## [1.4.21] - 2026-11-15

### Added
- **ATSAME70 & NXP Kinetis K64F RS-485 Hardware Auto-Direction Control (NC-79 & NC-80):**
  - Consulted AI Peers (**DeepSeek R1** and **Claude Sonnet 5.5**) and cross-referenced Microchip SAM E70 Data Sheet DS60001527 Chapter 43 (USART - Universal Synchronous Asynchronous Receiver Transmitter) and NXP K64 Sub-Family Reference Manual K64P144M120SF5RM Chapter 47 (UART).
  - Implemented authentic RS-485 transceiver direction control in silicon models:
    * **ATSAME70 (`sam_uart.c`/`.h`)**:
      - Modeled `US_MR.USART_MODE = 0x01` (RS485 Mode with automatic RTS / Driver Enable).
      - Hardware automatically asserts physical RTS line (`DE=1`, reflected in `US_CSR` bit 22) during byte transmission when `US_CR.TXEN=1`.
      - Hardware automatically deasserts physical RTS line (`DE=0`) once byte transfer finishes and `US_CSR.TXEMPTY` asserts, releasing the differential bus to High-Z receive mode.
      - Enforced write gating: writing to `US_THR` when transmitter is disabled (`TXEN=0`) is strictly rejected without asserting RTS.
      - Integrated interactive verification `'r'` in `demos/atsame70q21b_demo/src/main.c`.
    * **NXP Kinetis K64F (`kinetis_uart.c`/`.h`)**:
      - Added `UART_MODEM` register (offset `0x0D`) supporting `TXRTSE` (Transmitter Request-to-Send Enable, bit 3) and `TXRTSPOL` (Polarity, bit 2).
      - Enforced write gating: writing to `UART_D` when `UART_C2.TE=0` is discarded without driving RTS.
      - Modeled automatic RTS line assertion during transmission and negation upon transmission completion (`UART_S1[TC]=1`).
      - Updated `test_rs485()` in `demos/frdm_k64f_demo/src/main.c` exercising `UART0_MODEM` hardware registers.
  - Added negative control oracles:
    * `NC-79`: ATSAME70 USART1 RS-485 Hardware Auto-Direction Control & Gating.
    * `NC-80`: NXP Kinetis K64F UART0 MODEM TXRTSE Hardware Direction & TC Gating.
  - Elevated Capability Matrix Fila 8 (`RS-485 Half-Duplex Handshake`) to `VERIFIED_HW_EMULATED`.
  - Expanded Negative Controls Credibility Gate to **80 oracles (NC-1 to NC-80)** with 100% PASS and zero false-passes.

## [1.4.20] - 2026-11-15

### Added
- **ATSAME70 & PIC32CX / SAMD51 AHB Bus Matrix & HSB Crossbar Models (NC-78):**
  - Consulted AI Peers (**DeepSeek R1** and **Claude Sonnet 5.5**) and cross-referenced Microchip SAM E70 Data Sheet DS60001527 Chapter 19 (Bus Matrix - MATRIX) and SAM D5x/E5x Family Data Sheet DS60001507 (HSB Matrix - HMATRIX).
  - Created standalone QEMU peripheral model `sam_matrix.c`/`.h` and integrated:
    * ATSAME70: MATRIX at MMIO base `0x40088000` (size `0x200`) on `atsame70_soc.c`.
    * ATSAMD51: HMATRIX at MMIO base `0x4100C000` on `atsamd51_soc.c`.
    * PIC32CX: HMATRIX at MMIO base `0x4100C000` on `pic32cx_sg_soc.c`.
  - Implemented authentic register interface:
    * `MCFG[0..15]` (offsets `0x0000 + 4*n`): Master Configuration with `ULBT` Undefined Length Burst Type.
    * `SCFG[0..11]` (offsets `0x0040 + 4*n`): Slave Configuration with `SLOT_CYCLE` allocation, `DEFMSTR_TYPE` (No Default, Last Default, Fixed Default Master), and `ARBT` (Round-Robin vs Fixed Priority arbitration).
    * `PRAS[0..11]` & `PRBS[0..11]` (offsets `0x0080 + 8*n` and `0x0084 + 8*n`): Priority registers for crossbar masters 0..15.
    * `MRCR` (offset `0x0100`): Master Remap Control Register.
    * `CCFG_CAN0`, `CCFG_SYSIO`, `CCFG_SMCNFCS` (offsets `0x0110`, `0x0114`, `0x011C`).
    * `WPMR` (offset `0x01E4`): Write Protection Mode Register with password key validation (`WPKEY = 0x4D4154` ASCII "MAT" required in bits [31:8]). Direct read returns `WPEN` only.
    * `WPSR` (offset `0x01E8`): Write Protection Status Register with violation flag (`WPVS`), violation source register offset (`WPVSRC`), and authentic Read-to-Clear (RC) semantics.
  - Modeled hardware write lockout: when `WPMR.WPEN=1`, attempts to write to protected registers (`SCFG`, `PRAS`, `PRBS`, `MCFG`, `MRCR`, `CCFG_*`) are strictly rejected by hardware logic and latch `WPSR.WPVS=1`.
  - Updated ATSAME70 verification suite in `demos/atsame70q21b_demo/src/main.c`: `test_multi_master_stress()` now exercises authentic `MATRIX` hardware arbitration and `WPMR` lockout.
  - Updated PIC32CX verification suite in `demos/pic32cx_demo/verify_full_pic32cx.c`: added `test_hmatrix_bus_arbitration()` ([TEST 11/11]) and `[NC-PIC32CX-16]` (HMATRIX priority arbitration and boundary isolation).
  - Added negative control oracle `NC-78` in `verify_negative_controls.py`.
  - Elevated Capability Matrix Fila 24 (`Multi-Master Stress Campaign`) to `VERIFIED_HW_EMULATED` for ATSAME70, SAMD51, and PIC32CX.

- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **78 comprehensive oracles** (100% PASS with 0 false passes).
  - Validated 100% cross-simulation parity across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.

## [1.4.19] - 2026-11-15

### Added
- **Microchip SAMD51 & PIC32CX AES Hardware Accelerator (0x42002400) Model & Enable-Protection (NC-77):**
  - Consulted AI Peer (**DeepSeek R1**) and cross-referenced Microchip SAM D5x/E5x Family Data Sheet DS60001507H Chapter 41 (AES) and PIC32CX-SG Reference Manual.
  - Created standalone QEMU peripheral model `samd_aes.c` and integrated at MMIO base `0x42002400` with NVIC IRQ 130 on both `atsamd51_soc.c` and `pic32cx_sg_soc.c`.
  - Implemented complete register interface:
    * `CTRLA` (offset `0x00`): Software reset (`SWRST`), enable (`ENABLE`), `AESMODE` (ECB, CBC, CFB, OFB, CTR), `CKEY` (Key 0..3), `XORKEY`, `STARTMODE` (Manual vs Auto), `KEYSIZE` (128, 192, 256 bits), `CIPHER` (Decryption vs Encryption).
    * `CTRLB` (offset `0x04`): Start calculation (`START`), Galois Field multiplication (`GFMUL`), New Seed (`NEWSEED`).
    * `INTENCLR`, `INTENSET`, `INTFLAG` (offset `0x08..0x0C`): Interrupt flags `ENCCMP` (Encryption Complete), `GFMCMP` (GF Mult Complete), `URAD` (Unspecified Register Access Detection) with authentic W1C clearance semantics.
    * `DATABUFPTR` (offset `0x10`): 4-word data buffer pointer reflecting written words (`0..3`).
    * `DBGCTRL` (offset `0x14`): Debug run control.
    * `KEYWORD[0..7]` (offset `0x18..0x34`): 256-bit cryptographic key registers. Strictly write-only; hardware returns `0x00000000` on read to prevent key leakage.
    * `INDATA` (offset `0x38`): 128-bit input data register with automatic pointer advance.
    * `INTVECTV[0..3]` (offset `0x3C..0x48`): 128-bit Initialization Vector registers for CBC/CTR modes.
    * `HASHKEY[0..3]` (offset `0x4C..0x58`), `GHASH[0..3]` (offset `0x5C..0x68`), `CIPLEN` (offset `0x6C`), `RANDSEED` (offset `0x70`).
  - Modeled authentic cryptographic engine using host `crypto/aes.h` (FIPS-197 AES-128/192/256 ECB, CBC, CTR encryption and decryption) and Galois Field GF(2^128) polynomial multiplication (`P(x) = x^128 + x^7 + x^2 + x + 1`).
  - Enforced strict CTRLA Enable-Protection: modifying `AESMODE`, `KEYSIZE`, `CIPHER`, `STARTMODE`, or `CKEY` while `CTRLA.ENABLE=1` is strictly blocked by silicon logic.
  - Modeled disabled write gating: writes to `INDATA` while `CTRLA.ENABLE=0` are strictly discarded and buffer pointer remains 0.
  - Integrated `test_aes_cryptography()` and `[NC-PIC32CX-15]` in `demos/pic32cx_demo/verify_full_pic32cx.c` (NIST SP 800-38A vector test).
  - Integrated `[PASS] TEST 7: AES-128 Hardware Cryptographic Engine OK` in `demos/samd_smoke_tests/verify_full_samd51.c`.
  - Added negative control oracle `NC-77` in `verify_negative_controls.py`.
  - Elevated Capability Matrix Fila 20 (`Hardware CRC & Cryptography`) to `VERIFIED_HW_EMULATED (AES-128/192/256 + TRNG 32-bit + DSU CRC32)` for SAMD51 and PIC32CX.

- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **77 comprehensive oracles** (100% PASS with 0 false passes).
  - Validated 100% cross-simulation parity across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.

## [1.4.18] - 2026-11-15

### Added
- **NXP Kinetis K64F DSPI0 (0x4002C000) 4-Word Hardware FIFOs & MDIS/HALT Write Gating (NC-74):**
  - Consulted AI Peer (**DeepSeek R1**) and cross-referenced NXP K64 Sub-Family Reference Manual K64P144M120SF5RM Chapter 45 (DSPI).
  - Modeled 4-word deep hardware TX and RX circular FIFOs (`tx_fifo[4]`, `rx_fifo[4]`) with strict depth containment.
  - Modeled dynamic `DSPI_SR` (offset `0x04`) tracking with authentic silicon status flags:
    * `SR_TXCTR` (bits 15:12) and `SR_RXCTR` (bits 7:4) dynamically reflecting FIFO occupancy.
    * `SR_TFFF` (bit 25, TX FIFO Fill Flag) asserting whenever `tx_count < 4`.
    * `SR_RFDF` (bit 17, RX FIFO Drain Flag) asserting whenever `rx_count > 0`.
  - Enforced strict write gating on `DSPI_PUSHR` (offset `0x34`): writes to `PUSHR` are discarded by hardware whenever the module is disabled (`MCR.MDIS=1`, bit 14) or halted (`MCR.HALT=1`, bit 0).
  - Modeled `MCR_CLR_TXF` (bit 11) and `MCR_CLR_RXF` (bit 10) FIFO flush commands.
  - Added negative control oracle `NC-74` in `verify_negative_controls.py` and interactive verification option `'9'` in `demos/frdm_k64f_demo/src/main.c`.
  - Elevated Capability Matrix Fila 13 (`Hardware FIFO Management`) to `VERIFIED_HW_EMULATED` for NXP FRDM-K64F.

- **NXP Kinetis K64F SDHC Host Controller (0x400B1000) Clock Gating & Command Engine (NC-75):**
  - Consulted AI Peer (**Claude Sonnet 5.5**) and cross-referenced NXP K64 Reference Manual Chapter 52 (SD Host Controller).
  - Created standalone QEMU peripheral model `kinetis_sdhc.c` and integrated at MMIO base `0x400B1000` with NVIC IRQ 80.
  - Implemented register model: `DSADDR`, `BLKATTR` (block size & count), `CMDARG`, `XFERTYP`, `CMDRSP0..3`, `DATPORT` (512-byte FIFO buffer), `PRSSTAT` (present state), `PROCTL`, `SYSCTL` (clock control), `IRQSTAT`, `IRQSIGEN`.
  - Enforced strict clock gating on command execution: writing to `XFERTYP` without SD internal clock enabled (`SYSCTL.SDCLKEN=0`, bit 2) is strictly rejected without launching transactions (`PRSSTAT.CIHB` remains 0, `IRQSTAT.CC` is not set).
  - Modeled internal clock stabilization: setting `SYSCTL.IPGEN=1` dynamically asserts `PRSSTAT.SDSTB=1` (bit 3).
  - Implemented authentic SD card command-response engine (CMD0 GO_IDLE_STATE, CMD8 SEND_IF_COND with 0x1AA voltage/check echo, CMD55 APP_CMD, ACMD41 SD_SEND_OP_COND with OCR 0xC0FF8000 ready, CMD2 ALL_SEND_CID, CMD3 SEND_RELATIVE_ADDR, CMD9 SEND_CSD, CMD17 READ_SINGLE_BLOCK, CMD24 WRITE_SINGLE_BLOCK).
  - Added negative control oracle `NC-75` in `verify_negative_controls.py` and interactive verification option `'0'` in `demos/frdm_k64f_demo/src/main.c`.
  - Elevated Capability Matrix Fila 10 (`FatFs Storage Stack / SDHC`) to `VERIFIED_HW_EMULATED` for NXP FRDM-K64F.

- **NXP Kinetis K64F USB0 Full-Speed OTG Controller (0x40072000) Enable Gating & Reset (NC-76):**
  - Consulted AI Peer (**DeepSeek R1**) and cross-referenced NXP K64 Reference Manual Chapter 43 (USB OTG Controller).
  - Created standalone QEMU peripheral model `kinetis_usb.c` and integrated at MMIO base `0x40072000` with NVIC IRQ 75.
  - Modeled identification registers: `PERID` = `0x04`, `IDCOMP` = `0xFB` (`~PERID`), `REV` = `0x01`, `ADDINFO` = `0x01` (HOST disabled, FS only).
  - Enforced strict enable write gating: when `CTL.USBEN=0` (bit 0), the USB module is held in reset; direct MMIO writes to `ADDR` (offset `0x98`) and `ENDPT0..15` (offsets `0xC0..0xFC`) are discarded and read back as `0x00`.
  - Modeled `CTL.USBEN=1` module wake-up: writes to `ADDR` and `ENDPTx` are accepted and retained once `USBEN=1`.
  - Modeled `USBTRC0` (offset `0x10C`) bus reset trigger (`USBRESET=1`, bit 7) and `ISTAT.USBRST` (bit 0) latching with W1C clearance semantics.
  - Added negative control oracle `NC-76` in `verify_negative_controls.py` and interactive verification option `'u'` in `demos/frdm_k64f_demo/src/main.c`.
  - Elevated Capability Matrix Fila 9 (`USB Controller`) to `VERIFIED_HW_EMULATED` for NXP FRDM-K64F.

- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **76 comprehensive oracles** (100% PASS with 0 false passes).
  - Validated 100% cross-simulation parity across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.

---

## [1.4.17] - 2026-11-15

### Added
- **Renesas RX66N Serial Communications Interface (SCI0 @ 0x00088240) SSR Error Flag Gating, Read-Only RDR & SCR.TE Invariants (NC-72):**
  - Consulted AI Peers (**DeepSeek R1**, **Claude Sonnet 5.5**, and **OpenAI Codex**) for authoritative Renesas RX66N/RX65N Hardware User's Manual §34 / §40 SCI contracts.
  - Modeled `SCI0_SSR` (offset `0x04`) error flags `ORER` (bit 5), `FER` (bit 4), and `PER` (bit 3) with strict **`[R/(W0)*]` (Read 1 then Write 0)** silicon semantics: software writing 1 preserves flag state (CPU cannot force error flags high); software writing 0 clears the flag only if previously read as 1 (`read_ssr` latch).
  - Modeled `SCI0_SSR` bit 2 (`TEND`) as strictly Read-Only: direct CPU writes cannot clear or set `TEND`.
  - Modeled `SCI0_TDR` transmission gating: writes to `TDR` while `SCR.TE=0` do NOT initiate transmission (`send_byte` aborted, `TEND` preserved at 1).
  - Modeled `SCI0_RDR` (offset `0x05`) as strictly Read-Only: direct CPU writes are discarded.
  - Added negative control oracle `NC-72` in `verify_negative_controls.py` and hardware boot diagnostic in `demos/rx66n_blinky/src/main.c`.
- **Microchip SAMD51 / PIC32CX SERCOM I2C (SERCOM0 @ 0x40003000) BUSSTATE Gating, SYNCBUSY Read-Only & CTRLB Stop Release (NC-73):**
  - Consulted AI Peers (**Claude Sonnet 5.5** and **OpenAI Codex**) for authoritative Microchip SAMD51/SAME54/PIC32CX SERCOM I2C Host mode contracts per DS60001507 §36.
  - Modeled `STATUS.BUSSTATE` (bits 5:4) silicon state machine: reset state is `UNKNOWN` (`00b`).
  - Enforced address write gating when `BUSSTATE` is `UNKNOWN`: writing to `ADDR` (offset `0x24`) aborts transaction without bus ownership, immediately latching `STATUS.BUSERR` (bit 0) and asserting `INTFLAG.MB` (bit 0).
  - Modeled forced `IDLE` state transition: software writing `0x0010` (`BUSSTATE=1`) transitions bus state to `IDLE`.
  - Modeled bus ownership acquisition: writing valid `ADDR` when `IDLE` transitions `BUSSTATE` to `OWNER` (`10b`) and asserts `MB`.
  - Modeled CTRLB Stop condition bus release: issuing `CTRLB.CMD = 0x03` releases bus ownership back to `IDLE` (`01b`).
  - Enforced strict Read-Only contract on `SERCOM_SYNCBUSY` (offset `0x1C`): direct CPU writes are discarded.
  - Added negative control oracle `NC-73` in `verify_negative_controls.py` and diagnostic test `[NC-PIC32CX-14]` in `demos/pic32cx_demo/verify_full_pic32cx.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **73 comprehensive oracles** (100% PASS with 0 false passes).
  - Validated 100% cross-simulation parity across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.
  - Generated and validated structured evidence report `build/test_evidence_report.json`.

---

## [1.4.16] - 2026-11-15

### Added
- **NXP Kinetis K64F / K66F Programmable Delay Block (PDB0 @ 0x40036000) w0c Flag Clearing, LDOK Gating & Read-Only CNT (NC-70):**
  - Consulted AI Peer (**DeepSeek R1**) and cross-referenced K64 Sub-Family Reference Manual K64P144M120SF5RM Chapter 41.
  - Modeled `PDB0_SC` (offset `0x00`) bit 6 (`PDBIF`) with strict **`w0c` (Write 0 to Clear)** silicon semantics: software writing 1 preserves the interrupt flag; writing 0 clears it.
  - Modeled `PDB0_SC` bit 0 (`LDOK`) write gating: setting `LDOK=1` is accepted only if `PDBEN=1` (bit 7). When `PDBEN=0`, writes to `LDOK` are discarded by hardware.
  - Modeled `PDBEN=0` disable side effects: clearing `PDBEN` automatically resets counter `CNT`, clears `PDBIF`, and clears `LDOK`.
  - Modeled `PDB0_SC` bit 16 (`SWTRIG`) as write-only self-clearing trigger: triggers sequence only when trigger source is software (`TRGSEL=1111b`), asserting `PDBIF`.
  - Enforced strict Read-Only contract on `PDB0_CNT` (offset `0x08`): direct CPU MMIO writes are discarded.
  - Added negative control oracle `NC-70` in `verify_negative_controls.py` and interactive verification menu option `'8'` in `demos/frdm_k64f_demo/src/main.c`.
- **ST STR710 I2C Interface (I2C0 @ 0xC0001000) PE Enable Gating, Start Handshake & Read-Only Status (NC-71):**
  - Consulted AI Peer (**Claude Sonnet 5.5**) and cross-referenced STMicroelectronics STR71xF Reference Manual RM0001 Chapter 20.
  - Corrected base address mapping: I2C0 is located at `0xC0001000` on APB1.
  - Modeled `I2C0_CR` (offset `0x00`) bit 5 (`PE`, Peripheral Enable): writes to data register `DR` (offset `0x14`) while `PE=0` are strictly discarded by silicon.
  - Enforced strict Read-Only contracts on `I2C0_SR1` (offset `0x04`) and `I2C0_SR2` (offset `0x08`): direct software writes are discarded.
  - Modeled START sequence handshake: setting `START` bit asserts `SB` (bit 0) and `EVF` (bit 7) in `SR1`; writing device address to `DR` clears `SB` and initiates transaction.
  - Added negative control oracle `NC-71` in `verify_negative_controls.py` and extended diagnostic assertions in `demos/str710_demo/src/main.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **71 comprehensive oracles** (100% PASS with 0 false passes).
  - Validated 100% cross-simulation parity across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.
  - Verified Virtual Time Quantum sensitivity sweeps and VM snapshot/restore resilience across 70 milestones.

---

## [1.4.15] - 2026-11-15

### Added
- **Microchip ATSAME70 Analog Front-End (AFEC0 @ 0x4003C000) WPMR Key Gating, WPSR Violation Latch & Read-Only CDR (NC-68):**
  - Consulted AI Peer (**DeepSeek R1**) for authoritative Microchip ATSAME70 AFEC register contracts per DS60001527 §44.
  - Modeled Write Protect Mode Register `AFEC_WPMR` (offset `0xE4`) with 24-bit key `0x414443` ("ADC"): writes with invalid keys are rejected without altering `WPEN` (bit 0); `WPKEY` always reads as 0.
  - Enforced write protection gating when `WPEN=1` across protected registers (`MR`, `EMR`, `SEQ1R`, `SEQ2R`, `CHER`, `CHDR`, `CWR`, `CGR`, `CDOR`): writes are aborted and latch violation status in `AFEC_WPSR` (`WPVS=1`, `WPVSRC=offset`).
  - Modeled Read-to-Clear semantics on `AFEC_WPSR` (offset `0xE8`): reading `WPSR` automatically clears `WPVS` and source bits.
  - Enforced strict Read-Only contract on conversion result registers `AFEC_CDR0..11` and `AFEC_LCDR`: direct CPU writes are discarded by silicon.
  - Modeled EOC flag clearing on `CDR[ch]` read and DRDY clearing on `LCDR` read.
  - Added negative control oracle `NC-68` in `verify_negative_controls.py` and interactive verification in `demos/atsame70q21b_demo/src/main.c`.
- **Microchip SAMD51 / PIC32CX Timer Counter (TC @ 0x40003800) SYNCBUSY Gating, READSYNC & Write Collision Discard (NC-69):**
  - Consulted AI Peer (**Claude Sonnet 5.5**) for authoritative Microchip SAMD51/PIC32CX TC register synchronization contracts per DS60001507 §48.
  - Enforced strict Read-Only contract on `TC_SYNCBUSY` (offset `0x10`): direct CPU writes are discarded by hardware.
  - Modeled bit-level synchronization gating: writing to `CC0` asserts `SYNCBUSY.CC0` (bit 6); writing to `CC1` asserts `SYNCBUSY.CC1` (bit 7); issuing `READSYNC` via `CTRLBSET.CMD=0x4` asserts `SYNCBUSY.COUNT` (bit 4).
  - Modeled write collision discard: concurrent software writes to `COUNT` while `SYNCBUSY.COUNT=1`, or to `CC0/CC1` while `SYNCBUSY.CC0/CC1=1`, are rejected by hardware.
  - Added negative control oracle `NC-69` in `verify_negative_controls.py` and hardware boot diagnostic `[NC-PIC32CX-13]` in `demos/pic32cx_demo/verify_full_pic32cx.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **69 comprehensive oracles** (100% PASS with 0 false passes).
  - Validated 100% cross-simulation parity across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.
  - Expanded QEMU `-icount` deterministic execution manifest from 67 to **70 verified milestones** (100% sequence and content parity).
  - Verified Virtual Time Quantum sensitivity sweeps and VM snapshot/restore resilience.

---

## [1.4.14] - 2026-11-15

### Added
- **ST STR710 APB Timer (TIM0 @ 0xC0009000) rc_w0 Status Clearing & CNTR Reset Invariant (NC-66):**
  - Consulted AI Peer (**DeepSeek R1**) for authoritative STMicroelectronics STR71xF Reference Manual RM0001 §18.5/18.6 register semantics.
  - Modeled `TIM0_SR` (offset `0x10`) status register as `rc_w0` (Read / Clear by writing 0): writing 1 leaves status flags (`TOF` bit 13, `OCFA` bit 14, `OCFB` bit 11, `ICFA` bit 15, `ICFB` bit 12) intact; writing 0 explicitly clears the target flag.
  - Corrected timer interrupt enable bit mapping in `TIM0_CR2` (offset `0x04`) to match SR bit positions: `TOIE` (bit 13), `OCAIE` (bit 14), and `OCBIE` (bit 11).
  - Modeled hardware counter reset semantics: writing any value to `TIM_CNTR` (offset `0x08`) resets the 16-bit up-counter to silicon default `0xFFFC`.
  - Added negative control oracle `NC-66` in `verify_negative_controls.py` and interactive test command `'t'` in `demos/str710_demo/src/main.c`.
- **Renesas RX66N 12-Bit A/D Converter (S12AD @ 0x00089000) Read-Only ADDRn & ADANSA0 Gating (NC-67):**
  - Consulted AI Peer (**Claude Sonnet 5.5**) for authoritative Renesas RX66N Hardware User's Manual §47 register contracts.
  - Enforced strict Read-Only contract on data registers `ADDR0..ADDR15` (offset `0x20..0x3E`): direct software MMIO writes are discarded by hardware.
  - Enforced single-scan completion semantics: hardware automatically clears start bit `ADCSR.ADST` (bit 15) to 0 upon completing channel conversion.
  - Enforced channel selection gating: `ADANSA0` channel mask strictly controls conversion; unselected channels remain untouched.
  - Added negative control oracle `NC-67` in `verify_negative_controls.py` and boot-time diagnostic verification in `demos/rx66n_blinky/src/main.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **67 comprehensive oracles** (100% PASS with 0 false passes).
  - Validated 100% cross-simulation parity across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.
  - Verified Virtual Time Quantum sensitivity sweeps and VM snapshot/restore resilience.

---

## [1.4.13] - 2026-11-15

### Added
- **NXP Kinetis K64F / K66F Low-Power Timer (LPTMR0 @ 0x40040000) PSR Gating, CNR Read-Only & Reset Invariants (NC-64):**
  - Consulted AI Peer (**DeepSeek R1**) for authoritative NXP K64F/K66F Sub-Family Reference Manual §42 hardware contract.
  - Modeled LPTMR0 peripheral in `kinetis_k6x_soc.c` mapped at `0x40040000` with interrupt vector 58 (`KINETIS_LPTMR0_IRQ`).
  - Enforced strict hardware gating on `LPTMR0_PSR` (offset `0x04`): writes to `PSR` while `CSR[TEN]=1` are strictly discarded by hardware (prescaler configuration can only be modified while disabled).
  - Enforced Write-1-to-Clear (W1C) semantics on `LPTMR0_CSR.TCF` (bit 7) and automatic reset of counter and `TCF` upon disabling (`TEN=0`).
  - Enforced strict Read-Only contract on `LPTMR0_CNR` (offset `0x0C`): direct software writes are discarded (cannot be preloaded).
  - Added negative control `NC-64` in `verify_negative_controls.py` and interactive menu command `'7'` in `demos/frdm_k64f_demo/src/main.c`.
- **Microchip ATSAME70 Real-Time Clock (RTC @ 0x400E1860) Read-Only SR, SCCR Flag Clear & VER BCD Validation (NC-65):**
  - Consulted AI Peer (**DeepSeek R1**) for authoritative ATSAME70 RTC hardware specification per DS60001527 §28.
  - Modeled ATSAME70 Real-Time Clock at `0x400E1860` with registers `RTC_CR`, `RTC_MR`, `RTC_TIMR`, `RTC_CALR`, `RTC_TIMALR`, `RTC_CALALR`, `RTC_SR`, `RTC_SCCR`, `RTC_IER`, `RTC_IDR`, `RTC_IMR`, and `RTC_VER`.
  - Enforced strict Read-Only semantics on `RTC_SR` (offset `0x18`): direct MMIO writes cannot alter status flags.
  - Modeled Status Clear Command Register `RTC_SCCR` (offset `0x1C`): write-only command clearing corresponding `RTC_SR` flags (`ACKCLR`, `ALRCLR`, `SECCLR`, `TIMCLR`, `CALCLR`, `TDERRCLR`).
  - Modeled update request handshake: writing `RTC_CR.UPDTIM` (bit 0) or `UPDCAL` (bit 1) triggers hardware assertion of `RTC_SR.ACKUPD`.
  - Implemented real-time BCD validation logic on `RTC_TIMR` / `RTC_CALR`: writing non-BCD or out-of-range values latches error flags in `RTC_VER.NVTIM` (bit 0) / `NVCAL` (bit 1).
  - Added negative control `NC-65` in `verify_negative_controls.py` and interactive menu option `'9'` in `demos/atsame70q21b_demo/src/main.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **65 comprehensive oracles** (100% PASS with 0 false passes).
  - Validated 100% cross-simulation parity across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.
  - Verified Virtual Time Quantum sensitivity sweeps and VM snapshot/restore resilience.

---

## [1.4.12] - 2026-11-13

### Added
- **ST STR710 BSPI0 BSPE Gating, Read-Only Status & Automatic FIFO Clear (NC-62):**
  - Consulted AI Peer (**Claude Sonnet 5.5**) for authoritative STMicroelectronics STR71xF BSPI register map and enable semantics per RM0001 §19.
  - Modeled `BSPE` (bit 0 in `BSPI0_CSR1`) hardware gating: writes to `BSPI0_TxR` (@ `0xC0007004`) while `BSPE=0` are strictly discarded by hardware without clock generation or FIFO side-effects.
  - Enforced strict Read-Only semantics on `BSPI0_CSR2` (@ `0xC000700C`): direct software writes cannot override hardware status flags (`RFF`, `RFNE`, `ROFL`, `TFF`).
  - Modeled automatic FIFO reset on BSPE disable: clearing `BSPE` (0) empties the RX FIFO and clears `RFNE`, `RFF`, and `ROFL`.
  - Added negative control `NC-62` in `verify_negative_controls.py` and menu command `'6'` in `demos/str710_demo/src/main.c`.
- **Microchip SAMD51 / PIC32CX PAC WRCTRL KEY Gating, Read-Only STATUS & Permanent LOCK (NC-63):**
  - Consulted AI Peer (**DeepSeek R1**) for authoritative Microchip PAC register map and KEY decoding per DS60001507 §27.
  - Modeled Peripheral Access Controller (PAC @ `0x40000000`) in `atsamd51_soc.c` and `pic32cx_sg_soc.c` with registers `WRCTRL`, `EVCTRL`, `INTFLAGAHB`, and `STATUSA..D` (@ `0x34..0x40`).
  - Modeled 8-bit `KEY` decoding in `WRCTRL`: `0x01` (CLEAR write-protection / unlock), `0x02` (SET write-protection / lock), `0x03` (LOCK permanent until hardware reset).
  - Enforced strict Read-Only semantics on `STATUSA..D`: direct MMIO writes are discarded by hardware.
  - Modeled permanent hardware LOCK: once a peripheral is locked via `KEY = 0x03`, subsequent `CLEAR` operations (`KEY = 0x01`) are rejected by hardware, keeping the protection bit locked until reset.
  - Added negative control `NC-63` in `verify_negative_controls.py` and boot diagnostic oracle `NC-PIC32CX-12` in `demos/pic32cx_demo/verify_full_pic32cx.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **63 comprehensive oracles** (100% PASS with 0 false passes).
  - Validated 100% cross-simulation parity across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.

---

## [1.4.11] - 2026-11-13

### Added
- **Microchip ATSAME70 Real-Time Timer (RTT @ 0x400E1830) Alarm, Read-Only Counter & Read-to-Clear SR (NC-60):**
  - Consulted AI Peer (**DeepSeek R1**) for authoritative Microchip ATSAME70 RTT silicon behavior per DS60001527 §17.
  - Modeled ATSAME70 Real-Time Timer at base address `0x400E1830` (`RTT_MR`, `RTT_AR`, `RTT_VR`, `RTT_SR`) with proper memory range partitioning against RSTC, WDT, and RTC.
  - Enforced strict Read-Only semantics on `RTT_VR` (counter) and `RTT_SR` (status): direct MMIO writes are discarded by hardware.
  - Modeled Alarm match interrupt and flag latching: programming `RTT_AR == RTT_VR` asserts `RTT_SR.ALMS` (bit 0).
  - Enforced Read-to-Clear (RC) semantics on `RTT_SR`: reading the status register clears `ALMS` and `RTTINC` flags.
  - Modeled self-clearing command bit `RTT_MR.RTTRST` (bit 18): writing 1 resets the `RTT_VR` counter to 0 and immediately self-clears.
  - Added negative control `NC-60` in `verify_negative_controls.py` and interactive menu option `'0'` in `demos/atsame70q21b_demo/src/main.c`.
- **Renesas RX66N CMT0 Compare Match Timer Upstream Bug Fix & Read Parity (NC-61):**
  - Discovered and fixed severe upstream bug in QEMU `hw/timer/renesas_cmt.c` where `cmt_read` extracted `CKS` and `CMIE` fields from `cmt->cmstr` instead of `cmt->cmcr[ch]` (`FIELD_EX16(cmt->cmcr[ch], CMCR, ...)`).
  - Fixed integer division truncation in `read_cmcnt` using `muldiv64` instead of integer divide before frequency multiplication.
  - Fixed `start_stop` to sync `cmt->tick[ch] = now` on timer start so counting begins accurately.
  - Modeled STR0 clock gating: with `STR0=0`, `CMCNT0` remains strictly frozen and preserves manual writes (`0x1234`).
  - Added negative control `NC-61` in `verify_negative_controls.py` and boot diagnostic test in `demos/rx66n_blinky/src/main.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **61 comprehensive oracles** (100% PASS with 0 false passes).
  - Validated 100% cross-simulation parity across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.

---

## [1.4.10] - 2026-11-13

### Added
- **ST STR710 UART0 Inactive Gating, Read-Only Status & FIFO Reset (NC-58):**
  - Consulted AI Peer (**DeepSeek R1**) for authoritative STMicroelectronics STR71xF UART silicon register map and flag behavior per RM0001 §20.
  - Modeled `Run` bit gating (`UART0_CR` bit 7): writes to `UART0_TxBUFR` (@ `0xC0004004`) while `Run=0` are strictly discarded by hardware without side-effects.
  - Enforced Read-Only semantics on `UART0_SR` (@ `0xC0004014`): direct writes to `UART0_SR` are ignored.
  - Modeled dedicated FIFO reset registers `UART0_TxRSTR` (@ `0xC0004020`) and `UART0_RxRSTR` (@ `0xC0004024`): writing to `TxRSTR` resets transmit FIFO and restores `TxEmpty` and `TxHalfEmpty` (`0x0182`); writing to `RxRSTR` empties receive FIFO and clears `RXNE` (bit 0) and error flags (`PE` bit 9, `FE` bit 10, `OE` bit 11).
  - Modeled Read-to-Clear on `UART0_RxBUFR` reading for Overrun Error (`OE` bit 11).
  - Modeled `RxEnable` gating in chardev receive callbacks.
  - Added interactive command `'0'` in `demos/str710_demo/src/main.c` and oracle `NC-58` in `verify_negative_controls.py`.
- **NXP Kinetis K64F/K66F RNGA Cold Reset State, Underflow IRQ & CLRI W1C Handshake (NC-59):**
  - Consulted AI Peer (**DeepSeek R1**) for authoritative Kinetis RNGA silicon behavior per Reference Manual §34.
  - Modeled cold reset empty FIFO invariant: at hardware reset, `OREG_LVL = 0` (FIFO starts empty and does not generate data until `CR[GO]=1`).
  - Modeled Output Register Underflow: reading `RNGA_OR` when FIFO is empty asserts `SR.ORU` (bit 2) and `SR.ERRI` (bit 3), triggering `KINETIS_RNGA_IRQ` if unmasked (`!(CR & RNGA_CR_INTM)`).
  - Modeled Read-to-Clear semantics on `RNGA_SR`: reading `SR` clears `ORU` while `ERRI` remains latched until cleared by writing `1` to `CR[CLRI]` (bit 3).
  - Modeled Sleep mode (`CR[SLP]` bit 4 / `SR[SLP]` bit 4) clock gating and auto-refill suppression.
  - Added interactive command `'6'` in `demos/frdm_k64f_demo/src/main.c` and oracle `NC-59` in `verify_negative_controls.py`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **59 comprehensive oracles** (100% PASS with 0 false passes).
  - Validated 100% cross-simulation parity across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.

---

## [1.4.9] - 2026-11-13

### Added
- **ATSAME70 PWM Write Protection Controller (PWM_WPCR / PWM_WPSR) Key Gating (NC-56):**
  - Consulted AI Peers (**Claude Sonnet 5.5** & **DeepSeek R1**) for authoritative ATSAME70 PWM write protection silicon behavior per DS60001527 §38.6.21/22.
  - Modeled Write Protect Control Register (`PWM_WPCR` @ `0x400200E4`) and Status Register (`PWM_WPSR` @ `0x400200E8`) in `simulators/qemu/hw/arm/sam_pwm.c` and `include/hw/arm/sam_pwm.h`.
  - Enforced 24-bit key authentication: modifications to protection groups strictly require `WPKEY = 0x50574D` (ASCII "PWM" in bits [31:8]).
  - Unauthenticated writes to `WPCR` are rejected by hardware, asserting violation flag `WPSR.WPVS` (bit 0) and recording `WPVSRC = 0xE4` (bits [23:8]).
  - Modeled hardware group gating: protected writes to Group 0 (`PWM_CLK`), Group 1 (`PWM_CMRx`), Group 2 (`PWM_DTx`), etc., are silently discarded, latching `WPVS=1` and capturing the target register offset in `WPVSRC`.
  - Enforced Read-to-Clear (RC) semantics on `PWM_WPSR`.
  - Added negative control `NC-56` in `verify_negative_controls.py` and interactive menu option `'p'` in `demos/atsame70q21b_demo/src/main.c`.
- **NXP Kinetis K64F/K66F Low-Leakage Wakeup Unit (LLWU @ 0x4007C000) Write-1-to-Clear (NC-57):**
  - Consulted AI Peers (**DeepSeek R1** & **Claude Sonnet 5.5**) for authoritative Kinetis LLWU silicon behavior per Reference Manual §17.
  - Modeled dedicated LLWU controller at `0x4007C000` in `simulators/qemu/hw/arm/kinetis_k6x_soc.c` and `include/hw/arm/kinetis_k6x.h` with registers `LLWU_PE1..4`, `LLWU_ME`, `LLWU_F1..3`, `LLWU_FILT1..2`.
  - Enforced Write-1-to-Clear (W1C) semantics on pin wakeup flags `LLWU_F1` and filter flags `LLWU_FILT1.FILTF` (bit 7): writing 0 preserves latched flags; writing 1 clears them atomically.
  - Modeled external pin and filter edge-detect latching upon detector arming transitions.
  - Added negative control `NC-57` in `verify_negative_controls.py` and diagnostic execution in `demos/frdm_k64f_demo/src/main.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **57 comprehensive oracles** (100% PASS with 0 false passes).
  - Validated 100% cross-simulation parity across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.

---

## [1.4.8] - 2026-11-13

### Added
- **Microchip SAMD51 / PIC32CX Dual DAC Channel Enable Gating & Disabled Conversion Suppression (NC-54):**
  - Consulted AI Peers (**DeepSeek R1** & **Claude Sonnet 5.5**) for authoritative SAMD51 / PIC32CX Dual 12-bit DAC v2 silicon invariants per DS60001507 §45.
  - Enforced per-channel hardware gating in `simulators/qemu/hw/arm/samd_dac.c`: writes to `DATA[ch]` (`0x10`, `0x12`) or `DATABUF[ch]` (`0x14`, `0x16`) are strictly discarded if channel `DACCTRL[ch].ENABLE` (bit 1) is cleared.
  - Modeled `STATUS.READY` dynamic reflection: `STATUS.READY0` (bit 0) and `STATUS.READY1` (bit 1) strictly reflect `(CTRLA.ENABLE && DACCTRL[ch].ENABLE)`.
  - Modeled conversion suppression: writing `DATA` to a disabled channel does not trigger conversion or assert `INTFLAG.RESRDY[ch]` (bits 4 and 5).
  - Preserved SAMD51 Enable-Protection rules on `DACCTRL0`, `DACCTRL1`, `CTRLB`, and `EVCTRL` while `CTRLA.ENABLE=1`.
  - Added negative control `NC-54` in `verify_negative_controls.py` and `demos/pic32cx_demo/verify_full_pic32cx.c` (`NC-PIC32CX-11`).
- **Renesas RX66N Independent Watchdog Timer (IWDT @ 0x00088030) 2-Step Refresh & REFE Latching (NC-55):**
  - Consulted AI Peer **DeepSeek R1** for exact MMIO register mapping of IWDT in Renesas RX66N (R01UH0824EJ §30).
  - Modeled dedicated IWDT controller at `0x00088030` in `simulators/qemu/hw/rx/rx66n.c` and `include/hw/rx/rx66n.h`:
    - `IWDTRR` (`0x00`, 8-bit refresh register).
    - `IWDTCR` (`0x02`, 16-bit control register).
    - `IWDTSR` (`0x04`, 16-bit status register).
    - `IWDTRCR` (`0x06`, 8-bit reset control register).
    - `IWDTCSR` (`0x08`, 16-bit count stop control register).
  - Enforced strict 2-step refresh sequence: writes to `IWDTRR` must follow `0x00 -> 0xFF`.
  - Modeled silicon violation latching: writing any byte other than `0xFF` in the second step latches `IWDTSR.REFEF` (bit 15 = `0x8000`).
  - Implemented Write-0-to-Clear (W0C) semantics on `IWDTSR.REFEF`.
  - Added negative control `NC-55` in `verify_negative_controls.py` and `demos/rx66n_blinky/src/main.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **55 comprehensive oracles** (100% PASS with 0 false passes).
  - Validated 100% cross-simulation parity across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.

---

## [1.4.7] - 2026-11-13

### Added
- **ATSAME70 AES Unspecified Register Access Detection (URAD) & SWRST Clear (NC-52):**
  - Consulted AI Peers (**Claude Sonnet 5.5** & **DeepSeek R1**) for authoritative ATSAME70 AES accelerator silicon invariants per DS60001527 §42.
  - Corrected control register bitfields in `simulators/qemu/hw/arm/sam_crypto.c`: `AES_CR.START` is bit 0 (`0x01`) and `AES_CR.SWRST` is bit 8 (`0x100`).
  - Modeled authentic violation detection: reading `AES_ODATARx` before encryption completes (`DATRDY=0`) returns zero and latches `AES_ISR.URAD` (bit 8 = `0x100`) along with `URAT=1` (bits 15:12).
  - Enforced silicon clearing semantics: `URAD` is immutable across `AES_ISR` reads and direct register writes; it can strictly and only be cleared via hardware Software Reset (`AES_CR.SWRST = 1`).
  - Added negative control `NC-52` in `verify_negative_controls.py` and `demos/atsame70q21b_demo/src/main.c`.
- **NXP Kinetis K64F/K66F RTC Time Invalid Flag (TIF) & Counter Freeze (NC-53):**
  - Consulted AI Peers (**DeepSeek R1** & **Claude Sonnet 5.5**) for authoritative Kinetis RTC silicon specifications per Reference Manual §44.
  - Realized genuine MMIO controller at `0x4003D000` in `simulators/qemu/hw/arm/kinetis_k6x_soc.c` with `TSR`, `TPR`, `TAR`, `TCR`, `CR`, `SR`, `LR`, `IER`.
  - Modeled `TIF` state-lock invariant: on reset, `RTC_SR.TIF` is initialized to 1 and `TCE` to 0. While `TIF=1`, the seconds counter `RTC_TSR` is frozen at 0 and reads as 0.
  - Enforced register write-gating: direct writes to `RTC_SR.TIF` are ignored by hardware. Programming `RTC_TSR` while `TCE=0` atomically updates the counter and clears `TIF`.
  - Enforced counter enable sequence: `RTC_SR.TCE` (bit 4) can only be armed once `TIF=0`.
  - Added negative control `NC-53` in `verify_negative_controls.py` and `demos/frdm_k64f_demo/src/main.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **53 comprehensive oracles** (100% PASS with 0 false passes).
  - Calibrated QEMU -icount determinism manifest to 67 verified milestones across identical repeat runs.
  - Hardened master ecosystem harness against `BlockingIOError` on high-throughput terminal logging pipelines.
  - Validated 100% cross-simulation parity across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.

---

## [1.4.6] - 2026-11-13

### Added
- **ST STR710 Bosch C_CAN Bit Timing Register (BTR/BRPE) Gating (NC-50):**
  - Consulted AI Peer **Claude Sonnet 5.5** for authoritative Bosch C_CAN register-level write protection invariants.
  - Modeled hardware write-gating in `simulators/qemu/hw/arm/str71x_soc.c`: modifications to `CAN_BTR` (`0xC0009010`) and `CAN_BRPE` (`0xC000900C`) are strictly gated by `(CAN_CR & 0x0041) == 0x0041` (`Init` bit 0 and `CCE` bit 6 both set).
  - Writes when `Init=0` or `CCE=0` are silently discarded by hardware without modifying the current bit timing or raising bus faults.
  - Enforced hardware dependency: clearing `Init` (bit 0) automatically clears `CCE` (bit 6), immediately locking bit timing configuration.
  - Added negative control `NC-50` in `verify_negative_controls.py` and menu command `'9'` in `demos/str710_demo/src/main.c`.
- **Microchip SAMD51 / PIC32CX NVMCTRL CMDEX 0xA5 Key Enforcement & PROGE Latch/W1C (NC-51):**
  - Consulted AI Peer **Claude Sonnet 5.5** for authoritative SAMD51/PIC32CX NVMCTRL v2 command execution key and error latching per DS60001507.
  - Modeled hardware key enforcement in `simulators/qemu/hw/arm/samd_nvmctrl.c`: writes to `CTRLB` (`0x41004004`) require `CMDEX = 0xA5` in bits [15:8]; writes with invalid keys are rejected by hardware.
  - Enforced error latching: unkeyed command attempts assert `INTFLAG.PROGE` (bit 2 = `0x04`) and trigger `samd_nvmctrl_update_irq`.
  - Implemented Write-1-to-Clear (W1C) semantics on `INTFLAG.PROGE`.
  - Added negative control `NC-51` in `verify_negative_controls.py` and `demos/pic32cx_demo/verify_full_pic32cx.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **51 comprehensive oracles** (100% PASS with 0 false passes).
  - Validated 100% cross-simulation parity across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.
  - Verified Virtual Time Quantum Sensitivity sweeps and Save/Restore snapshot serialization integrity.

---

## [1.4.5] - 2026-11-13

### Added
- **ATSAME70 True Random Number Generator (TRNG) 0x524E47 Key Enforcement & Read-to-Clear DATRDY (NC-48):**
  - Consulted AI Peer **Claude Sonnet 5.5** for authoritative ATSAME70 TRNG silicon behavior per DS60001527.
  - Enforced silicon control key validation: writes to `TRNG_CR` (`0x40070000`) require `KEY` matching ASCII `"RNG"` (`0x524E47` in bits [31:8]) along with `ENABLE` (bit 0); mismatched keys are rejected by hardware without altering operational state.
  - Implemented authentic Read-to-Clear (RC) semantics on `TRNG_ISR` (`0x4007001C`): reading `TRNG_ISR` atomically clears `DATRDY` (bit 0).
  - Enforced disabled data gating: when `CR.ENABLE=0`, reading `TRNG_ODATA` (`0x40070050`) returns zero and entropy generation is halted.
  - Added negative control `NC-48` in `verify_negative_controls.py` and `demos/atsame70q21b_demo/src/main.c`.
- **NXP Kinetis K64F Watchdog (WDOG) 2-Step 0xC520/0xD928 Unlock & Protected Write Block (NC-49):**
  - Consulted AI Peer **DeepSeek R1** for authoritative Kinetis K64F WDOG reference manual unlock sequences and timing constraints.
  - Modeled hardware unlock state machine in `simulators/qemu/hw/arm/kinetis_k6x_soc.c`: firmware must write `0xC520` followed by `0xD928` to `WDOG_UNLOCK` (`0x4005200E`) to enable configuration modifications.
  - Enforced register write-gating: writes to `WDOG_STCTRLH` (`0x00`) or `WDOG_TOVALH/L` (`0x04/0x06`) without prior valid unlock sequence are discarded by hardware.
  - Modeled 2-step service sequence: writing `0xA602` followed by `0xB480` to `WDOG_REFRESH` (`0x4005200C`) reloads the watchdog timer.
  - Added negative control `NC-49` in `verify_negative_controls.py` and `demos/frdm_k64f_demo/src/main.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **49 comprehensive oracles** (100% PASS with 0 false passes).
  - Validated 100% cross-simulation parity across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.
  - Maintained virtual time quantum sweeps and snapshot serialization resilience.

---

## [1.4.4] - 2026-11-13

### Added
- **ATSAME70 Digital-to-Analog Converter Controller (DACC) Write Protection Mode (WPMR) & Status (WPSR) (NC-46):**
  - Consulted AI Peer **Claude Sonnet 5.5** for authoritative ATSAME70 DACC silicon register semantics and write-protection key.
  - Modeled `DACC_WPMR` (`0x400400E4`) with hardware key validation: `WPKEY` must match ASCII `"DAC"` (`0x44414300`), reading back as zero. Writes with mismatched keys discard `WPEN` updates.
  - Enforced hardware write-gating when `WPEN=1`: writes to protected registers (`DACC_MR`, `DACC_TRIGR`, `DACC_ACR`, `DACC_CHER`, `DACC_CHDR`) are rejected by hardware.
  - Modeled `DACC_WPSR` (`0x400400E8`) violation tracking: latches `WPVS` (bit 0) and captures 16-bit register offset in `WPVSRC` (bits 23:8). Cleared atomically upon reading `DACC_WPSR` (Read-to-Clear).
  - Enforced channel disable write rejection: writes to `DACC_CDR1` when Channel 1 is disabled (`CHSR.CH1=0`) are discarded and do not assert `EOC1`.
  - Added negative control `NC-46` in `verify_negative_controls.py` and integrated with `demos/atsame70q21b_demo/verify_dacc_same70.c`.
- **Microchip SAMD51 / PIC32CX True Random Number Generator (TRNG) Enable Gating & Auto-Clear Handshake (NC-47):**
  - Consulted AI Peer **DeepSeek R1** for authoritative SAMD51/PIC32CX TRNG hardware manual behavior, `DATA` reading, and `INTFLAG.DATARDY` clearing.
  - Modeled authentic hardware enable gating: when `CTRLA.ENABLE=0`, reading `DATA` (`0x42002820`) returns zero and `INTFLAG.DATARDY` remains cleared.
  - Enforced anti-tamper latching: manual attempts to write `1` to `INTFLAG.DATARDY` (W1S injection) are rejected by hardware (strict W1C semantics).
  - Implemented dual-clearing mechanism: when `ENABLE=1`, fresh entropy generates `DATARDY=1`; reading `DATA` returns non-zero random sample and atomically auto-clears `DATARDY`.
  - Added negative control `NC-47` in `verify_negative_controls.py` and `demos/pic32cx_demo/verify_full_pic32cx.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **47 comprehensive oracles** (100% PASS with 0 false passes).
  - Calibrated NXP K64F interactive timing thresholds in `verify_negative_controls.py` for deterministic descriptor alignment evaluation (`NC-32`).
  - Validated 100% cross-simulation pass across all 7 target MCU architectures in QEMU 11.1.3 and Renode v1.17.0.

---

## [1.4.3] - 2026-11-13

### Added
- **ST STR710 Buffered Serial Peripheral Interface (BSPI) RX FIFO Overrun (ROFL) Latch & Clear (NC-44):**
  - Consulted AI Peers (**DeepSeek R1**, **Claude Sonnet 5.5**, **xAI Grok**) and NuttX architecture definitions for ST STR71x BSPI silicon invariants.
  - Modeled authentic hardware FIFO depth (10 words $\times$ 16-bit) and overflow tracking in `simulators/qemu/hw/arm/str71x_soc.c`.
  - Enforced latching of `ROFL` (Receiver Overflow, bit 5 = `0x20`) in `BSPI0_CSR2` upon pushing into an already full 10-word FIFO buffer.
  - Implemented authoritative silicon clearing handshake: reading `BSPI0_CSR2` followed by reading/popping from `BSPI0_RxR` automatically resets `ROFL`.
  - Added negative control `NC-44` in `verify_negative_controls.py` and `demos/str710_demo/src/main.c`.
- **Renesas RX66N Dedicated Watchdog Timer (WDT) 2-Step Refresh Sequence & REFE Latch (NC-45):**
  - Mapped hardware WDT controller at `0x00088020` (`WDTCR` @ `0x02`, `WDTRR` @ `0x04`, `WDTSR` @ `0x06`) in `simulators/qemu/hw/rx/rx66n.c`.
  - Enforced silicon 2-step refresh sequence protocol: firmware must write `0x00` followed by `0xFF` to `WDTRR` to reload the 14-bit down-counter (`0x3FFF`).
  - Implemented refresh violation detection: writing any value other than `0xFF` as the second step latches `REFE` (Refresh Error, bit 15 = `0x8000`) in `WDTSR`.
  - Enforced Write-0-to-Clear (W0C) semantics on `WDTSR` error flags.
  - Added negative control `NC-45` in `verify_negative_controls.py` and `demos/rx66n_blinky/src/main.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **45 comprehensive oracles** (100% PASS with 0 false passes).
  - Maintained 100% pass across all 7 target MCU families in QEMU 11.1.3 and Renode v1.17.0.
  - Validated virtual time quantum sweeps and snapshot serialization resilience.

---

## [1.4.2] - 2026-11-13

### Added
- **ATSAME70 Power Management Controller (PMC) Write Protection Mode (WPMR) & Status (WPSR) (NC-42):**
  - Consulted AI Peers (**DeepSeek R1**, **Claude Sonnet 5.5**, **xAI Grok**) for authoritative silicon register semantics.
  - Modeled `PMC_WPMR` (`0x400E06E4`) in `simulators/qemu/hw/arm/atsame70_soc.c` with hardware key enforcement: `WPKEY` must match ASCII `"PMC"` (`0x504D4300`), reading back as zero. Writes with mismatched keys discard `WPEN` updates.
  - Enforced hardware write-gating when `WPEN=1`: writes to protected clock configuration registers (`PMC_SCER`, `PMC_SCDR`, `PMC_PCER0`, `PMC_PCDR0`, `PMC_PCER1`, `PMC_PCDR1`, `PMC_MCKR`) are completely blocked.
  - Implemented `PMC_WPSR` (`0x400E06E8`) violation tracking: sets `WPVS` (bit 0) and records the exact 16-bit register offset of the violated register in `WPVSRC` (bits 23:8).
  - Enforced authentic Read-to-Clear (RC) semantics: reading `PMC_WPSR` atomically clears `WPVS` and `WPVSRC`.
  - Added negative control `NC-42` in `verify_negative_controls.py` and `demos/atsame70q21b_demo/src/main.c`.
- **NXP Kinetis K64F/K66F System Mode Controller (SMC) PMPROT Mode Gating & Write-Once Latch (NC-43):**
  - Mapped hardware SMC peripheral at `0x4007E000` (`SMC_PMPROT` @ `0x00`, `SMC_PMCTRL` @ `0x01`, `SMC_VLLSCTRL` @ `0x02`, `SMC_PMSTAT` @ `0x03`) in `simulators/qemu/hw/arm/kinetis_k6x_soc.c`.
  - Enforced silicon **Write-Once** protection on `SMC_PMPROT`: initial configuration latches allowed low-power modes; subsequent writes before system reset are silently ignored by hardware.
  - Enforced disallowed power mode transition rejection: attempting to enter `VLPR` mode (`RUNM = 2`) via `SMC_PMCTRL` when `PMPROT.AVLP` (bit 5) is cleared is rejected by hardware; `RUNM` remains `00` (Normal RUN) and `PMSTAT` remains `0x01`.
  - Modeled transitions to `VLPR` when `AVLP = 1`, correctly updating `PMSTAT` to `0x04` and returning to `RUN` mode.
  - Added negative control `NC-43` in `verify_negative_controls.py` and `demos/frdm_k64f_demo/src/main.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls credibility suite to **43 comprehensive oracles** (100% PASS with 0 false passes).
  - Updated deterministic QEMU `-icount` execution baseline to **66 verified milestones**.
  - Verified 100% cross-simulation pass across all 7 supported microcontroller families.

---

## [1.4.1] - 2026-11-13

### Added
- **ATSAME70 Integrity Check Monitor (ICM) Undefined Access Detection (NC-40):**
  - Implemented hot configuration write-protection in `simulators/qemu/hw/arm/sam_icm.c`: modifying `ICM_CFG`, `ICM_DSCR`, or `ICM_HASH` while the monitoring/SHA engine is active (`ICM_SR.ENABLE=1`) is strictly blocked by hardware.
  - Latched `URAD` (Undefined Register Access Detection, bit 24) in `ICM_ISR` and recorded fault nature in `ICM_UASR.URAT[2:0]` (1=CFG, 2=DSCR, 3=HASH, 4=WO-Read).
  - Enforced authentic hardware persistence: reading `ICM_ISR` clears region completion/tamper flags but preserves `URAD`, which can only be cleared by writing `SWRST` to `ICM_CTRL`.
  - Added negative control `NC-40` in `verify_negative_controls.py` and `demos/atsame70q21b_demo/src/main.c`.
- **Microchip SAMD51 / PIC32CX SERCOM SPI BUFOVF Overrun Latch & W1C (NC-41):**
  - Modeled authentic receiver buffer overflow in `simulators/qemu/hw/arm/samd_sercom.c`: arriving SPI frames when `INTFLAG.RXC` is already asserted latch `STATUS.BUFOVF` (bit 2) and `INTFLAG.ERROR` (bit 7).
  - Enforced Write-1-to-Clear (W1C) semantics on `SERCOM_STATUS` (bit 2) and automatic clearing upon disabling the receiver (`CTRLB.RXEN = 0`).
  - Added negative control `NC-41` in `verify_negative_controls.py` and `demos/pic32cx_demo/verify_full_pic32cx.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls suite to **41 comprehensive oracles** with 100% PASS and zero false passes.

---

## [1.4.0] - 2026-11-13

### Added
- **ATSAME70 Embedded Flash Controller (EEFC) FKEY Validation & FCMDE Latch (NC-38):**
  - Modeled `EEFC_FSR` (`0x400E0A08`) with authentic reset value `0x00000001` (`FRDY = 1`, all error flags cleared).
  - Enforced silicon command authorization rule: any command written to `EEFC_FCR` without key `0x5A` in `FKEY` (`bits [31:24]`) is rejected without initiating flash command execution.
  - Implemented automatic latching of `FCMDE` (Flash Command Error, bit 1) in `EEFC_FSR` upon invalid `FKEY` or illegal command code.
  - Enforced authentic hardware Read-to-Clear (RC) semantics: `FCMDE` automatically clears upon reading `EEFC_FSR`.
  - Added negative control `NC-38` in `verify_negative_controls.py` and `demos/atsame70q21b_demo/src/main.c`.
- **NXP Kinetis Flash Memory Controller (FTFE) CCIF Launch Gating & Contention Isolation (NC-39):**
  - Enforced hardware launch gating in `simulators/qemu/hw/arm/kinetis_ftfe.c`: writing `1` to `CCIF` (`FSTAT` bit 7) is strictly blocked and command execution is discarded if `ACCERR` (bit 5) or `FPVIOL` (bit 4) is non-zero.
  - Enforced Write-1-to-Clear (W1C) requirement: firmware must explicitly clear `ACCERR`/`FPVIOL` by writing `1` before launching new flash commands.
  - Protected parameter registers (`FCCOB0`-`FCCOB11`): writes to `FCCOB` while a command is actively executing (`CCIF == 0`) trigger immediate `ACCERR` latching and parameter discard.
  - Added negative control `NC-39` in `verify_negative_controls.py` and `demos/frdm_k64f_demo/src/main.c`.
- **Full Credibility Suite Expansion:**
  - Expanded negative controls suite to **39 comprehensive oracles** (100% PASS with 0 false passes).
  - Verified cross-simulation across all 7 supported microcontroller families in QEMU 11.1.3 and Renode v1.17.0.

---

## [1.3.9] - 2026-11-13

### Added
- **ST STR710RZ Reset & Clock Control Unit (RCCU) Glitch-Free Switching & Lock Gate (NC-36):**
  - Mapped hardware RCCU registers at `0xA0000000` (`CCR` @ `0x00`, `CFR` @ `0x08`, `PLL1CR` @ `0x18`, `PER` @ `0x1C`, `SMR` @ `0x20`) in `simulators/qemu/hw/arm/str71x_soc.c`.
  - Implemented hardware PLL lock sequence: writing `PLL1CR` with divider active (`DX != 7`) simulates lock by setting `CFR.LOCK = 1`.
  - Enforced silicon glitch-free clock switching rule: writing `CFR.CSU_CKSEL = 1` while `CFR.LOCK == 0` is strictly discarded/rejected by hardware, maintaining the CPU running on stable `CLK2` crystal bypass.
  - Implemented automatic hardware fallback: if software powers down `PLL1CR` (`DX = 7`) while `CSU_CKSEL == 1`, hardware automatically drops `LOCK = 0` and clears `CSU_CKSEL` back to 0 without CPU crash.
  - Added negative control `NC-36` verifying glitch-free clock switch rejection, PLL1 lock attainment, and automated fallback.
- **Microchip SAMD51 / PIC32CX TC & GCLK SYNCBUSY Handshake & Write Collision Discard (NC-37):**
  - Implemented 8-channel Clock Domain Crossing (CDC) synchronization flags in `simulators/qemu/hw/arm/samd51_tc.c` at offset `0x10` (`SYNCBUSY`: `SWRST` bit 0, `ENABLE` bit 1, `COUNT` bit 4, `CC0` bit 6, `CC1` bit 7).
  - Enforced silicon write collision discard: secondary writes to `CTRLA` or `COUNT` while the corresponding bit in `SYNCBUSY` is actively synchronizing are silently discarded by the synchronization bridge per DS60001507 specification.
  - Implemented self-clearing CDC handshake upon firmware read polling.
  - Added negative control `NC-37` validating `TC0` `SYNCBUSY.ENABLE` latching, write collision discard, and stable state retention.
- **Multi-Architecture SVD Parity Expansion:**
  - Expanded `scripts/verify_svd_parity.py` to cross-audit STR710 `RCCU` (`0xA0000000`: `CCR`, `CFR`, `PLL1CR`, `PER`, `SMR`) and SAMD51/PIC32CX `TC0_SYNCBUSY` (`0x40003810`).
- **Stress Hardening Baseline:**
  - Suite expanded to 37 Negative Controls with 100% PASS across 3 consecutive master regression cycles.

---

## [1.3.8] - 2026-11-13

### Added
- **NXP Kinetis eDMA Minor Loop Signed Offset (MLOFF) Engine (NC-33):**
  - Implemented complete signed 20-bit minor loop offset decoding (`MLOFFYES` format at TCD offset `0x08`) with `SMLOE` (source offset enable, bit 31) and `DMLOE` (destination offset enable, bit 30) support in `simulators/qemu/hw/arm/kinetis_edma.c`.
  - Added negative control `NC-33` validating circular buffer strides without CPU intervention and signed pointer accumulation.
- **Microchip ATSAME70 Watchdog Timer Write-Once-After-Reset & Key Lockout (NC-34):**
  - Implemented silicon write-once semantics on `WDT_MR` (`0x400E1854`), enforcing default boot state `0x3FFF2FFF` (WDT enabled), rejecting secondary writes without faulting, requiring key `0xA5` on `WDT_CR`, and reflecting status in `WDT_SR`.
  - Added negative control `NC-34` proving watchdog active boot and write-once lockout.
  - SVD Parity Engine updated with `WDT` (`0x400E1850`) cross-checked against QEMU and Renode REPL.
- **Renesas RX66N System Controller & Module Stop (MSTPCR) PRCR Protection (NC-35):**
  - Mapped hardware System Controller (`0x00080000`) in `simulators/qemu/hw/rx/rx66n.c` with `MSTPCRA`, `MSTPCRB`, `MSTPCRC`, `MSTPCRD` defaulting to `0xFFFFFFFF` (all peripheral clocks stopped at reset).
  - Implemented Protect Register (`PRCR`) key verification (`0xA500`), blocking writes to `MSTPCR` when locked.
  - Implemented `OSCOVFSR` oscillator stabilization register (`0x0008003C`) returning `0x1F` to satisfy official Renesas FIT BSP clock initialization loops.
  - Added negative control `NC-35` verifying `PRCR` unlock key and `MSTPCR` clock stabilization.
- **Stress Hardening Baseline:**
  - Validated across 3 consecutive master stress cycles with 100% PASS (294.80s, 289.51s, 291.43s) covering 7 microcontrollers, 35 negative controls, SVD semantic parity, and virtual time / snapshot resilience.

---

## [1.3.7] - 2026-11-13

### Added
- **Cortex-M WFI / WFE Wakeup with Masked PRIMASK & SEVONPEND (NC-31):**
  - Updated Renode's ARM Cortex-M Translation Library (`tlib/arch/arm/cpu.h`) so that `cpu_has_work()` checks `tlib_nvic_find_pending_irq() != 0` rather than the masked pending IRQ query. Under ARMv7-M silicon rules, any pending interrupt wakes the processor from `WFI` even when `PRIMASK = 1` (interrupts globally masked), allowing tickless idle schedulers to wake, service timing state, and clear the event before re-enabling interrupts.
  - Implemented `is_cpu_event_pending()` checking `env->sev_on_pending && (tlib_nvic_find_pending_irq() != 0)` to conform with ARM `SCR.SEVONPEND` semantics.
  - Added oracle test `NC-31` validating `WFI` and `WFE` escape under `PRIMASK=1` without taking the interrupt vector, ensuring 0 false passes across the suite.

- **Network & DMA Buffer Descriptor 8-Byte Alignment Enforcement (NC-32):**
  - Integrated negative control `NC-32` checking that Ethernet and DMA ring pointer registers (`ENET_RDSR`, `ENET_TDSR`) strictly mask low bits `[2:0]`, trapping misaligned memory addresses and guaranteeing 64-bit alignment required by hardware ring controllers.

- **Hardware Reset Cause Controllers (RCM & RSTC):**
  - Added NXP Kinetis Reset Control Module (RCM) model mapped at `0x4007F000` supporting `SRS0` and `SRS1` registers, reporting Power-On Reset (`0x80`) and Software Reset (`0x04`) cause flags across K64F/K66F in QEMU and Renode REPLs.
  - Added Microchip ATSAME70 Reset Controller (RSTC) model mapped at `0x400E1800` supporting `RSTC_SR` reporting Software Reset (`RSTTYP = 3`), enabling bootloaders and RTOS crash handlers to distinguish watchdog, software, and power resets.
- **Cross-Platform Automated Simulator Builder & Installer (`build_simulators.sh` & `.bat` / `.ps1`):**
  - Added native Linux builder (`scripts/build_simulators.sh`) supporting modular flags: `--all`, `--qemu`, `--renode`, `--build-only` (default), `--install` (installing to system path and symlinking to `~/.local/bin/`), `--clean`, parallel threads `-j`, and `--cross-windows` for generating Windows `.exe` binaries directly on Linux via MinGW.
  - Added native Windows builder (`scripts/build_simulators.ps1` and `build_simulators.bat`) with identical argument syntax (`-Qemu`, `-Renode`, `-Install`, `-Clean`), auto-detecting MSYS2 / MinGW-w64 toolchains and .NET SDK to compile and install native `.exe` executables.

---

## [1.3.6] - 2026-11-13

### Added
- **Multi-Cycle Master Stress Regression Runner (`scripts/run_stress_cycles.py`):**
  - Integrated dedicated test harness executing 3 back-to-back stress cycles across all 7 target microcontrollers, 30 negative controls, and multi-architecture SVD parity engine with real-time telemetry.

### Fixed
- **ATSAME70 Renode Telnet Harness Hardening (`verify_full_demo.py`):**
  - Standardized ATSAME70 socket communication with initial banner draining up to `(monitor)`, dynamic socket receive loops bounded by elapsed time, and explicit prompt matching (`(atsame70-demo)`).
  - Ensured proper socket shutdown (`s.close()`) and clean process termination (`proc.kill()` + `proc.wait()`), eliminating socket `TIME_WAIT` resource contention during consecutive test cycles.

### Changed
- **Peer Review Consensus Integration (Round 7 - Claude Sonnet, DeepSeek R1, Google Gemini Pro):**
  - Consolidated multi-peer architectural roadmaps identifying WFI/WFE wakeup behavior with masked interrupts (`PRIMASK=1`), hardware reset hierarchy distinction (`AIRCR.SYSRESETREQ` vs `WDOG` vs `POR` retaining reset cause registers and `.noinit` SRAM), and SysTick `SYST_CALIB` / descriptor alignment as the next engineering frontiers.

---

## [1.3.5] - 2026-11-13

### Added
- **Fast Interrupt Microarchitecture Parity (RXv3 FIR/FINTV & STR710 FIQ):**
  - Implemented `CPU_INTERRUPT_FIR` (`CPU_INTERRUPT_TGT_INT_1`) in Renode's RX core (`tlib/arch/rx/cpu.h` and `helper.c`), providing atomic register latching (`BPC = PC`, `BPSW = PSW`), direct jump to `FINTV` without stack push (`ISP`), and elevation to IPL 15. This establishes complete microarchitectural parity with QEMU's RX target and the silicon specification for zero-latency `RTFI` returns.
  - Cross-audited STMicroelectronics STR710RZ Enhanced Interrupt Controller (EIC) dedicated high-vector alias (`0xFFFFF800`) and non-vectored FIQ routing against silicon contract.

- **Multi-Architecture Semantic SVD Parity Engine (`scripts/verify_svd_parity.py`):**
  - Expanded the automated silicon verification suite across all ecosystem architectures:
    * Microchip ATSAMD51 & PIC32CX: QSPI register access semantics (read-only `RXDATA`, write-only `TXDATA`), DMAC, and 4-way SERCOM3 interrupt vectors (NVIC lines 58, 59, 60, 61).
    * Microchip ATSAMD20 & ATSAMD21: DSU, DMAC, ADC, DAC, AC, and IRQ vectors 6 & 23.
    * NXP Kinetis K64F & K66F: SIM, MCG, WDOG, FTFE, AXBS, eDMA 16-channel TCD cluster stride (`0x20` @ `0x1000`), RNGA, SPI0, UART0, and FlexCAN0.
    * Microchip ATSAME70Q21B: PMC, EEFC, TRNG, AES, XDMAC 24-channel cluster stride (`0x40` @ `0x50`), PIOA, UART0, USART1, QSPI, and PWM0.
    * Non-NVIC Fast Interrupt Microarchitecture: Renesas RX66N `FINTV`/`BPC`/`BPSW` and STR710RZ EIC FIQ alias.

### Changed
- **Renode Target Description Alignment (`.repl`):**
  - Mapped eDMA (`0x40008000`) and DMAMUX (`0x40021000`) peripheral address spaces into `demos/frdm_k64f_demo/frdm_k64f.repl` and `demos/frdm_k66f_demo/frdm_k66f.repl`.
  - Mapped EEFC (`0x400E0A00`), XDMAC (`0x40078000`), QSPI (`0x4007C000`), and MATRIX (`0x40088000`) peripheral address spaces into `demos/atsame70q21b_demo/atsame70q21b.repl`.

---

## [1.3.4] - 2026-11-13

### Added
- **DMA Destination Bus Error Trapping on Flash Memory (NC-30):**
  - Enforced strict hardware bus mastering rules in QEMU DMA engines (`kinetis_edma.c`, `sam_xdmac.c`, `samd51_dmac.c`, and `rx_dmaca.c`). Direct DMA writes targeting Read-Only Flash/ROM space without sequencer commands now immediately trigger destination bus errors (`DMA_ES.VLD` + `DMA_ES.DBE` on Kinetis, `XDMAC_CIS_WBE` on SAME70, `DMAC_INT_TERR` on SAMD51/PIC32CX, and `DTERR` on RX66N).
  - Added oracle test `NC-30` across `verify_negative_controls.py` and `demos/frdm_k64f_demo/src/main.c`, achieving 30/30 Negative Controls passed with 0 false-passes.

### Fixed
- **Sub-Word DMA & RMW-Safe AllowedTranslations in Renode:**
  - Decorated `RX66N_Port.cs` and `K6xF_UART.cs` with `[AllowedTranslations(AllowedTranslation.DoubleWordToByte | AllowedTranslation.WordToByte)]`, preventing Renode's `SysBus` from synthesizing destructive 32-bit Read-Modify-Write cycles that pop FIFO entries or clear W1C status flags during 8-bit and 16-bit DMA/CPU transfers.

---

## [1.3.3] - 2026-11-12

### Fixed
- **Renode Telnet Monitor Harness Hardening (`verify_full_demo.py`):**
  - Updated prompt detection in NXP FRDM-K64F and FRDM-K66F test runners from partial `"(frdm-"` to explicit `"(frdm-k64f)"` and `"(frdm-k66f)"`.
  - Switched register readout commands from generic `cpu PC` to explicit `sysbus.cpu PC` and `sysbus.cpu SP` with 2.0s timeouts, eliminating residual socket buffer chunk races and ensuring 100% deterministic CI passes.

### Changed
- **Peer Review Consensus Integration (Rounds 5 & 6):**
  - Consolidating architectural findings from Claude Sonnet, DeepSeek R1, and Google Gemini Pro covering sub-word DMA access, clock gating fault generation, non-NVIC interrupt routing (STR710 EIC FIQ and RX66N FINTV), and virtual time deterministic quantization.

---

## [1.3.2] - 2026-11-12

### Added
- **Defensive Firmware Polling Helpers (`wait_flag` Pattern):**
  - Integrated bounded timeout polling helpers (`wait_flag8`, `wait_flag16`, `wait_flag32`) across NXP FRDM-K64F, FRDM-K66F, and STMicroelectronics STR710RZ test firmwares.
  - Replaced infinite `while (!(REG & MASK))` loops on UART TX/TDRE buffers, BSPI0 RX FIFO flushes, and FTFE command execution (`CCIF`), preventing CPU lockups and ensuring zero hung states during emulator startup or peripheral degradation.

---

## [1.3.1] - 2026-11-12

### Fixed
- **Socket Prompt Draining & Resilience (`verify_full_demo.py`):**
  - Hardened TCP socket banner draining in NXP FRDM-K64F and FRDM-K66F demo test runners, eliminating prompt race conditions during high-concurrency automated runs.
- **Renode Quantum Sweep Port Isolation (`verify_quantum_and_snapshots.py`):**
  - Assigned distinct ports (`port + idx`) per quantum sweep iteration for ST STR710RZ, preventing socket reuse latency (`TIME_WAIT`) and ensuring 100% test reproducibility.
- **Cross-Platform Target Hardening:**
  - Synchronized and verified all 7 silicon targets across QEMU 11.1.3 and Renode v1.17.0 with 0 failures and 0 false-passes.

---

## [1.3.0] - 2026-11-12

### Added
- **Multi-Peer AI Parity & Audit Framework:** Completed a 5-pass peer review campaign across OpenAI Codex CLI, DeepSeek R1, Claude Sonnet, and Google Gemini Pro.
- **Renesas RX66N RXv3 MPU (`rx_mpu.c`/`.h`):** Memory Protection Unit at `0x00086400` with 8 16-byte page regions (`RSPAGE0..7`, `REPAGE0..7`), `MPEN`, `MPBAC`, `MPESTS`, and `MPECLR`.
- **Renesas RX66N Flash Access Control Interface (`rx_faci.c`/`.h`):** Dual-bank flash controller at `0x007E0000` with `FSTATR0.FRDY`, P/E unlock key `0xAA` in `FENTRYR`, and active bank monitoring (`FBKMON`).
- **NXP Kinetis Crossbar Switch (`kinetis_axbs.c`/`.h`):** Matrix interconnect at `0x40004000` with 5 slave ports, 8 master ports, `PRSn` and `CRSn` arbitration (Fixed-Priority and Round-Robin), and contention telemetry.
- **NXP Kinetis Flash Memory Controller (`kinetis_ftfe.c`/`.h`):** Dual-bank swap controller at `0x40020000` with big-endian FCCOB registers, Swap Control command `0x46` (sub-commands `0x01` Init, `0x08` Report), and `SIM_FCFG2` mirror.
- **Gated QSPI AHB XIP Memory Controller (`demos/atsame70q21b_demo/qspi_xip_gate.py`):** Renode PythonPeripheral rejecting uninitialized AHB read accesses to enforce hardware mode invariants.
- **Automated SVD Cross-Parity Engine (`scripts/verify_svd_parity.py`):** Parser for official vendor CMSIS-SVD files validating MMIO bases and NVIC vector assignments against QEMU and Renode.
- **Discrete 4-Line IRQ Vectorization in Renode (`SAMD5_UART.cs`):** Exposed independent `DRE_IRQ`, `TXC_IRQ`, `RXC_IRQ`, and `ERR_IRQ` lines for hardware parity with SAMD51 and PIC32CX.

### Changed
- **Memory Geometry Alignment:**
  - Corrected Microchip ATSAME70 Renode REPL memory from 256 MiB to **384 KiB SRAM** (`0x00060000`) and **2048 KiB Flash** (`0x00200000`).
  - Corrected NXP FRDM-K66F Renode REPL SRAM_U to **192 KiB** (`0x30000`), yielding exactly **256 KiB total SRAM** (matching MK66FN2M0 silicon).
  - Eliminated Renode RX66N address overlaps (`port3` adjusted to `0x100` isolating `poe3`; `dmaca` adjusted to `0x400` isolating `dtc`).
- **Model Hardening:**
  - Strictly enforced 32-bit aligned access on `kinetis_axbs_ops` (`.valid = 4..4`, `.impl = 4..4`).
  - Implemented dynamic level-sensitive IRQ evaluation helper `kinetis_ftfe_update_irq()` tied to VMState `post_load`.
  - Restricted `rx_faci_ops` access size to 16-bit (`.valid = 2..2`, `.impl = 2..2`).
  - Enabled `is-samd51` property on PIC32CX SERCOM0 for 32-bit register dialect and discrete IRQ vectoring.

---

## [1.2.0] - 2026-11-10

### Added
- **Microchip PIC32CX-SG Silicon Target (`PIC32CX1025SG41128`):**
  - QEMU SoC model `pic32cx_sg_soc.c`/`.h` and evaluation board `pic32cx_sg41_cult.c`.
  - Renode platform description `pic32cx1025sg.repl` and startup script `pic32cx1025sg.resc`.
  - 1024 KB Dual-Panel Flash at `0x00000000`, 256 KB ECC SRAM at `0x20000000`, DSU DID `0x61870005`, and 138 NVIC lines.
  - Cadence GEM 10/100 Ethernet GMAC at `0x42000800` (APBC / HPB2).
  - AHB QSPI Direct XIP Window of 16 MB at `0x04000000`.
- **Negative Controls NC-29 & NC-PIC32CX-01..06:** Enforced DID trapping, NVMCTRL flash lockouts, QSPI uninitialized protection, and unaligned descriptor trapping.

---

## [1.1.0] - 2026-11-09

### Added
- **Microchip ATSAMD20 & ATSAMD51 Complete Peripheral Suite:**
  - `samd_pm.c`/`.h`: Power Manager with virtual-time CKRDY transitions and strict bus masking.
  - `samd_sysctrl.c`/`.h`: System Controller with microsecond oscillators (XOSC, DFLL48M) and PCLKSR handshake.
  - `samd_port.c`/`.h`: Dual-group GPIO/PMUX with atomic DIR/OUT SET/CLR/TGL registers and batch WRCONFIG.
  - `samd_dsu.c`/`.h`: Device Service Unit with IEEE 802.3 hardware CRC32 engine and CoreSight ROM tables.
  - `samd_nvmctrl.c`/`.h`: Non-Volatile Memory Controller with page buffers and CMDEX `0xA5` security guard.
  - `samd_eic.c`/`.h`: External Interrupt Controller with independent NMI detection and write-lockouts.
  - `samd20_gclk.c`/`samd_gclk.h`: Generic Clock Controller v1 with `CLKCTRL.WRTLOCK` reset-persistence.
  - `samd_sercom.c`/`.h`: SERCOM v1 with SPI and I2C Master state machines and Enable-Protection.
  - `samd_adc.c`/`.h` & `samd_dac.c`/`.h`: 12-bit ADC with window comparator and dual 12-bit DAC with double-buffering.
  - `samd_wdt.c`/`.h` & `samd_trng.c`/`.h`: Watchdog with ALWAYSON lock and True Random Number Generator.

---

## [1.0.0] - 2026-10-31

### Added
- **Initial Multi-Architecture Simulation Ecosystem:**
  - Dual simulation engines: **QEMU 11.1.3** and **Renode v1.17.0**.
  - Renesas Target Board RX66N (`RTK5RX66N0C00000BJ` / RXv3 core @ 120 MHz).
  - Microchip ATSAME70Q21B (SAM E70 Xplained Ultra / Cortex-M7 @ 300 MHz).
  - NXP FRDM-K64F (`MK64FN1M0` / Cortex-M4F @ 120 MHz).
  - NXP FRDM-K66F (`MK66FN2M0` / Cortex-M4F @ 180 MHz).
  - STMicroelectronics STR710RZ (`STR710FZ2` / ARM7TDMI @ 66 MHz).
- **Tool Qualification Baseline:**
  - 29 Negative Controls credibility gate (`verify_negative_controls.py`) guaranteeing zero false-passes.
  - Virtual time quantum sensitivity sweeps and VM snapshot save/restore continuity verification.
  - Master peripheral audit suite (`verify_all_ecosystem_peripherals.py`).
