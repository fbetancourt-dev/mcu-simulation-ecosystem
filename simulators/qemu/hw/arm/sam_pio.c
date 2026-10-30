/*
 * Microchip / Atmel SAM Parallel I/O Controller (PIO)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/sam_pio.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* Register Offsets */
#define PIO_PER   0x00 /* PIO Enable Register */
#define PIO_PDR   0x04 /* PIO Disable Register */
#define PIO_PSR   0x08 /* PIO Status Register */
#define PIO_OER   0x10 /* Output Enable Register */
#define PIO_ODR   0x14 /* Output Disable Register */
#define PIO_OSR   0x18 /* Output Status Register */
#define PIO_SODR  0x30 /* Set Output Data Register */
#define PIO_CODR  0x34 /* Clear Output Data Register */
#define PIO_ODSR  0x38 /* Output Data Status Register */
#define PIO_PDSR  0x3C /* Pin Data Status Register */

static void sam_pio_update_pins(SamPioState *s)
{
    uint32_t active_outputs = s->per & s->oer;
    uint32_t old_pdsr = s->pdsr;

    s->pdsr = (s->pdsr & ~active_outputs) | (s->odsr & active_outputs);

    /* Telemetry for PA5 User LED (Active Low) */
    if ((active_outputs & (1U << 5)) && ((old_pdsr ^ s->pdsr) & (1U << 5))) {
        bool led_on = !(s->pdsr & (1U << 5));
        printf("\n>>> [QEMU %s] User LED (Pin 5) -> %s (level=%d)\n",
               s->port_name, led_on ? "ON (Active Low)" : "OFF", (s->pdsr >> 5) & 1);
        fflush(stdout);
    }

    for (int i = 0; i < 32; i++) {
        if (active_outputs & (1U << i)) {
            qemu_set_irq(s->pin_out[i], (s->pdsr >> i) & 1);
        }
    }
}

static uint64_t sam_pio_read(void *opaque, hwaddr offset, unsigned size)
{
    SamPioState *s = opaque;
    uint32_t val = 0;

    switch (offset) {
    case PIO_PER:
    case PIO_PSR:
        val = s->per;
        break;
    case PIO_OER:
    case PIO_OSR:
        val = s->oer;
        break;
    case PIO_ODSR:
        val = s->odsr;
        break;
    case PIO_PDSR:
        val = s->pdsr;
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "%s: Unimplemented read at offset 0x%" HWADDR_PRIx "\n",
                      __func__, offset);
        break;
    }
    return val;
}

static void sam_pio_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    SamPioState *s = opaque;
    uint32_t val32 = value;

    switch (offset) {
    case PIO_PER:
        s->per |= val32;
        sam_pio_update_pins(s);
        break;
    case PIO_PDR:
        s->per &= ~val32;
        sam_pio_update_pins(s);
        break;
    case PIO_OER:
        s->oer |= val32;
        sam_pio_update_pins(s);
        break;
    case PIO_ODR:
        s->oer &= ~val32;
        sam_pio_update_pins(s);
        break;
    case PIO_SODR:
        s->odsr |= val32;
        sam_pio_update_pins(s);
        break;
    case PIO_CODR:
        s->odsr &= ~val32;
        sam_pio_update_pins(s);
        break;
    case PIO_ODSR:
        s->odsr = val32;
        sam_pio_update_pins(s);
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "%s: Unimplemented write 0x%x at offset 0x%" HWADDR_PRIx "\n",
                      __func__, val32, offset);
        break;
    }
}

static const MemoryRegionOps sam_pio_ops = {
    .read = sam_pio_read,
    .write = sam_pio_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
};

static void sam_pio_init(Object *obj)
{
    SamPioState *s = SAM_PIO(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &sam_pio_ops, s, TYPE_SAM_PIO, 0x200);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);

    qdev_init_gpio_out(DEVICE(obj), s->pin_out, 32);
    s->port_name = g_strdup("PIOA");
}

static void sam_pio_reset(DeviceState *dev)
{
    SamPioState *s = SAM_PIO(dev);
    s->per = 0xFFFFFFFF;  /* Reset value: all pins controlled by PIO */
    s->oer = 0x00000000;
    s->odsr = 0x00000000;
    s->pdsr = 0xFFFFFFFF;
}

static const Property sam_pio_properties[] = {
    DEFINE_PROP_STRING("port-name", SamPioState, port_name),
};

static void sam_pio_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, sam_pio_reset);
    device_class_set_props(dc, sam_pio_properties);
}

static const TypeInfo sam_pio_info = {
    .name          = TYPE_SAM_PIO,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamPioState),
    .instance_init = sam_pio_init,
    .class_init    = sam_pio_class_init,
};

static void sam_pio_register_types(void)
{
    type_register_static(&sam_pio_info);
}

type_init(sam_pio_register_types)
