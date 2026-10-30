/*
 * NXP Kinetis DSPI (SPI) Peripheral Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_KINETIS_SPI_H
#define HW_ARM_KINETIS_SPI_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_KINETIS_SPI "kinetis-spi"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisSpiState, KINETIS_SPI)

struct KinetisSpiState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;

    uint32_t mcr;
    uint32_t tcr;
    uint32_t ctar[2];
    uint32_t sr;
    uint32_t rser;
    uint32_t pushr;
    uint32_t popr;

    char *name;
};

#endif
