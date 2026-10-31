/*
 * Renesas RX66N 12-bit D/A Converter (DA) & 12-bit A/D Converter (S12ADFA)
 *
 * Hardware Manual: RX66N Group User's Manual: Hardware (R01UH0852EJ)
 * Chapter 39: 12-Bit D/A Converter (DA)
 * Chapter 40: 12-Bit A/D Converter (S12ADFA)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_RX_RX_ANALOG_H
#define HW_RX_RX_ANALOG_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

/* -------------------------------------------------------------------------- */
/* 12-Bit D/A Converter (DA)                                                  */
/* -------------------------------------------------------------------------- */
#define TYPE_RX_DAC "rx-dac"
OBJECT_DECLARE_SIMPLE_TYPE(RxDACState, RX_DAC)

struct RxDACState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;

    uint16_t dadr0;     /* 0x00: D/A Data Register 0 */
    uint16_t dadr1;     /* 0x02: D/A Data Register 1 */
    uint8_t  dacr;      /* 0x04: D/A Control Register */
    uint8_t  dadpr;     /* 0x05: D/A Data Placement Register */
    uint8_t  daadscr;   /* 0x06: D/A A/D Synchronous Conversion Register */
};

/* -------------------------------------------------------------------------- */
/* 12-Bit A/D Converter (S12ADFA)                                             */
/* -------------------------------------------------------------------------- */
#define TYPE_RX_S12AD "rx-s12ad"
OBJECT_DECLARE_SIMPLE_TYPE(RxS12ADState, RX_S12AD)

struct RxS12ADState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;       /* S12ADI0 interrupt */

    uint16_t adcsr;     /* 0x00: A/D Control Status Register */
    uint16_t adansa0;   /* 0x04: A/D Channel Select Register A0 */
    uint16_t adansa1;   /* 0x06: A/D Channel Select Register A1 */
    uint16_t adads0;    /* 0x08: Value Addition Channel Select Register 0 */
    uint8_t  adadc;     /* 0x0C: Addition Count Select Register */
    uint16_t adcer;     /* 0x0E: A/D Control Extended Register */
    uint16_t addr[16];  /* 0x20 - 0x3E: A/D Data Registers 0-15 */
};

#endif /* HW_RX_RX_ANALOG_H */
