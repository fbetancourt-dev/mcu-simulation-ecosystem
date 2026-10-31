/*
 * NXP Kinetis RNGA (Random Number Generator Accelerator) & CRC Engine
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_ARM_KINETIS_CRYPTO_H
#define HW_ARM_KINETIS_CRYPTO_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_KINETIS_RNGA "kinetis-rnga"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisRngaState, KINETIS_RNGA)

#define TYPE_KINETIS_CRC "kinetis-crc"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisCrcState, KINETIS_CRC)

/* RNGA Register Offsets (Base: 0x40029000) */
#define KINETIS_RNGA_CR     0x00  /* Control Register */
#define KINETIS_RNGA_SR     0x04  /* Status Register */
#define KINETIS_RNGA_ER     0x08  /* Entropy Register */
#define KINETIS_RNGA_OR     0x0C  /* Output Register */

/* RNGA Control Register (CR) Bits */
#define RNGA_CR_GO          (1U << 0)
#define RNGA_CR_HA          (1U << 1)
#define RNGA_CR_INTM        (1U << 2)
#define RNGA_CR_CLRI        (1U << 3)
#define RNGA_CR_SLP         (1U << 4)

/* RNGA Status Register (SR) Bits */
#define RNGA_SR_SECV        (1U << 0)
#define RNGA_SR_LVR         (1U << 1)
#define RNGA_SR_ORU         (1U << 2)
#define RNGA_SR_ERRI        (1U << 3)
#define RNGA_SR_SLP         (1U << 4)
#define RNGA_SR_OREG_LVL_SHIFT 8
#define RNGA_SR_OREG_LVL_MASK  (0xFFU << RNGA_SR_OREG_LVL_SHIFT)

struct KinetisRngaState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq;

    uint32_t cr;
    uint32_t sr;
    uint32_t seed;
    uint32_t fifo[16];
    uint32_t fifo_head;
    uint32_t fifo_count;
    bool clock_gated;
};

/* CRC Register Offsets (Base: 0x40032000) */
#define KINETIS_CRC_DATA    0x00  /* CRC Data Register (DATA / DATAL / DATAH) */
#define KINETIS_CRC_GPOLY   0x04  /* CRC Polynomial Register */
#define KINETIS_CRC_CTRL    0x08  /* CRC Control Register */

/* CRC Control Register (CTRL) Bits */
#define CRC_CTRL_TCRC       (1U << 24)  /* 0=16-bit CRC, 1=32-bit CRC */
#define CRC_CTRL_WAS        (1U << 25)  /* Write CRC Data Register as Seed */
#define CRC_CTRL_FXOR       (1U << 26)  /* Complement Read of CRC Data */
#define CRC_CTRL_TOTR_SHIFT 28          /* Type of Transpose for Read */
#define CRC_CTRL_TOTR_MASK  (3U << CRC_CTRL_TOTR_SHIFT)
#define CRC_CTRL_TOT_SHIFT  30          /* Type of Transpose for Write */
#define CRC_CTRL_TOT_MASK   (3U << CRC_CTRL_TOT_SHIFT)

struct KinetisCrcState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;

    uint32_t data;
    uint32_t gpoly;
    uint32_t ctrl;
};

#endif
