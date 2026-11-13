/*
 * Renesas RXv3 Memory Protection Unit (MPU) Registers
 *
 * Hardware Manual: RX66N Group User's Manual: Hardware (R01UH0825EJ)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_RX_MPU_H
#define HW_RX_MPU_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_RX_MPU "rx-mpu"
OBJECT_DECLARE_SIMPLE_TYPE(RXMPUState, RX_MPU)

#define RX_MPU_NUM_REGIONS 8

struct RXMPUState {
    SysBusDevice parent_obj;

    MemoryRegion memory;

    uint32_t rspage[RX_MPU_NUM_REGIONS];
    uint32_t repage[RX_MPU_NUM_REGIONS];

    uint32_t mpen;
    uint32_t mpbac;
    uint32_t mpests;
    uint32_t mpdea;
    uint32_t mpsa;
};

#endif
