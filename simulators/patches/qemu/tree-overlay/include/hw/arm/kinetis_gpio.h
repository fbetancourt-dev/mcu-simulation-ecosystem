/*
 * NXP Kinetis General Purpose Input/Output (GPIO) Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_KINETIS_GPIO_H
#define HW_ARM_KINETIS_GPIO_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_KINETIS_GPIO "kinetis-gpio"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisGpioState, KINETIS_GPIO)

#define KINETIS_GPIO_PIN_COUNT 32

struct KinetisGpioState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq pin_out[KINETIS_GPIO_PIN_COUNT];
    char *port_name;

    uint32_t pdor; /* Port Data Output Register */
    uint32_t pdir; /* Port Data Input Register */
    uint32_t pddr; /* Port Data Direction Register (1=out, 0=in) */
};

#endif
