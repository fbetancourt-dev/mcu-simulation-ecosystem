/*
 * Microchip SAM Pulse Width Modulation (PWM) Controller Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAM_PWM_H
#define HW_ARM_SAM_PWM_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAM_PWM "sam-pwm"
OBJECT_DECLARE_SIMPLE_TYPE(SamPwmState, SAM_PWM)

typedef struct {
    uint32_t cmr;
    uint32_t cdty;
    uint32_t cdtyupd;
    uint32_t cprd;
    uint32_t crpdupd;
    uint32_t ccnt;
    uint32_t dt;
    uint32_t dtupd;
} SamPwmChannel;

struct SamPwmState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;

    uint32_t clk;
    uint32_t sr;
    uint32_t imr1;
    uint32_t isr1;
    uint32_t imr2;
    uint32_t isr2;

    uint32_t wpcr;
    uint32_t wpsr;
    uint32_t scm;
    uint32_t scuc;
    uint32_t scup;
    uint32_t os;
    uint32_t oov;
    uint32_t fmr;
    uint32_t fsr;
    uint32_t fpv1;
    uint32_t fpe;
    uint32_t elmr[2];
    uint32_t fpv2;
    uint32_t cmpv[8];
    uint32_t cmpm[8];

    SamPwmChannel channels[4];
};

#endif
