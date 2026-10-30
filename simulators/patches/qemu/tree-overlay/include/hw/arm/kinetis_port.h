/*
 * NXP Kinetis Port Control and Interrupts (PORT) Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_KINETIS_PORT_H
#define HW_ARM_KINETIS_PORT_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_KINETIS_PORT "kinetis-port"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisPortState, KINETIS_PORT)

#define KINETIS_PORT_PIN_COUNT 32

struct KinetisPortState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;

    char *port_name;
    uint32_t pcr[KINETIS_PORT_PIN_COUNT];
    uint32_t isfr;
};

#endif
