/*
 * NXP Kinetis DSPI (SPI) Peripheral Implementation for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/kinetis_spi.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

#define DSPI_MCR   0x00
#define DSPI_TCR   0x08
#define DSPI_CTAR0 0x0C
#define DSPI_CTAR1 0x10
#define DSPI_SR    0x2C
#define DSPI_RSER  0x30
#define DSPI_PUSHR 0x34
#define DSPI_POPR  0x38

/* SR Bits */
#define SR_TCF     (1U << 31)
#define SR_TXRXS   (1U << 30)
#define SR_EOQF    (1U << 28)
#define SR_TFFF    (1U << 25)
#define SR_RFDF    (1U << 17)

static uint64_t kinetis_spi_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisSpiState *s = opaque;

    switch (offset) {
    case DSPI_MCR:
        return s->mcr;
    case DSPI_TCR:
        return s->tcr;
    case DSPI_CTAR0:
        return s->ctar[0];
    case DSPI_CTAR1:
        return s->ctar[1];
    case DSPI_SR:
        return s->sr;
    case DSPI_RSER:
        return s->rser;
    case DSPI_PUSHR:
        return s->pushr;
    case DSPI_POPR: {
        uint32_t val = s->popr;
        s->sr &= ~SR_RFDF; /* Reading POPR clears RFDF */
        return val;
    }
    default:
        return 0;
    }
}

static void kinetis_spi_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisSpiState *s = opaque;
    uint32_t val32 = (uint32_t)value;

    switch (offset) {
    case DSPI_MCR:
        s->mcr = val32;
        if (val32 & (1U << 11)) { /* CLR_TXF */
            s->sr |= SR_TFFF;
        }
        if (val32 & (1U << 10)) { /* CLR_RXF */
            s->sr &= ~SR_RFDF;
        }
        break;
    case DSPI_TCR:
        s->tcr = val32;
        break;
    case DSPI_CTAR0:
        s->ctar[0] = val32;
        break;
    case DSPI_CTAR1:
        s->ctar[1] = val32;
        break;
    case DSPI_SR:
        /* W1C for status flags */
        s->sr &= ~val32;
        break;
    case DSPI_RSER:
        s->rser = val32;
        break;
    case DSPI_PUSHR: {
        s->pushr = val32;
        uint8_t tx_data = (uint8_t)(val32 & 0xFF);
        /* In Loopback / Virtual SPI: loop back or return echo */
        s->popr = tx_data;
        s->sr |= SR_TCF | SR_RFDF | SR_TFFF;

        printf("\n>>> [QEMU %s] SPI Transfer: TX=0x%02X -> RX=0x%02X (TCF=1, RFDF=1)\n",
               s->name ? s->name : "SPI0", tx_data, s->popr);
        fflush(stdout);

        if (s->rser & (SR_TCF | SR_RFDF)) {
            qemu_set_irq(s->irq, 1);
        }
        break;
    }
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_spi_ops = {
    .read = kinetis_spi_read,
    .write = kinetis_spi_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

static void kinetis_spi_reset(DeviceState *dev)
{
    KinetisSpiState *s = KINETIS_SPI(dev);

    s->mcr = 0x4001; /* MDIS=0, HALT=1 */
    s->tcr = 0;
    s->ctar[0] = 0x78000000; /* 8-bit frame */
    s->ctar[1] = 0x78000000;
    s->sr = SR_TFFF; /* TX FIFO empty / ready */
    s->rser = 0;
    s->pushr = 0;
    s->popr = 0;
    qemu_set_irq(s->irq, 0);
}

static void kinetis_spi_init(Object *obj)
{
    KinetisSpiState *s = KINETIS_SPI(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &kinetis_spi_ops, s,
                          "kinetis-spi", 0x1000);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);
}

static const Property kinetis_spi_properties[] = {
    DEFINE_PROP_STRING("name", KinetisSpiState, name),
};

static void kinetis_spi_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, kinetis_spi_reset);
    device_class_set_props(dc, kinetis_spi_properties);
}

static const TypeInfo kinetis_spi_info = {
    .name          = TYPE_KINETIS_SPI,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisSpiState),
    .instance_init = kinetis_spi_init,
    .class_init    = kinetis_spi_class_init,
};

static void kinetis_spi_register_types(void)
{
    type_register_static(&kinetis_spi_info);
}

type_init(kinetis_spi_register_types)
