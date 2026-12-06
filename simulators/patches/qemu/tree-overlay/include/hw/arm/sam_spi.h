/*
 * Microchip SAME70 Standard SPI Controller Header for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_SAM_SPI_H
#define HW_SAM_SPI_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAM_SPI "sam-spi"
OBJECT_DECLARE_SIMPLE_TYPE(SamSpiState, SAM_SPI)

struct SamSpiState {
    SysBusDevice parent_obj;
    MemoryRegion iomem;
    qemu_irq irq;

    uint32_t mr;
    uint32_t rdr;
    uint32_t sr;
    uint32_t imr;
    uint32_t csr[4];
    uint32_t wpmr;
    uint32_t wpsr;
    int jedec_state;
};

#endif
