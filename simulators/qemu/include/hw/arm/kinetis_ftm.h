/*
 * NXP Kinetis FlexTimer Module (FTM) Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_KINETIS_FTM_H
#define HW_ARM_KINETIS_FTM_H

#include "hw/core/sysbus.h"
#include "qemu/timer.h"
#include "qom/object.h"

#define TYPE_KINETIS_FTM "kinetis-ftm"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisFtmState, KINETIS_FTM)

#define KINETIS_FTM_MAX_CHANNELS 8

typedef struct {
    uint32_t csc;
    uint32_t cv;
} KinetisFtmChannel;

struct KinetisFtmState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;
    QEMUTimer *timer;

    uint32_t sc;
    uint32_t cnt;
    uint32_t mod;
    uint32_t cntin;
    uint32_t status;
    uint32_t mode;
    uint32_t sync;
    uint32_t outinit;
    uint32_t outmask;
    uint32_t combine;
    uint32_t deadtime;
    uint32_t exttrig;
    uint32_t pol;
    uint32_t fms;
    uint32_t filter;
    uint32_t fltctrl;
    uint32_t conf;
    uint32_t pwmload;

    KinetisFtmChannel channels[KINETIS_FTM_MAX_CHANNELS];

    uint32_t last_reported_duty;
};

#endif
