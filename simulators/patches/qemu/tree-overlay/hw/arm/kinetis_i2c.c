/*
 * NXP Kinetis I2C Peripheral Implementation for QEMU
 * Emulates Master mode and responds with an onboard virtual sensor (FXOS8700CQ @ 0x1D)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/kinetis_i2c.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

#define I2C_A1 0x00
#define I2C_F  0x01
#define I2C_C1 0x02
#define I2C_S  0x03
#define I2C_D  0x04
#define I2C_C2 0x05

/* Status Flags */
#define S_TCF  (1U << 7)
#define S_IAAS (1U << 6)
#define S_BUSY (1U << 5)
#define S_ARBL (1U << 4)
#define S_IICIF (1U << 1)
#define S_RXAK (1U << 0)

static uint64_t kinetis_i2c_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisI2cState *s = opaque;

    switch (offset) {
    case I2C_A1: return s->a1;
    case I2C_F:  return s->f;
    case I2C_C1: return s->c1;
    case I2C_S:  return s->s;
    case I2C_D: {
        uint8_t val = s->d;
        /* If reading from FXOS8700CQ WHO_AM_I register (0x0D) -> return 0xC7 */
        if (s->slave_addr == 0x1D && s->reg_addr == 0x0D) {
            val = 0xC7;
        }
        s->s |= S_TCF;
        s->s &= ~S_IICIF;
        qemu_set_irq(s->irq, 0);
        return val;
    }
    case I2C_C2: return s->c2;
    default:     return 0;
    }
}

static void kinetis_i2c_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisI2cState *s = opaque;
    uint8_t val8 = (uint8_t)value;

    switch (offset) {
    case I2C_A1:
        s->a1 = val8;
        break;
    case I2C_F:
        s->f = val8;
        break;
    case I2C_C1:
        s->c1 = val8;
        if (val8 & (1U << 5)) { /* MST (Start condition) */
            s->s |= S_BUSY;
            s->addressing = true;
        } else {
            s->s &= ~S_BUSY;
        }
        break;
    case I2C_S:
        /* W1C for IICIF */
        if (val8 & S_IICIF) {
            s->s &= ~S_IICIF;
            qemu_set_irq(s->irq, 0);
        }
        break;
    case I2C_D: {
        s->d = val8;
        if (s->addressing) {
            s->slave_addr = (val8 >> 1) & 0x7F;
            s->addressing = false;
            /* Respond with ACK (RXAK=0) for onboard FXOS8700CQ @ 0x1D */
            s->s &= ~S_RXAK;
            s->s |= S_TCF | S_IICIF;
            printf("\n>>> [QEMU %s] I2C Start Address: 0x%02X (%s) -> ACK\n",
                   s->name ? s->name : "I2C0", s->slave_addr, (val8 & 1) ? "READ" : "WRITE");
            fflush(stdout);
        } else {
            s->reg_addr = val8;
            s->s &= ~S_RXAK; /* ACK */
            s->s |= S_TCF | S_IICIF;
            printf(">>> [QEMU %s] I2C Register Selected: 0x%02X -> ACK\n",
                   s->name ? s->name : "I2C0", s->reg_addr);
            fflush(stdout);
        }
        if (s->c1 & (1U << 6)) { /* IICIE */
            qemu_set_irq(s->irq, 1);
        }
        break;
    }
    case I2C_C2:
        s->c2 = val8;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_i2c_ops = {
    .read = kinetis_i2c_read,
    .write = kinetis_i2c_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

static void kinetis_i2c_reset(DeviceState *dev)
{
    KinetisI2cState *s = KINETIS_I2C(dev);

    s->a1 = 0;
    s->f = 0;
    s->c1 = 0;
    s->s = S_TCF;
    s->d = 0;
    s->c2 = 0;
    s->slave_addr = 0;
    s->reg_addr = 0;
    s->addressing = false;
    qemu_set_irq(s->irq, 0);
}

static void kinetis_i2c_init(Object *obj)
{
    KinetisI2cState *s = KINETIS_I2C(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &kinetis_i2c_ops, s,
                          "kinetis-i2c", 0x1000);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);
}

static const Property kinetis_i2c_properties[] = {
    DEFINE_PROP_STRING("name", KinetisI2cState, name),
};

static void kinetis_i2c_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, kinetis_i2c_reset);
    device_class_set_props(dc, kinetis_i2c_properties);
}

static const TypeInfo kinetis_i2c_info = {
    .name          = TYPE_KINETIS_I2C,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisI2cState),
    .instance_init = kinetis_i2c_init,
    .class_init    = kinetis_i2c_class_init,
};

static void kinetis_i2c_register_types(void)
{
    type_register_static(&kinetis_i2c_info);
}

type_init(kinetis_i2c_register_types)
