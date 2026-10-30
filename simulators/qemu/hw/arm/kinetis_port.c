/*
 * NXP Kinetis Port Control and Interrupts (PORT) Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/kinetis_port.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

#define PORT_PCR_BASE   0x00
#define PORT_ISFR       0xA0

static uint64_t kinetis_port_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisPortState *s = opaque;

    if (offset < 0x80 && (offset % 4 == 0)) {
        int pin = offset / 4;
        return s->pcr[pin];
    }

    if (offset == PORT_ISFR) {
        return s->isfr;
    }

    return 0;
}

static void kinetis_port_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisPortState *s = opaque;
    uint32_t val32 = value;

    if (offset < 0x80 && (offset % 4 == 0)) {
        int pin = offset / 4;
        s->pcr[pin] = val32;
        /* If ISF bit 24 is written with 1, clear it */
        if (val32 & (1U << 24)) {
            s->isfr &= ~(1U << pin);
            if (s->isfr == 0) {
                qemu_set_irq(s->irq, 0);
            }
        }
        return;
    }

    if (offset == PORT_ISFR) {
        /* W1C: writing 1 clears corresponding bit */
        s->isfr &= ~val32;
        if (s->isfr == 0) {
            qemu_set_irq(s->irq, 0);
        }
        return;
    }
}

static const MemoryRegionOps kinetis_port_ops = {
    .read = kinetis_port_read,
    .write = kinetis_port_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void kinetis_port_init(Object *obj)
{
    KinetisPortState *s = KINETIS_PORT(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &kinetis_port_ops, s,
                          "kinetis.port", 0x1000);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);
}

static void kinetis_port_reset(DeviceState *dev)
{
    KinetisPortState *s = KINETIS_PORT(dev);
    memset(s->pcr, 0, sizeof(s->pcr));
    s->isfr = 0;
}

static const Property kinetis_port_properties[] = {
    DEFINE_PROP_STRING("port-name", KinetisPortState, port_name),
};

static void kinetis_port_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, kinetis_port_reset);
    device_class_set_props(dc, kinetis_port_properties);
}

static const TypeInfo kinetis_port_info = {
    .name          = TYPE_KINETIS_PORT,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisPortState),
    .instance_init = kinetis_port_init,
    .class_init    = kinetis_port_class_init,
};

static void kinetis_port_register_types(void)
{
    type_register_static(&kinetis_port_info);
}

type_init(kinetis_port_register_types)
