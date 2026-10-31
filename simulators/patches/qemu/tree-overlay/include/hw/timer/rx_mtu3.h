/*
 * Renesas RX66N Multi-Function Timer Pulse Unit 3 (MTU3a) and POE3a
 *
 * Hardware Manual: RX66N Group User's Manual: Hardware (R01UH0825EJ)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_TIMER_RX_MTU3_H
#define HW_TIMER_RX_MTU3_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_RX_MTU3 "rx-mtu3"
OBJECT_DECLARE_SIMPLE_TYPE(RxMTU3State, RX_MTU3)

#define TYPE_RX_POE3 "rx-poe3"
OBJECT_DECLARE_SIMPLE_TYPE(RxPOE3State, RX_POE3)

#define RX_MTU3_NR_CHANNELS 9  /* MTU0 .. MTU8 */

typedef struct RxMTU3Channel {
    uint8_t  tcr;       /* Timer Control Register */
    uint8_t  tmdr1;     /* Timer Mode Register 1 */
    uint8_t  tiorh;     /* Timer I/O Control Register H */
    uint8_t  tiorl;     /* Timer I/O Control Register L */
    uint8_t  tier;      /* Timer Interrupt Enable Register */
    uint8_t  tsr;       /* Timer Status Register */
    uint16_t tcnt;      /* Timer Counter */
    uint16_t tgra;      /* General Register A */
    uint16_t tgrb;      /* General Register B */
    uint16_t tgrc;      /* General Register C */
    uint16_t tgrd;      /* General Register D */

    /* Virtual clock calculation */
    int64_t  epoch_ns;
    uint16_t epoch_cnt;
    bool     running;
} RxMTU3Channel;

struct RxPOE3State;

struct RxMTU3State {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq[16];

    /* Common Group A Controls */
    uint8_t  toera;     /* Timer Output Master Enable Register A (0x0008860A) */
    uint8_t  toera_eff; /* Effective PWM output enable mask post-POE3 interlock */
    uint8_t  tstra;     /* Timer Start Register A (0x00088680) */
    uint8_t  tmdr2a;    /* Timer Mode Register 2A (0x00088670) */
    uint16_t tcdr;      /* Timer Cycle Data Register */
    uint16_t tddr;      /* Timer Dead Time Data Register */

    struct RxPOE3State *poe3;
    RxMTU3Channel ch[RX_MTU3_NR_CHANNELS];
};

struct RxPOE3State {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq;

    uint16_t icsr1;
    uint16_t icsr2;
    uint16_t icsr3;
    uint16_t ocsr1;
    uint16_t ocsr2;
    uint8_t  spoer;     /* Software Port Output Enable Register */
    uint8_t  poecr1;
    uint16_t poecr2;

    /* Autonomous Hardware Fault Interlock & Pin Status */
    bool     fault_in;   /* External POE0# pin (0 = low/fault active, 1 = high/normal) */
    bool     hiz_active; /* Autonomous Hi-Z output cutoff state */
    uint8_t  fault_inj;  /* Fault injection test control */
    uint16_t mstat;      /* Port status register */

    struct RxMTU3State *mtu3;
};

#endif /* HW_TIMER_RX_MTU3_H */
