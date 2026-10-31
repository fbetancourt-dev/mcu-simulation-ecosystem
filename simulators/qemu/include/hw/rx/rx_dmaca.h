/*
 * Renesas RX66N Direct Memory Access Controller Activation (DMACA)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_RX_RX_DMACA_H
#define HW_RX_RX_DMACA_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_RX_DMACA "rx-dmaca"
OBJECT_DECLARE_SIMPLE_TYPE(RxDMACAState, RX_DMACA)

#define RX_DMACA_NUM_CHANNELS 8

typedef struct RxDMACAChannel {
    uint32_t dmsar;  /* Source Address */
    uint32_t dmdar;  /* Destination Address */
    uint32_t dmcra;  /* Transfer Count A (L: count, H: reload) */
    uint32_t dmcrb;  /* Transfer Count B */
    uint16_t dmtmd;  /* Transfer Mode (SZ: size, MD: mode) */
    uint8_t  dmint;  /* Interrupt Setting */
    uint16_t dmamd;  /* Address Mode (SM: src mode, DM: dst mode) */
    uint32_t dmofr;  /* Offset Register */
    uint8_t  dmcnt;  /* Activation Control (DTE: enable) */
    uint8_t  dmreq;  /* Software Start (SWREQ) */
    uint8_t  dmsts;  /* Status (ACT, DTIF) */
} RxDMACAChannel;

struct RxDMACAState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq[RX_DMACA_NUM_CHANNELS];

    uint8_t dmast; /* Module Activation (DMST) */

    RxDMACAChannel ch[RX_DMACA_NUM_CHANNELS];
};

#endif /* HW_RX_RX_DMACA_H */
