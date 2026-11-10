/*
 * Microchip SAMD Generic Clock Controller (GCLK) Models
 *
 * Implements:
 * - SAMD20 GCLK v1 (Indirect ID-indexed registers)
 * - SAMD51 GCLK v2 (Direct flat array registers)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD_GCLK_H
#define HW_ARM_SAMD_GCLK_H

#include "hw/core/sysbus.h"
#include "hw/core/clock.h"
#include "hw/core/qdev-clock.h"
#include "qom/object.h"

#define TYPE_SAMD20_GCLK "samd20-gclk"
OBJECT_DECLARE_SIMPLE_TYPE(SAMD20GCLKState, SAMD20_GCLK)

#define TYPE_SAMD51_GCLK "samd51-gclk"
OBJECT_DECLARE_SIMPLE_TYPE(SAMD51GCLKState, SAMD51_GCLK)

#define SAMD20_GCLK_GEN_SLOTS   8
#define SAMD20_GCLK_CH_SLOTS    32

#define SAMD51_GCLK_NUM_GEN     12
#define SAMD51_GCLK_NUM_CH      48

/* GCLK v1 (SAMD20) */
struct SAMD20GCLKState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;

    Clock *pclk;                     /* APB bus clock */
    Clock *gen_in;                   /* Main input oscillator (e.g. 48MHz/8MHz) */
    Clock *channel_out[SAMD20_GCLK_CH_SLOTS];

    /* Registers */
    uint8_t ctrl;
    uint8_t status;
    uint16_t clkctrl[SAMD20_GCLK_CH_SLOTS];
    uint32_t genctrl[SAMD20_GCLK_GEN_SLOTS];
    uint32_t gendiv[SAMD20_GCLK_GEN_SLOTS];

    /* Latched read IDs */
    uint8_t clkctrl_id;
    uint8_t genctrl_id;
    uint8_t gendiv_id;

    /* Silicon Lockout & Write Protection */
    uint32_t wrtlock_mask;          /* Bitmask of locked channels (CLKCTRL.WRTLOCK bit 15) */
    bool lockout_violation;         /* Flag for negative controls gate */
};

/* GCLK v2 (SAMD51) */
struct SAMD51GCLKState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;

    Clock *pclk;                     /* APB bus clock */
    Clock *gen_in;                   /* Main root clock input (120MHz) */
    Clock *channel_out[SAMD51_GCLK_NUM_CH];

    /* Registers */
    uint8_t ctrla;
    uint32_t syncbusy;
    uint32_t genctrl[SAMD51_GCLK_NUM_GEN];
    uint32_t pchctrl[SAMD51_GCLK_NUM_CH];
};

#endif /* HW_ARM_SAMD_GCLK_H */
