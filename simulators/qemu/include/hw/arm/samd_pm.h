/*
 * Microchip SAMD PM (Power Manager) Model for QEMU
 *
 * Implements PM for ATSAMD20 / ATSAMD21:
 * - Base address: 0x40000400, Size: 0x100, IRQ 0
 * - Sleep modes (IDLE0, IDLE1, IDLE2, STANDBY)
 * - Bus clock division (CPUSEL, APBASEL, APBBSEL, APBCSEL)
 * - Peripheral clock gating (AHBMASK, APBAMASK, APBBMASK, APBCMASK)
 * - Reset Cause (RCAUSE: POR, BOD12, BOD33, EXT, WDT, SYST)
 * - Clock ready interrupt (INTFLAG.CKRDY)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD_PM_H
#define HW_ARM_SAMD_PM_H

#include "hw/core/sysbus.h"
#include "qemu/timer.h"
#include "qom/object.h"

#define TYPE_SAMD_PM "samd-pm"
OBJECT_DECLARE_SIMPLE_TYPE(SAMDPMState, SAMD_PM)

/* RCAUSE bit definitions (DS60001504 §16.8.14) */
#define SAMD_PM_RCAUSE_POR      (1 << 0)
#define SAMD_PM_RCAUSE_BOD12    (1 << 1)
#define SAMD_PM_RCAUSE_BOD33    (1 << 2)
#define SAMD_PM_RCAUSE_EXT      (1 << 4)
#define SAMD_PM_RCAUSE_WDT      (1 << 5)
#define SAMD_PM_RCAUSE_SYST     (1 << 6)

/* Reset default masks per silicon specification */
#define SAMD_PM_AHBMASK_RESET   0x0000007FU
#define SAMD_PM_APBAMASK_RESET  0x0000007FU
#define SAMD_PM_APBBMASK_RESET  0x0000000FU
#define SAMD_PM_APBCMASK_RESET  0x00010000U

/* Valid writable bitmasks per DS60001504 §16.8 (Reserved bits read as zero) */
#define SAMD_PM_AHBMASK_MASK    0x0000007FU
#define SAMD_PM_APBAMASK_MASK   0x0000007FU
#define SAMD_PM_APBBMASK_MASK   0x0000000FU
#define SAMD_PM_APBCMASK_MASK   0x00073FFDU

struct SAMDPMState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq;

    /* Registers */
    uint8_t ctrl;           /* 0x00: CTRL */
    uint8_t sleep;          /* 0x01: SLEEP */
    uint8_t extctrl;        /* 0x02: EXTCTRL */
    uint8_t cpusel;         /* 0x08: CPUSEL (bits [2:0]) */
    uint8_t apbasel;        /* 0x09: APBASEL (bits [2:0]) */
    uint8_t apbbsel;        /* 0x0A: APBBSEL (bits [2:0]) */
    uint8_t apbcsel;        /* 0x0B: APBCSEL (bits [2:0]) */

    uint32_t ahbmask;       /* 0x14: AHBMASK */
    uint32_t apbamask;      /* 0x18: APBAMASK */
    uint32_t apbbmask;      /* 0x1C: APBBMASK */
    uint32_t apbcmask;      /* 0x20: APBCMASK */

    uint8_t inten;          /* 0x34: INTENCLR / 0x35: INTENSET */
    uint8_t intflag;        /* 0x36: INTFLAG (W1C, bit 0: CKRDY) */
    uint8_t rcause;         /* 0x38: RCAUSE (RO, reset value 0x01 = POR) */

    /* Clock synchronization state per DS60001504 §16.6.2.2 */
    QEMUTimer *ckrdy_timer;
};

void samd_pm_set_rcause(SAMDPMState *s, uint8_t cause);

#endif /* HW_ARM_SAMD_PM_H */
