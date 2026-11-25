/*
 * Renesas Flash Access Controller Interface (FACI) Registers
 *
 * Hardware Manual: RX66N Group User's Manual: Hardware (R01UH0825EJ)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_RX_FACI_H
#define HW_RX_FACI_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_RX_FACI "rx-faci"
OBJECT_DECLARE_SIMPLE_TYPE(RXFACIState, RX_FACI)

struct RXFACIState {
    SysBusDevice parent_obj;

    MemoryRegion memory;

    uint16_t fstatr0;
    uint16_t fstatr1;
    uint16_t fentryr;
    uint16_t fprotr;
    uint16_t fbkmon;

    /* Data Flash Programming & Power-Loss Fault Injection */
    uint32_t fsaddr;
    uint32_t fdata0;
    uint32_t fdata1;
    uint8_t *dflash_data;
    uint32_t dflash_size;
    const char *backing_path;
    uint32_t write_op_count;
    uint32_t fault_on_write_n;
    uint32_t fault_tear_bytes;
};

#endif
