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
#define SR_TCF         (1U << 31)
#define SR_TXRXS       (1U << 30)
#define SR_EOQF        (1U << 28)
#define SR_TFFF        (1U << 25)
#define SR_RFDF        (1U << 17)
#define SR_TXCTR_MASK  (0xFU << 12)
#define SR_RXCTR_MASK  (0xFU << 4)

/* MCR Bits */
#define MCR_MSTR       (1U << 31)
#define MCR_MDIS       (1U << 14)
#define MCR_DIS_TXF    (1U << 13)
#define MCR_DIS_RXF    (1U << 12)
#define MCR_CLR_TXF    (1U << 11)
#define MCR_CLR_RXF    (1U << 10)
#define MCR_HALT       (1U << 0)

static void kinetis_spi_update_sr(KinetisSpiState *s)
{
    /* Clear dynamic fields */
    s->sr &= ~(SR_TXCTR_MASK | SR_RXCTR_MASK | SR_TFFF | SR_RFDF);

    /* Update occupancy counters */
    s->sr |= ((uint32_t)(s->tx_count & 0xF) << 12);
    s->sr |= ((uint32_t)(s->rx_count & 0xF) << 4);

    /* TFFF: 1 if transmit FIFO has room (< 4 entries) */
    if (s->tx_count < 4) {
        s->sr |= SR_TFFF;
    }
    /* RFDF: 1 if receive FIFO contains at least one entry (> 0) */
    if (s->rx_count > 0) {
        s->sr |= SR_RFDF;
    }
}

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
        kinetis_spi_update_sr(s);
        return s->sr;
    case DSPI_RSER:
        return s->rser;
    case DSPI_PUSHR:
        return s->pushr;
    case DSPI_POPR: {
        uint32_t val = 0;
        if (s->rx_count > 0) {
            val = s->rx_fifo[s->rx_tail];
            s->rx_tail = (s->rx_tail + 1) % 4;
            s->rx_count--;
        } else {
            val = s->popr;
        }
        kinetis_spi_update_sr(s);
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
        if (val32 & MCR_CLR_TXF) {
            s->tx_count = 0;
            s->tx_head = 0;
            s->tx_tail = 0;
        }
        if (val32 & MCR_CLR_RXF) {
            s->rx_count = 0;
            s->rx_head = 0;
            s->rx_tail = 0;
        }
        kinetis_spi_update_sr(s);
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
        /* W1C for status flags: TCF, EOQF (counters and TFFF/RFDF are read-only) */
        s->sr &= ~(val32 & (SR_TCF | SR_EOQF));
        kinetis_spi_update_sr(s);
        break;
    case DSPI_RSER:
        s->rser = val32;
        break;
    case DSPI_PUSHR: {
        /*
         * Silicon Truth & NC-74 Invariant:
         * If module is disabled (MDIS=1) or halted (HALT=1), writes to PUSHR are discarded.
         */
        if (s->mcr & (MCR_MDIS | MCR_HALT)) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "[QEMU DSPI] Write to PUSHR discarded: module stopped (MDIS=%d, HALT=%d)\n",
                          !!(s->mcr & MCR_MDIS), !!(s->mcr & MCR_HALT));
            break;
        }

        s->pushr = val32;
        uint8_t tx_data = (uint8_t)(val32 & 0xFF);

        /* Enqueue into TX FIFO if space available */
        if (s->tx_count < 4) {
            s->tx_fifo[s->tx_head] = val32;
            s->tx_head = (s->tx_head + 1) % 4;
            s->tx_count++;
        }

        /* Immediate transmission execution */
        if (s->tx_count > 0) {
            s->tx_tail = (s->tx_tail + 1) % 4;
            s->tx_count--;
        }

        /* Put incoming byte into RX FIFO (Echo/Loopback) */
        if (s->rx_count < 4) {
            s->rx_fifo[s->rx_head] = tx_data;
            s->rx_head = (s->rx_head + 1) % 4;
            s->rx_count++;
        }
        s->popr = tx_data;
        s->sr |= SR_TCF;

        kinetis_spi_update_sr(s);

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
    s->rser = 0;
    s->pushr = 0;
    s->popr = 0;
    s->tx_count = 0;
    s->rx_count = 0;
    s->tx_head = 0;
    s->tx_tail = 0;
    s->rx_head = 0;
    s->rx_tail = 0;
    memset(s->tx_fifo, 0, sizeof(s->tx_fifo));
    memset(s->rx_fifo, 0, sizeof(s->rx_fifo));
    s->sr = SR_TFFF;
    kinetis_spi_update_sr(s);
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
