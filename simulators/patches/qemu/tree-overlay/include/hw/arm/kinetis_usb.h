/*
 * NXP Kinetis Full-Speed USB OTG Controller (USB0) Model for QEMU
 *
 * Datasheet: K64 Sub-Family Reference Manual (K64P144M120SF5RM) Chapter 43
 *
 * Copyright (c) 2026 Francisco Betancourt & Antigravity
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_ARM_KINETIS_USB_H
#define HW_ARM_KINETIS_USB_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_KINETIS_USB "kinetis-usb"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisUSBState, KINETIS_USB)

struct KinetisUSBState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;

    uint8_t istat;
    uint8_t inten;
    uint8_t errstat;
    uint8_t erren;
    uint8_t stat;
    uint8_t ctl;
    uint8_t addr;
    uint8_t bdtpage1;
    uint8_t bdtpage2;
    uint8_t bdtpage3;
    uint16_t frmnum;
    uint8_t endpt[16];
    uint8_t usbctrl;
    uint8_t usbtrc0;

    char *name;
};

#endif
