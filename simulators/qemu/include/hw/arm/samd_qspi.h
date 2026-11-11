/*
 * Microchip SAM D51 Quad SPI (QSPI) Model for QEMU
 *
 * Implements QSPI controller with SPI mode and Execute-in-Place (XIP)
 * Serial Memory Mode per ATSAMD51 DS60001507 §37.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD_QSPI_H
#define HW_ARM_SAMD_QSPI_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAMD_QSPI "samd-qspi"
OBJECT_DECLARE_SIMPLE_TYPE(SAMDQspiState, SAMD_QSPI)

/* QSPI Register Offsets per ATSAMD51P19A SVD */
#define SAMD_QSPI_CTRLA         0x00
#define SAMD_QSPI_CTRLB         0x04
#define SAMD_QSPI_BAUD          0x08
#define SAMD_QSPI_RXDATA        0x0C
#define SAMD_QSPI_TXDATA        0x10
#define SAMD_QSPI_INTENCLR      0x14
#define SAMD_QSPI_INTENSET      0x18
#define SAMD_QSPI_INTFLAG       0x1C
#define SAMD_QSPI_STATUS        0x20
#define SAMD_QSPI_INSTRADDR     0x30
#define SAMD_QSPI_INSTRCTRL     0x34
#define SAMD_QSPI_INSTRFRAME    0x38
#define SAMD_QSPI_SCRAMBCTRL    0x40
#define SAMD_QSPI_SCRAMBKEY     0x44

/* CTRLA Bits */
#define SAMD_QSPI_CTRLA_SWRST     (1U << 0)
#define SAMD_QSPI_CTRLA_ENABLE    (1U << 1)
#define SAMD_QSPI_CTRLA_LASTXFER  (1U << 24)

/* CTRLB Bits */
#define SAMD_QSPI_CTRLB_MODE_MEM  (1U << 0)
#define SAMD_QSPI_CTRLB_LOOPEN    (1U << 1)
#define SAMD_QSPI_CTRLB_WDRBT     (1U << 2)
#define SAMD_QSPI_CTRLB_SMEMREG   (1U << 3)

/* INTFLAG / INTEN Bits */
#define SAMD_QSPI_INT_RXC         (1U << 0)
#define SAMD_QSPI_INT_DRE         (1U << 1)
#define SAMD_QSPI_INT_TXC         (1U << 2)
#define SAMD_QSPI_INT_ERROR       (1U << 3)
#define SAMD_QSPI_INT_CSRISE      (1U << 8)
#define SAMD_QSPI_INT_INSTREND    (1U << 10)

/* STATUS Bits */
#define SAMD_QSPI_STATUS_ENABLE   (1U << 1)
#define SAMD_QSPI_STATUS_CSSTATUS (1U << 9)

#define SAMD_QSPI_XIP_SIZE        (16 * 1024 * 1024) /* 16 MB AHB Window */

struct SAMDQspiState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion mmio;
    MemoryRegion ahb_xip;
    qemu_irq irq;

    /* Registers */
    uint32_t ctrla;
    uint32_t ctrlb;
    uint32_t baud;
    uint16_t rxdata;
    uint16_t txdata;
    uint32_t inten;
    uint32_t intflag;
    uint32_t status;
    uint32_t instraddr;
    uint32_t instrctrl;
    uint32_t instrframe;
    uint32_t scrambctrl;
    uint32_t scrambkey;

    /* Simulated External Serial Flash Memory Backing (16 MB) */
    uint8_t *xip_flash;
    uint32_t xip_flash_size;
    bool write_lockout_violation;
};

#endif /* HW_ARM_SAMD_QSPI_H */
