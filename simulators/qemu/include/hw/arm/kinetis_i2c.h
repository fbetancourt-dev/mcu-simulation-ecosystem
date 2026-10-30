/*
 * NXP Kinetis I2C Peripheral Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_KINETIS_I2C_H
#define HW_ARM_KINETIS_I2C_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_KINETIS_I2C "kinetis-i2c"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisI2cState, KINETIS_I2C)

struct KinetisI2cState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;

    uint8_t a1;
    uint8_t f;
    uint8_t c1;
    uint8_t s;
    uint8_t d;
    uint8_t c2;

    /* Virtual Sensor State (FXOS8700CQ Accelerometer @ 0x1D) */
    uint8_t slave_addr;
    uint8_t reg_addr;
    bool addressing;

    char *name;
};

#endif
