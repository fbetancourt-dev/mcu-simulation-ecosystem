/*
 * NXP Kinetis Enhanced Direct Memory Access (eDMA) Controller for QEMU
 *
 * Supports 16 Channels with Transfer Control Descriptors (TCDs)
 * Autonomous memory-to-memory and peripheral transfers
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_KINETIS_EDMA_H
#define HW_ARM_KINETIS_EDMA_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_KINETIS_EDMA "kinetis-edma"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisEDMAState, KINETIS_EDMA)

#define KINETIS_EDMA_NUM_CHANNELS 16

/* TCD Definition (32 bytes per channel) */
typedef struct KinetisEDMATCD {
    uint32_t saddr;         /* Source Address */
    int16_t  soff;          /* Source Offset */
    uint16_t attr;          /* Transfer Attributes */
    uint32_t nbytes;        /* Minor Byte Transfer Count */
    int32_t  slast;         /* Last Source Address Adjustment */
    uint32_t daddr;         /* Destination Address */
    int16_t  doff;          /* Destination Offset */
    uint16_t citer;         /* Current Major Iteration Count */
    int32_t  dlast_sga;     /* Last Destination Address Adjustment / Scatter Gather */
    uint16_t csr;           /* Control and Status Register */
    uint16_t biter;         /* Beginning Major Iteration Count */
} KinetisEDMATCD;

struct KinetisEDMAState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq[KINETIS_EDMA_NUM_CHANNELS];
    qemu_irq irq_err;

    /* Control Registers */
    uint32_t cr;            /* Control Register */
    uint32_t es;            /* Error Status Register */
    uint32_t erq;           /* Enable Request Register */
    uint32_t eei;           /* Enable Error Interrupt Register */
    uint32_t int_status;    /* Interrupt Request Status (INT) */
    uint32_t err_status;    /* Error Status (ERR) */
    uint32_t hrs;           /* Hardware Request Status (HRS) */

    /* 16 Transfer Control Descriptors (TCDs) */
    KinetisEDMATCD tcd[KINETIS_EDMA_NUM_CHANNELS];
};

#endif
