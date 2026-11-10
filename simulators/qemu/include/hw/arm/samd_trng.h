/*
 * Microchip SAM D51 True Random Number Generator (TRNG) Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD_TRNG_H
#define HW_ARM_SAMD_TRNG_H

#include "hw/core/sysbus.h"
#include "qemu/timer.h"
#include "qom/object.h"

#define TYPE_SAMD_TRNG "samd-trng"
OBJECT_DECLARE_SIMPLE_TYPE(SAMDTrngState, SAMD_TRNG)

/* Register Offsets per ATSAMD51P19A SVD */
#define SAMD_TRNG_CTRLA       0x00
#define SAMD_TRNG_EVCTRL      0x04
#define SAMD_TRNG_INTENCLR    0x08
#define SAMD_TRNG_INTENSET    0x09
#define SAMD_TRNG_INTFLAG     0x0A
#define SAMD_TRNG_DATA        0x20

#define SAMD_TRNG_CTRLA_ENABLE   (1U << 1)
#define SAMD_TRNG_INT_DATARDY    (1U << 0)

struct SAMDTrngState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;
    qemu_irq datardyeo;
    QEMUTimer *timer;

    /* Registers */
    uint8_t ctrla;
    uint8_t evctrl;
    uint8_t inten;
    uint8_t intflag;
    uint32_t data;

    uint32_t rng_state;
};

#endif /* HW_ARM_SAMD_TRNG_H */
