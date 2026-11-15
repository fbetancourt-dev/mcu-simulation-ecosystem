/*
 * Microchip SAMD51 / PIC32CX Advanced Encryption Standard (AES) Controller
 *
 * Datasheet: Microchip SAMD51 Family Data Sheet DS60001507 §38
 * Datasheet: Microchip PIC32CX-SG41 Family Data Sheet DS60001715
 *
 * Copyright (c) 2026 Francisco Betancourt / Antigravity
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_ARM_SAMD_AES_H
#define HW_ARM_SAMD_AES_H

#include "hw/core/sysbus.h"
#include "qom/object.h"
#include "crypto/aes.h"

#define TYPE_SAMD_AES "samd-aes"
OBJECT_DECLARE_SIMPLE_TYPE(SamdAESState, SAMD_AES)

#define SAMD_AES_REG_SIZE 0x88

struct SamdAESState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq;

    /* Registers */
    uint32_t ctrla;
    uint8_t ctrlb;
    uint8_t intenset;
    uint8_t intflag;
    uint8_t databufptr;
    uint8_t dbgctrl;

    uint32_t keyword[8];
    uint32_t intvectv[4];
    uint32_t hashkey[4];
    uint32_t ghash[4];
    uint32_t ciplen;
    uint32_t randseed;

    /* Internal buffers */
    uint32_t in_data[4];
    uint32_t out_data[4];
    uint8_t indataptr;
};

#endif /* HW_ARM_SAMD_AES_H */
