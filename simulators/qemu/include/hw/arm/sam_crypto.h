/*
 * Microchip ATSAME70 True Random Number Generator (TRNG) &
 * Advanced Encryption Standard (AES) Hardware Accelerators
 *
 * Datasheet: SAM E70/S70/V70/V71 Family Data Sheet (DS60001527)
 * Chapter 42: Advanced Encryption Standard (AES)
 * Chapter 44: True Random Number Generator (TRNG)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_ARM_SAM_CRYPTO_H
#define HW_ARM_SAM_CRYPTO_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

/* -------------------------------------------------------------------------- */
/* True Random Number Generator (TRNG @ 0x40070000)                           */
/* -------------------------------------------------------------------------- */
#define TYPE_SAM_TRNG "sam-trng"
OBJECT_DECLARE_SIMPLE_TYPE(SamTRNGState, SAM_TRNG)

struct SamTRNGState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;

    uint32_t cr;
    uint32_t mr;
    uint32_t emr;
    uint32_t ier;
    uint32_t idr;
    uint32_t imr;
    uint32_t isr;
    uint32_t odata;
    uint32_t rng_state;
};

/* -------------------------------------------------------------------------- */
/* Advanced Encryption Standard (AES @ 0x4006C000)                            */
/* -------------------------------------------------------------------------- */
#define TYPE_SAM_AES "sam-aes"
OBJECT_DECLARE_SIMPLE_TYPE(SamAESState, SAM_AES)

struct SamAESState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;

    uint32_t cr;
    uint32_t mr;
    uint32_t emr;
    uint32_t ier;
    uint32_t idr;
    uint32_t imr;
    uint32_t isr;
    uint32_t key[8];
    uint32_t idatar[4];
    uint32_t smod2_idx;
    uint32_t odatar[4];
    uint32_t ivr[4];
    uint32_t aadlenr;
    uint32_t clenr;
    uint32_t ghashr[4];
    uint32_t tagr[4];
    uint32_t ctrr;
    uint32_t gcmhr[4];
    uint8_t  input_idx;
    bool     output_valid;
};

#endif /* HW_ARM_SAM_CRYPTO_H */
