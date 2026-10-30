/*
 * Renesas RX Family Port (GPIO) Registers
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_RX_PORT_H
#define HW_RX_PORT_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_RX_PORT "rx-port"
OBJECT_DECLARE_SIMPLE_TYPE(RXPortState, RX_PORT)

#define RX_NUM_PORTS 32

struct RXPortState {
    SysBusDevice parent_obj;

    MemoryRegion memory;
    uint8_t pdr[RX_NUM_PORTS];
    uint8_t podr[RX_NUM_PORTS];
    uint8_t pidr[RX_NUM_PORTS];
    uint8_t pmr[RX_NUM_PORTS];
};

#endif
