/*
 * Atmel / Microchip SAM E70 / S70 / V71 Quad SPI (QSPI) Controller Model
 *
 * Silicon Architecture per DS60001527 §42 and CMSIS component/qspi.h
 *
 * Base MMIO APB: 0x4007C000, Size 0x100 (256 bytes)
 * Base AHB Serial Memory (XIP): 0x80000000, Size 16 MB
 * NVIC Peripheral Interrupt ID: 43 (ID_QSPI)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAM_QSPI_H
#define HW_ARM_SAM_QSPI_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAM_QSPI "sam-qspi"
OBJECT_DECLARE_SIMPLE_TYPE(SamQspiState, SAM_QSPI)

/* Register Offsets per Microchip CMSIS component/qspi.h */
#define SAM_QSPI_CR         0x00 /* Control Register (WO) */
#define SAM_QSPI_MR         0x04 /* Mode Register (RW) */
#define SAM_QSPI_RDR        0x08 /* Receive Data Register (RO) */
#define SAM_QSPI_TDR        0x0C /* Transmit Data Register (WO) */
#define SAM_QSPI_SR         0x10 /* Status Register (RO, read-clearing events) */
#define SAM_QSPI_IER        0x14 /* Interrupt Enable Register (WO) */
#define SAM_QSPI_IDR        0x18 /* Interrupt Disable Register (WO) */
#define SAM_QSPI_IMR        0x1C /* Interrupt Mask Register (RO) */
#define SAM_QSPI_SCR        0x20 /* Serial Clock Register (RW) */
#define SAM_QSPI_IAR        0x30 /* Instruction Address Register (RW) */
#define SAM_QSPI_ICR        0x34 /* Instruction Code Register (RW) */
#define SAM_QSPI_IFR        0x38 /* Instruction Frame Register (RW) */
#define SAM_QSPI_SMR        0x40 /* Scrambling Mode Register (RW) */
#define SAM_QSPI_SKR        0x44 /* Scrambling Key Register (WO) */
#define SAM_QSPI_WPMR       0xE4 /* Write Protection Mode Register (RW) */
#define SAM_QSPI_WPSR       0xE8 /* Write Protection Status Register (RO) */
#define SAM_QSPI_VERSION    0xFC /* Version Register (RO) */

/* Bitfields: QSPI_CR */
#define SAM_QSPI_CR_QSPIEN      (1U << 0)
#define SAM_QSPI_CR_QSPIDIS     (1U << 1)
#define SAM_QSPI_CR_SWRST       (1U << 7)
#define SAM_QSPI_CR_LASTXFER    (1U << 24)

/* Bitfields: QSPI_MR */
#define SAM_QSPI_MR_SMM         (1U << 0) /* 0: SPI, 1: Serial Memory */
#define SAM_QSPI_MR_LLB         (1U << 1) /* Local Loopback Enable */
#define SAM_QSPI_MR_WDRBT       (1U << 2)

/* Bitfields: QSPI_SR */
#define SAM_QSPI_SR_RDRF        (1U << 0) /* Receive Data Register Full (cleared by reading RDR) */
#define SAM_QSPI_SR_TDRE        (1U << 1) /* Transmit Data Register Empty (cleared by writing TDR) */
#define SAM_QSPI_SR_TXEMPTY     (1U << 2) /* Transmission Registers Empty */
#define SAM_QSPI_SR_OVRES       (1U << 3) /* Overrun Error Status (cleared on read SR) */
#define SAM_QSPI_SR_CSR         (1U << 8) /* Chip Select Rise (cleared on read SR) */
#define SAM_QSPI_SR_CSS         (1U << 9) /* Chip Select Status (1: CS deasserted / inactive) */
#define SAM_QSPI_SR_INSTRE      (1U << 10)/* Instruction End Status (cleared on read SR) */
#define SAM_QSPI_SR_QSPIENS     (1U << 24)/* QSPI Enable Status */

#define SAM_QSPI_INT_MASK       0x0000070FU /* Mask for IER/IDR/IMR */
#define SAM_QSPI_SR_CLEAR_MASK  0x00000508U /* Events cleared on reading SR: OVRES, CSR, INSTRE */

/* Bitfields: QSPI_WPMR & WPSR */
#define SAM_QSPI_WPMR_WPEN      (1U << 0)
#define SAM_QSPI_WPMR_WPKEY     (0x515350U << 8) /* "QSP" Key */
#define SAM_QSPI_WPSR_WPVS      (1U << 0)

/* External Serial Flash Memory Backing (16 MB) */
#define SAM_QSPI_XIP_SIZE       (16 * 1024 * 1024)

struct SamQspiState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion mmio;
    MemoryRegion ahb_xip;
    qemu_irq irq;

    /* Registers */
    uint32_t mr;
    uint32_t rdr;
    uint32_t tdr;
    uint32_t sr;
    uint32_t imr;
    uint32_t scr;
    uint32_t iar;
    uint32_t icr;
    uint32_t ifr;
    uint32_t smr;
    uint32_t skr;
    uint32_t wpmr;
    uint32_t wpsr;

    /* 16 MB External Flash Backing Buffer */
    uint8_t *xip_flash;
    uint32_t xip_flash_size;
};

#endif /* HW_ARM_SAM_QSPI_H */
