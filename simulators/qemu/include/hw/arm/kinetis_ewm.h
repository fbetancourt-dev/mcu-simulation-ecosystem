/*
 * NXP Kinetis EWM (External Watchdog Monitor)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_ARM_KINETIS_EWM_H
#define HW_ARM_KINETIS_EWM_H

#include "hw/core/sysbus.h"
#include "qemu/timer.h"
#include "qom/object.h"

#define TYPE_KINETIS_EWM "kinetis-ewm"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisEwmState, KINETIS_EWM)

/* EWM Register Offsets (Base: 0x40061000) */
#define KINETIS_EWM_CTRL           0x00  /* Control Register */
#define KINETIS_EWM_SERV           0x01  /* Service Register */
#define KINETIS_EWM_CMPL           0x02  /* Compare Low Register */
#define KINETIS_EWM_CMPH           0x03  /* Compare High Register */
#define KINETIS_EWM_CLKCTRL        0x04  /* Clock Control / Prescaler Register */

/* EWM_CTRL Bits */
#define EWM_CTRL_EWMEN             (1U << 0)  /* EWM Enable (write-once to 1) */
#define EWM_CTRL_ASSIN             (1U << 1)  /* EWM_in Assertion state (write-once) */
#define EWM_CTRL_IEN               (1U << 2)  /* Interrupt Enable (read/write) */
#define EWM_CTRL_INTEN             (1U << 3)  /* Input Enable (write-once) */

struct KinetisEwmState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq;
    qemu_irq fault_out;

    QEMUTimer *timer;

    uint8_t ctrl;
    uint8_t cmpl;
    uint8_t cmph;
    uint8_t clkprescaler;

    bool ctrl_locked;
    bool cmpl_locked;
    bool cmph_locked;

    uint8_t serv_state;
    uint8_t counter;
    bool fault_latched;
};

#endif
