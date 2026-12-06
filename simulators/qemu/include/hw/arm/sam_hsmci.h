/*
 * Microchip / Atmel SAM E70 High Speed MultiMedia Card Interface (HSMCI) Model
 *
 * Copyright (c) 2026 Francisco Betancourt
 *
 * Reference: Microchip SAM E70/S70/V70/V71 Family Data Sheet (DS60001527) Chapter 44
 */

#ifndef HW_ARM_SAM_HSMCI_H
#define HW_ARM_SAM_HSMCI_H

#include "hw/core/sysbus.h"
#include "system/block-backend.h"
#include "qom/object.h"

#define TYPE_SAM_HSMCI "sam-hsmci"
OBJECT_DECLARE_SIMPLE_TYPE(SamHsmciState, SAM_HSMCI)

/* HSMCI Register Offsets */
#define SAM_HSMCI_CR      0x00
#define SAM_HSMCI_MR      0x04
#define SAM_HSMCI_DTOR    0x08
#define SAM_HSMCI_SDCR    0x0C
#define SAM_HSMCI_ARGR    0x10
#define SAM_HSMCI_CMDR    0x14
#define SAM_HSMCI_BLKR    0x18
#define SAM_HSMCI_CSTOR   0x1C
#define SAM_HSMCI_RSPR0   0x20
#define SAM_HSMCI_RSPR1   0x24
#define SAM_HSMCI_RSPR2   0x28
#define SAM_HSMCI_RSPR3   0x2C
#define SAM_HSMCI_RDR     0x30
#define SAM_HSMCI_TDR     0x34
#define SAM_HSMCI_SR      0x40
#define SAM_HSMCI_IER     0x44
#define SAM_HSMCI_IDR     0x48
#define SAM_HSMCI_IMR     0x4C
#define SAM_HSMCI_DMA     0x50
#define SAM_HSMCI_CFG     0x54
#define SAM_HSMCI_WPMR    0xE4
#define SAM_HSMCI_WPSR    0xE8
#define SAM_HSMCI_FIFO    0x200

/* CR Bits */
#define HSMCI_CR_MCIEN    (1U << 0)
#define HSMCI_CR_MCIDIS   (1U << 1)
#define HSMCI_CR_PWSEN    (1U << 2)
#define HSMCI_CR_PWSDIS   (1U << 3)
#define HSMCI_CR_SWRST    (1U << 7)

/* SR Bits */
#define HSMCI_SR_CMDRDY   (1U << 0)
#define HSMCI_SR_RXRDY    (1U << 1)
#define HSMCI_SR_TXRDY    (1U << 2)
#define HSMCI_SR_BLKE     (1U << 3)
#define HSMCI_SR_DTIP     (1U << 4)
#define HSMCI_SR_NOTBUSY  (1U << 5)
#define HSMCI_SR_RTOE     (1U << 20)
#define HSMCI_SR_FIFOEMPTY (1U << 26)
#define HSMCI_SR_XFRDONE  (1U << 27)

#define SAM_HSMCI_SECTOR_SIZE 512

struct SamHsmciState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;

    bool enabled;
    uint32_t mr;
    uint32_t dtor;
    uint32_t sdcr;
    uint32_t argr;
    uint32_t cmdr;
    uint32_t blkr;
    uint32_t cstor;
    uint32_t rspr[4];
    uint32_t sr;
    uint32_t imr;
    uint32_t dma;
    uint32_t cfg;
    uint32_t wpmr;
    uint32_t wpsr;

    uint8_t sector_data[SAM_HSMCI_SECTOR_SIZE];
    uint32_t rx_idx;
    uint32_t tx_idx;
    bool write_pending;
    uint32_t write_lba;
    uint32_t write_op_count;
    uint32_t fault_on_write_n;
    uint32_t fault_tear_bytes;
    bool card_app_cmd;
    BlockBackend *blk;
};

#endif
