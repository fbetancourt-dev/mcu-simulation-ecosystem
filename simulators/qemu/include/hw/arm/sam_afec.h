/*
 * Microchip SAM E70 Analog Front End Controller (AFEC) Implementation
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAM_AFEC_H
#define HW_ARM_SAM_AFEC_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAM_AFEC "sam-afec"
OBJECT_DECLARE_SIMPLE_TYPE(SamAFECState, SAM_AFEC)

#define SAM_AFEC_NUM_CHANNELS 12

struct SamAFECState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq;
    qemu_irq dma_req; /* Exported DMA request line */

    uint32_t cr;
    uint32_t mr;
    uint32_t emr;
    uint32_t seq1r;
    uint32_t seq2r;
    uint32_t chsr;
    uint32_t lcdr;
    uint32_t imr;
    uint32_t isr;
    uint32_t over;
    uint32_t cwr;
    uint32_t cgr;
    uint32_t shmr;
    uint32_t diffr;
    uint32_t cselr;
    uint32_t tempmr;
    uint32_t tempcwr;
    uint32_t acr;
    uint32_t cosr;
    uint32_t cvr;
    uint32_t ceocfr;
    uint32_t cocr[SAM_AFEC_NUM_CHANNELS];
    uint32_t cdr[SAM_AFEC_NUM_CHANNELS];
    uint32_t wpen;
    uint32_t wpsr;
};

#endif /* HW_ARM_SAM_AFEC_H */
