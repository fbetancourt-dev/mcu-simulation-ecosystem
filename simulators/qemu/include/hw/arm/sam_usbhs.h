/*
 * Microchip ATSAME70 USBHS (High-Speed USB Device/Host) Model
 *
 * Implements register-level gating (USBE/FRZCLK), DEVCTRL, DEVISR/DEVICR/DEVIFR,
 * DEVEPT, DEVEPTCFG[0..9], CTRL, and SR.CLKUSABLE per DS60001527.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAM_USBHS_H
#define HW_ARM_SAM_USBHS_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAM_USBHS "sam-usbhs"
OBJECT_DECLARE_SIMPLE_TYPE(SamUSBHSState, SAM_USBHS)

struct SamUSBHSState {
    SysBusDevice parent_obj;
    MemoryRegion iomem;
    qemu_irq irq;

    uint32_t devctrl;
    uint32_t devisr;
    uint32_t devimr;
    uint32_t devept;
    uint32_t deveptcfg[10];
    uint32_t deveptisr[10];
    uint32_t deveptimr[10];
    uint32_t ctrl;
    uint32_t sr_flags;
};

#endif
