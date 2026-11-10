/*
 * Microchip ATSAMD20/SAMD21 Device Service Unit (DSU) Peripheral Model
 *
 * Copyright (c) 2026 Antigravity Embedded Systems
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#ifndef HW_ARM_SAMD_DSU_H
#define HW_ARM_SAMD_DSU_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAMD_DSU "samd-dsu"
OBJECT_DECLARE_SIMPLE_TYPE(SAMDDSUState, SAMD_DSU)

/* DSU Register Offsets */
#define SAMD_DSU_CTRL       0x00
#define SAMD_DSU_STATUSA    0x01
#define SAMD_DSU_STATUSB    0x02
#define SAMD_DSU_ADDR       0x04
#define SAMD_DSU_LENGTH     0x08
#define SAMD_DSU_DATA       0x0C
#define SAMD_DSU_DCC0       0x10
#define SAMD_DSU_DCC1       0x14
#define SAMD_DSU_DID        0x18

/* CoreSight ROM Table Offsets */
#define SAMD_DSU_ENTRY0     0x1000
#define SAMD_DSU_ENTRY1     0x1004
#define SAMD_DSU_END        0x1008
#define SAMD_DSU_MEMTYPE    0x1FCC
#define SAMD_DSU_PID4       0x1FD0
#define SAMD_DSU_PID0       0x1FE0
#define SAMD_DSU_PID1       0x1FE4
#define SAMD_DSU_PID2       0x1FE8
#define SAMD_DSU_PID3       0x1FEC
#define SAMD_DSU_CID0       0x1FF0
#define SAMD_DSU_CID1       0x1FF4
#define SAMD_DSU_CID2       0x1FF8
#define SAMD_DSU_CID3       0x1FFC

/* Bitmasks */
#define SAMD_DSU_CTRL_SWRST (1U << 0)
#define SAMD_DSU_CTRL_CRC   (1U << 2)
#define SAMD_DSU_CTRL_MBIST (1U << 3)
#define SAMD_DSU_CTRL_CE    (1U << 4)

#define SAMD_DSU_STATUSA_DONE    (1U << 0)
#define SAMD_DSU_STATUSA_CRSTEXT (1U << 1)
#define SAMD_DSU_STATUSA_BERR    (1U << 2)
#define SAMD_DSU_STATUSA_FAIL    (1U << 3)
#define SAMD_DSU_STATUSA_PERR    (1U << 4)
#define SAMD_DSU_STATUSA_MASK    0x1FU

#define SAMD_DSU_STATUSB_PROT    (1U << 0)
#define SAMD_DSU_STATUSB_DBGPRES (1U << 1)
#define SAMD_DSU_STATUSB_DCCD0   (1U << 2)
#define SAMD_DSU_STATUSB_DCCD1   (1U << 3)
#define SAMD_DSU_STATUSB_HPE     (1U << 4)
#define SAMD_DSU_STATUSB_RESET   0x10U

struct SAMDDSUState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    MemoryRegion *as_mr; /* System memory address space for CRC engine reads */

    /* Registers & Internal State */
    uint8_t statusa;
    uint8_t statusb;
    bool busy;
    uint32_t addr;
    uint32_t length;
    uint32_t data;
    uint32_t dcc[2];
    uint32_t did;
};

#endif /* HW_ARM_SAMD_DSU_H */
