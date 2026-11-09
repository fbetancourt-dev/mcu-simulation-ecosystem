/*
 * Microchip SAMD Timer/Counter (TC) Models
 *
 * Implements:
 * - SAMD20 TC (16-bit CTRLA, READREQ, sync on STATUS bit 7, 8/16/32-bit modes)
 * - SAMD51 TC (32-bit CTRLA, dedicated 32-bit SYNCBUSY, WAVE, buffers, 8/16/32-bit modes)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD_TC_H
#define HW_ARM_SAMD_TC_H

#include "hw/core/sysbus.h"
#include "hw/core/clock.h"
#include "hw/core/qdev-clock.h"
#include "hw/core/irq.h"
#include "qemu/timer.h"
#include "qom/object.h"

#define SAMD_TC_NUM_CC 2

#define TYPE_SAMD20_TC "samd20-tc"
OBJECT_DECLARE_SIMPLE_TYPE(SAMD20TCState, SAMD20_TC)

#define TYPE_SAMD51_TC "samd51-tc"
OBJECT_DECLARE_SIMPLE_TYPE(SAMD51TCState, SAMD51_TC)

typedef struct SAMDTCTiming {
    Clock *gclk;
    QEMUTimer *event_timer;

    int64_t last_ns;
    uint64_t phase_fp;
    uint16_t prescaler_phase;
    uint32_t prescaler_div;
} SAMDTCTiming;

/* SAMD20 TC */
struct SAMD20TCState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq;
    qemu_irq event_out;

    Clock *pclk;
    SAMDTCTiming timing;

    uint16_t ctrla;
    uint16_t readreq;
    uint8_t ctrlb;
    uint8_t ctrlc;
    uint8_t dbgctrl;
    uint16_t evctrl;
    uint8_t inten;
    uint8_t intflag;
    uint8_t status;
    uint32_t count;
    uint8_t per;
    uint32_t cc[SAMD_TC_NUM_CC];
    uint32_t count_readback;

    struct SAMD20TCState *slave_tc;
    bool is_slave;
};

/* SAMD51 TC */
struct SAMD51TCState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq;
    qemu_irq event_out;

    Clock *pclk;
    SAMDTCTiming timing;

    uint32_t ctrla;
    uint8_t ctrlb;
    uint16_t evctrl;
    uint8_t inten;
    uint8_t intflag;
    uint8_t status;
    uint8_t wave;
    uint8_t drvctrl;
    uint8_t dbgctrl;
    uint32_t syncbusy;
    uint32_t count;
    uint8_t per;
    uint8_t perbuf;
    uint32_t cc[SAMD_TC_NUM_CC];
    uint32_t ccbuf[SAMD_TC_NUM_CC];
    uint32_t count_readback;

    bool ccbuf_valid[SAMD_TC_NUM_CC];
    bool perbuf_valid;

    struct SAMD51TCState *slave_tc;
    bool is_slave;
};

#endif /* HW_ARM_SAMD_TC_H */
