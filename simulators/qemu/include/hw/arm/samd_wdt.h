/*
 * Microchip SAMD Watchdog Timer (WDT) Model for QEMU
 *
 * Implements WDT for ATSAMD20 / ATSAMD21:
 * - Base address: 0x40001000, Size: 0x10, IRQ 2
 * - Enable-protected registers: CONFIG, EWCTRL, CTRL.WEN (per DS60001504 sec 17.8)
 * - ALWAYSON lock protection (immutable once set)
 * - Window mode (WEN=1): Early refresh (< WINDOW) triggers immediate system reset
 * - Normal mode (WEN=0): Refresh anywhere before PER
 * - Early Warning (EW) interrupt when counter reaches EWOFFSET
 * - CLEAR register with key 0xA5; invalid key triggers immediate system reset
 * - Atomic INTENSET / INTENCLR and W1C INTFLAG
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD_WDT_H
#define HW_ARM_SAMD_WDT_H

#include "hw/core/sysbus.h"
#include "qemu/timer.h"
#include "qom/object.h"

#define TYPE_SAMD_WDT "samd-wdt"
OBJECT_DECLARE_SIMPLE_TYPE(SAMDWDTState, SAMD_WDT)

#define SAMD_WDT_CTRL_ENABLE    (1 << 1)
#define SAMD_WDT_CTRL_WEN       (1 << 2)
#define SAMD_WDT_CTRL_ALWAYSON  (1 << 7)

struct SAMDWDTState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;

    /* Properties */
    bool is_v2;

    /* Registers */
    uint8_t ctrl;       /* 0x00: CTRL / CTRLA */
    uint8_t config;     /* 0x01: CONFIG (WINDOW[7:4], PER[3:0], reset 0xBB) */
    uint8_t ewctrl;     /* 0x02: EWCTRL (EWOFFSET[3:0], reset 0x0B) */
    uint8_t inten;      /* 0x04: INTENCLR / 0x05: INTENSET */
    uint8_t intflag;    /* 0x06: INTFLAG (EW bit 0, W1C) */
    uint8_t status;     /* 0x07: STATUS (v1: SYNCBUSY bit 7) */
    uint32_t syncbusy;  /* 0x08: SYNCBUSY (v2: 32-bit) */

    /* Internal timing & counter state */
    QEMUTimer *timer;
    int64_t last_refresh_ns;
    int64_t window_period_ns;
    int64_t timeout_period_ns;
    int64_t early_warning_period_ns;
    int64_t total_timeout_period_ns;

    bool ew_triggered;
    bool reset_triggered;
};

#endif /* HW_ARM_SAMD_WDT_H */
