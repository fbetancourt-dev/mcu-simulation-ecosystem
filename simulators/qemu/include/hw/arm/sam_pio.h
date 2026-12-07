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

    uint32_t per;     /* PIO Enable Register */
    uint32_t oer;     /* Output Enable Register */
    uint32_t odsr;    /* Output Data Status Register */
    uint32_t pdsr;    /* Pin Data Status Register */
    uint32_t puer;    /* Pull-up Enable Register */
    uint32_t imr;     /* Interrupt Mask Register */
    uint32_t isr;     /* Interrupt Status Register */
    uint32_t abcdsr1; /* Peripheral Select Register 1 */
    uint32_t abcdsr2; /* Peripheral Select Register 2 */
    uint32_t owsr;    /* Output Write Status Register */
    uint32_t wpmr;    /* Write Protection Mode Register */
    uint32_t wpsr;    /* Write Protection Status Register */
    uint32_t schmitt; /* Schmitt Trigger Register */
    uint32_t driver;  /* I/O Drive Register */
    uint32_t pcmr;    /* Parallel Capture Mode Register */
    uint32_t pcimr;   /* Parallel Capture Interrupt Mask Register */
    uint32_t pcisr;   /* Parallel Capture Interrupt Status Register */
    uint32_t pcrhr;   /* Parallel Capture Reception Holding Register */
    uint32_t ifsr;    /* Glitch Input Filter Status Register */
    uint32_t mdsr;    /* Multi-driver Status Register */
    uint32_t ifscsr;  /* Input Filter Slow Clock Status Register */
    uint32_t scdr;    /* Slow Clock Divider Debouncing Register */
    uint32_t ppdsr;   /* Pad Pull-down Status Register */
    uint32_t aimmr;   /* Additional Interrupt Modes Mask Register */
    uint32_t elsr;    /* Edge/Level Status Register */
    uint32_t frlhsr;  /* Fall/Rise - Low/High Status Register */

    char *port_name;
    int fifo_fd;
};

#endif
