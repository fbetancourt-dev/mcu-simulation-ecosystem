/*
 * NXP Kinetis Secured Digital Host Controller (SDHC) Model for QEMU
 *
 * Datasheet: K64 Sub-Family Reference Manual (K64P144M120SF5RM) Chapter 49
 *
 * Copyright (c) 2026 Francisco Betancourt & Antigravity
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_ARM_KINETIS_SDHC_H
#define HW_ARM_KINETIS_SDHC_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_KINETIS_SDHC "kinetis-sdhc"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisSDHCState, KINETIS_SDHC)

struct KinetisSDHCState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;

    uint32_t dsaddr;
    uint32_t blkattr;
    uint32_t cmdarg;
    uint32_t xfertyp;
    uint32_t cmdrsp[4];
    uint32_t prsstat;
    uint32_t proctl;
    uint32_t sysctl;
    uint32_t irqstat;
    uint32_t irqstaten;
    uint32_t irqsigen;
    uint32_t ac12err;
    uint32_t htcapblt;
    uint32_t wml;

    /* Internal FIFO buffer (128 words = 512 bytes) */
    uint32_t datport_fifo[128];
    uint16_t fifo_head;
    uint16_t fifo_tail;
    uint16_t fifo_count;

    char *name;
};

#endif
