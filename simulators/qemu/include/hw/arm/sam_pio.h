/*
 * Microchip / Atmel SAM Parallel I/O Controller (PIO)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAM_PIO_H
#define HW_ARM_SAM_PIO_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAM_PIO "sam-pio"
OBJECT_DECLARE_SIMPLE_TYPE(SamPioState, SAM_PIO)

struct SamPioState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;
    qemu_irq pin_out[32];

    uint32_t per;  /* PIO Enable Register */
    uint32_t oer;  /* Output Enable Register */
    uint32_t odsr; /* Output Data Status Register */
    uint32_t pdsr; /* Pin Data Status Register */
    uint32_t puer; /* Pull-up Enable Register */

    char *port_name;
    int fifo_fd;
};

#endif
