/*
 * Microchip SAM E70 Extensible DMA Controller (XDMAC) Implementation
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAM_XDMAC_H
#define HW_ARM_SAM_XDMAC_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAM_XDMAC "sam-xdmac"
OBJECT_DECLARE_SIMPLE_TYPE(SamXDMACState, SAM_XDMAC)

#define SAM_XDMAC_NUM_CHANNELS 24
#define SAM_XDMAC_NUM_PERIPHERALS 64

typedef struct SamXDMACChannel {
    uint32_t cie;
    uint32_t cid;
    uint32_t cim;
    uint32_t cis;
    uint32_t csa;
    uint32_t cda;
    uint32_t cnda;
    uint32_t cndc;
    uint32_t cubc;
    uint32_t cbc;
    uint32_t cc;
    uint32_t cds_msp;
    uint32_t csus;
    uint32_t cdus;
} SamXDMACChannel;

struct SamXDMACState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq;

    /* Global Registers */
    uint32_t gtype;
    uint32_t gcfg;
    uint32_t gwac;
    uint32_t gim;
    uint32_t gis;
    uint32_t gs;
    uint32_t grs;
    uint32_t gws;
    uint32_t grws;
    uint32_t gsws;

    /* Channels */
    SamXDMACChannel ch[SAM_XDMAC_NUM_CHANNELS];

    /* Peripheral DMA Request input lines */
    qemu_irq req_in[SAM_XDMAC_NUM_PERIPHERALS];
};

#endif /* HW_ARM_SAM_XDMAC_H */
