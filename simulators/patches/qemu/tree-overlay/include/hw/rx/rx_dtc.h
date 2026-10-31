/*
 * Renesas RX66N / RX65N Data Transfer Controller (DTC)
 *
 * Implements:
 *  - Base address 0x00082400 (DTCCR, DTCVBR, DTCADMOD, DTCST, DTCSTS)
 *  - Vector table indexing in RAM from DTCVBR
 *  - Transfer Information block parsing (MRA/MRB, SAR, DAR, CRA, CRB)
 *  - Autonomous peripheral activation & memory-to-memory chaining
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_RX_RX_DTC_H
#define HW_RX_RX_DTC_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_RX_DTC "rx-dtc"
OBJECT_DECLARE_SIMPLE_TYPE(RxDTCState, RX_DTC)

/* Register Offsets (Base: 0x00082400) */
#define RX_DTC_DTCCR     0x00  /* DTC Control Register (8-bit) */
#define RX_DTC_DTCVBR    0x04  /* DTC Vector Base Register (32-bit) */
#define RX_DTC_DTCADMOD  0x08  /* DTC Address Mode Register (8-bit) */
#define RX_DTC_DTCST     0x0C  /* DTC Module Start Register (8-bit) */
#define RX_DTC_DTCSTS    0x0E  /* DTC Status Register (16-bit) */

struct RxDTCState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;

    uint8_t dtccr;
    uint32_t dtcvbr;
    uint8_t dtcadmod;
    uint8_t dtcst;
    uint16_t dtcsts;
};

/* Trigger DTC transfer for specific vector number */
void rx_dtc_trigger_vector(RxDTCState *s, uint8_t vector_num);

#endif
