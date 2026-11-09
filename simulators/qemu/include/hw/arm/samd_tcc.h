/*
 * Microchip SAMD Timer/Counter for Control (TCC) Model
 *
 * Implements:
 * - High-resolution PWM generator with up to 6 Compare/Capture channels
 * - Multi-mode Waveform Generation (NFRQ, MFRQ, NPWM, Dual-Slope)
 * - Atomic Double-Buffering (PERBUF, CCBUFx, PATTBUF) with Lock-Update (LUPD)
 * - Waveform Extension (WEXCTRL): Dead-Time Insertion (DTI) and Output Matrix (OTMX)
 * - Clock gating and GCLK prescaling (DIV1..DIV1024)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD_TCC_H
#define HW_ARM_SAMD_TCC_H

#include "hw/core/sysbus.h"
#include "hw/core/clock.h"
#include "hw/core/qdev-clock.h"
#include "hw/core/irq.h"
#include "qemu/timer.h"
#include "qom/object.h"

#define SAMD_TCC_MAX_CHANNELS 6

#define TYPE_SAMD_TCC "samd-tcc"
OBJECT_DECLARE_SIMPLE_TYPE(SAMDTCCState, SAMD_TCC)

typedef struct SAMDTCCTiming {
    Clock *gclk;
    QEMUTimer *event_timer;

    int64_t last_ns;
    uint32_t prescaler_div;
} SAMDTCCTiming;

struct SAMDTCCState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq_ovf;
    qemu_irq irq_mc[SAMD_TCC_MAX_CHANNELS];
    qemu_irq event_out;

    Clock *pclk;
    SAMDTCCTiming timing;

    uint32_t num_channels;
    bool fault_active;

    /* MMIO Registers */
    uint32_t ctrla;
    uint8_t ctrlb;
    uint32_t syncbusy;
    uint32_t fctrla;
    uint32_t fctrlb;
    uint32_t wexctrl;
    uint32_t drvctrl;
    uint8_t dbgctrl;
    uint32_t evctrl;
    uint32_t inten;
    uint32_t intflag;
    uint32_t status;
    uint32_t count;
    uint16_t patt;
    uint16_t pattbuf;
    uint32_t wave;
    uint32_t per;
    uint32_t perbuf;
    uint32_t cc[SAMD_TCC_MAX_CHANNELS];
    uint32_t ccbuf[SAMD_TCC_MAX_CHANNELS];

    bool ccbuf_valid[SAMD_TCC_MAX_CHANNELS];
    bool perbuf_valid;
    bool pattbuf_valid;

    /* Internal State */
    bool count_direction_down; /* For dual-slope */
};

#endif /* HW_ARM_SAMD_TCC_H */
