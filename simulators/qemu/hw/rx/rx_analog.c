/*
 * Renesas RX66N 12-bit D/A Converter (DA) & 12-bit A/D Converter (S12ADFA)
 *
 * Hardware Manual: RX66N Group User's Manual: Hardware (R01UH0852EJ)
 * Chapter 39: 12-Bit D/A Converter (DA)
 * Chapter 40: 12-Bit A/D Converter (S12ADFA)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/core/sysbus.h"
#include "hw/core/irq.h"
#include "hw/rx/rx_analog.h"
#include "qom/object.h"

/* ========================================================================== */
/* 12-Bit D/A Converter (DA @ 0x000880C0)                                     */
/* ========================================================================== */

static uint64_t rx_dac_read(void *opaque, hwaddr offset, unsigned size)
{
    RxDACState *s = opaque;

    switch (offset) {
    case 0x00:
        return s->dadr0;
    case 0x02:
        return s->dadr1;
    case 0x04:
        return s->dacr;
    case 0x05:
        return s->dadpr;
    case 0x06:
        return s->daadscr;
    default:
        return 0;
    }
}

static void rx_dac_write(void *opaque, hwaddr offset, uint64_t val64, unsigned size)
{
    RxDACState *s = opaque;
    uint32_t val = (uint32_t)val64;

    switch (offset) {
    case 0x00:
        s->dadr0 = (uint16_t)(val & 0x0FFF);
        break;
    case 0x02:
        s->dadr1 = (uint16_t)(val & 0x0FFF);
        break;
    case 0x04:
        s->dacr = (uint8_t)val;
        break;
    case 0x05:
        s->dadpr = (uint8_t)(val & 0x80);
        break;
    case 0x06:
        s->daadscr = (uint8_t)(val & 0x80);
        break;
    default:
        break;
    }
}

static const MemoryRegionOps rx_dac_ops = {
    .read = rx_dac_read,
    .write = rx_dac_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 2,
    },
};

static void rx_dac_reset(DeviceState *dev)
{
    RxDACState *s = RX_DAC(dev);

    s->dadr0 = 0x0000;
    s->dadr1 = 0x0000;
    s->dacr = 0x1F;
    s->dadpr = 0x00;
    s->daadscr = 0x00;
}

static void rx_dac_init(Object *obj)
{
    RxDACState *s = RX_DAC(obj);

    memory_region_init_io(&s->iomem, obj, &rx_dac_ops, s,
                          "rx-dac", 0x10);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->iomem);
}

static void rx_dac_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, rx_dac_reset);
}

static const TypeInfo rx_dac_info = {
    .name          = TYPE_RX_DAC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(RxDACState),
    .instance_init = rx_dac_init,
    .class_init    = rx_dac_class_init,
};

/* ========================================================================== */
/* 12-Bit SAR A/D Converter (S12ADFA @ 0x00089000)                            */
/* ========================================================================== */

static uint64_t rx_s12ad_read(void *opaque, hwaddr offset, unsigned size)
{
    RxS12ADState *s = opaque;

    if (offset >= 0x20 && offset <= 0x3E) {
        int ch = (offset - 0x20) >> 1;
        if (ch >= 0 && ch < 16) {
            return s->addr[ch];
        }
    }

    switch (offset) {
    case 0x00:
        return s->adcsr;
    case 0x04:
        return s->adansa0;
    case 0x06:
        return s->adansa1;
    case 0x08:
        return s->adads0;
    case 0x0C:
        return s->adadc;
    case 0x0E:
        return s->adcer;
    default:
        return 0;
    }
}

static void rx_s12ad_perform_conversion(RxS12ADState *s)
{
    /* Realistic simulated analog samples */
    static const uint16_t nominal_samples[16] = {
        0x07FE, /* AN000: 1.648V (mid-scale) */
        0x0C02, /* AN001: 2.476V */
        0x03FF, /* AN002: 0.824V */
        0x0FFF, /* AN003: 3.300V (full-scale) */
        0x0155, 0x02AA, 0x0400, 0x0555,
        0x06AA, 0x0800, 0x0955, 0x0AAA,
        0x0B55, 0x0D00, 0x0E55, 0x0F00
    };

    uint16_t mask = s->adansa0;
    for (int i = 0; i < 16; i++) {
        if (mask & (1U << i)) {
            s->addr[i] = nominal_samples[i];
        }
    }

    /* Continuous scan retains ADST; single-scan clears ADST */
    if (!(s->adcsr & (1U << 14))) { /* ADCS = 0: Single scan */
        s->adcsr &= ~(1U << 15);    /* Clear ADST */
    }

    /* If interrupt enabled (ADIE = bit 12), fire pulse to ICU */
    if (s->adcsr & (1U << 12)) {
        qemu_irq_pulse(s->irq);
    }
}

static void rx_s12ad_trigger(void *opaque, int n, int level)
{
    RxS12ADState *s = opaque;
    if (level) {
        rx_s12ad_perform_conversion(s);
    }
}

static void rx_s12ad_write(void *opaque, hwaddr offset, uint64_t val64, unsigned size)
{
    RxS12ADState *s = opaque;
    uint32_t val = (uint32_t)val64;

    if (offset >= 0x20 && offset <= 0x3E) {
        /*
         * Hardware Manual §47.2.1:
         * A/D Data Registers n (ADDRn) are Read-Only (16-bit).
         * Direct software writes are strictly ignored by hardware.
         */
        return;
    }

    switch (offset) {
    case 0x00:
        s->adcsr = (uint16_t)val;
        if (val & (1U << 15)) { /* ADST write = 1 */
            rx_s12ad_perform_conversion(s);
        }
        break;
    case 0x04:
        s->adansa0 = (uint16_t)val;
        break;
    case 0x06:
        s->adansa1 = (uint16_t)val;
        break;
    case 0x08:
        s->adads0 = (uint16_t)val;
        break;
    case 0x0C:
        s->adadc = (uint8_t)val;
        break;
    case 0x0E:
        s->adcer = (uint16_t)val;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps rx_s12ad_ops = {
    .read = rx_s12ad_read,
    .write = rx_s12ad_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 2,
    },
};

static void rx_s12ad_reset(DeviceState *dev)
{
    RxS12ADState *s = RX_S12AD(dev);

    s->adcsr = 0x0000;
    s->adansa0 = 0x0000;
    s->adansa1 = 0x0000;
    s->adads0 = 0x0000;
    s->adadc = 0x00;
    s->adcer = 0x0000;
    memset(s->addr, 0, sizeof(s->addr));
}

static void rx_s12ad_init(Object *obj)
{
    RxS12ADState *s = RX_S12AD(obj);

    memory_region_init_io(&s->iomem, obj, &rx_s12ad_ops, s,
                          "rx-s12ad", 0x80);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->iomem);
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq);
    qdev_init_gpio_in(DEVICE(obj), rx_s12ad_trigger, 1);
}

static void rx_s12ad_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, rx_s12ad_reset);
}

static const TypeInfo rx_s12ad_info = {
    .name          = TYPE_RX_S12AD,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(RxS12ADState),
    .instance_init = rx_s12ad_init,
    .class_init    = rx_s12ad_class_init,
};

static void rx_analog_register_types(void)
{
    type_register_static(&rx_dac_info);
    type_register_static(&rx_s12ad_info);
}

type_init(rx_analog_register_types)
