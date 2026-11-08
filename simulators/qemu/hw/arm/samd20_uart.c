/*
 * Microchip SAM D20 SERCOM UART Controller Model for QEMU
 *
 * Based on Antmicro Renode SAMD20_UART.cs implementation.
 * Includes VMStateDescription for live migration / snapshot resilience.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd20_uart.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/qdev-properties-system.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* Register Offsets */
#define SAMD20_UART_CTRLA       0x00
#define SAMD20_UART_CTRLB       0x04
#define SAMD20_UART_DBGCTRL     0x08
#define SAMD20_UART_BAUD        0x0A
#define SAMD20_UART_INTENCLR    0x0C
#define SAMD20_UART_INTENSET    0x0D
#define SAMD20_UART_INTFLAG     0x0E
#define SAMD20_UART_STATUS      0x10
#define SAMD20_UART_DATA        0x18

/* CTRLA Bits */
#define CTRLA_SWRST   (1U << 0)
#define CTRLA_ENABLE  (1U << 1)

/* CTRLB Bits */
#define CTRLB_TXEN    (1U << 16)
#define CTRLB_RXEN    (1U << 17)

/* INT Bits */
#define INT_DRE       (1U << 0)
#define INT_TXC       (1U << 1)
#define INT_RXC       (1U << 2)
#define INT_RXS       (1U << 3)

static void samd20_uart_update_irq(SAMD20UARTState *s)
{
    bool dre = (s->inten & INT_DRE) != 0;
    bool txc = (s->inten & INT_TXC) && (s->intflag & INT_TXC);
    bool rxc = (s->inten & INT_RXC) && (s->rx_count > 0);
    bool rxs = (s->inten & INT_RXS) && (s->intflag & INT_RXS);

    qemu_set_irq(s->irq, dre || txc || rxc || rxs);
}

static void samd20_uart_reset(DeviceState *dev)
{
    SAMD20UARTState *s = SAMD20_UART(dev);

    s->ctrla = 0;
    s->ctrlb = 0;
    s->dbgctrl = 0;
    s->baud = 0;
    s->inten = 0;
    s->intflag = INT_DRE;
    s->status = 0;

    s->rx_head = 0;
    s->rx_tail = 0;
    s->rx_count = 0;

    samd20_uart_update_irq(s);
}

static int samd20_uart_can_receive(void *opaque)
{
    SAMD20UARTState *s = opaque;
    if (!(s->ctrla & CTRLA_ENABLE) || !(s->ctrlb & CTRLB_RXEN)) {
        return 0;
    }
    return (s->rx_count < SAMD20_UART_FIFO_SIZE) ? 1 : 0;
}

static void samd20_uart_receive(void *opaque, const uint8_t *buf, int size)
{
    SAMD20UARTState *s = opaque;

    if (!(s->ctrla & CTRLA_ENABLE) || !(s->ctrlb & CTRLB_RXEN)) {
        return;
    }

    for (int i = 0; i < size; i++) {
        if (s->rx_count < SAMD20_UART_FIFO_SIZE) {
            s->rx_fifo[s->rx_head] = buf[i];
            s->rx_head = (s->rx_head + 1) % SAMD20_UART_FIFO_SIZE;
            s->rx_count++;
            s->intflag |= INT_RXC | INT_RXS;
        } else {
            s->status |= (1U << 2); /* BUFOVF */
            break;
        }
    }

    samd20_uart_update_irq(s);
}

static uint64_t samd20_uart_read(void *opaque, hwaddr offset, unsigned size)
{
    SAMD20UARTState *s = opaque;
    uint32_t val = 0;

    switch (offset) {
    case SAMD20_UART_CTRLA:
        val = s->ctrla;
        break;
    case SAMD20_UART_CTRLB:
        val = s->ctrlb;
        break;
    case SAMD20_UART_DBGCTRL:
        val = s->dbgctrl;
        break;
    case SAMD20_UART_BAUD:
        val = s->baud;
        break;
    case SAMD20_UART_INTENCLR:
    case SAMD20_UART_INTENSET:
        val = s->inten;
        break;
    case SAMD20_UART_INTFLAG:
        val = s->intflag;
        if (s->rx_count > 0) {
            val |= INT_RXC;
        }
        val |= INT_DRE;
        break;
    case SAMD20_UART_STATUS:
        val = s->status;
        break;
    case SAMD20_UART_DATA:
        if (s->rx_count > 0) {
            val = s->rx_fifo[s->rx_tail];
            s->rx_tail = (s->rx_tail + 1) % SAMD20_UART_FIFO_SIZE;
            s->rx_count--;
            if (s->rx_count == 0) {
                s->intflag &= ~INT_RXC;
            }
            samd20_uart_update_irq(s);
            qemu_chr_fe_accept_input(&s->chr);
        } else {
            val = 0;
        }
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "%s: Unhandled read offset 0x%" HWADDR_PRIx "\n",
                      __func__, offset);
        break;
    }

    return val;
}

static void samd20_uart_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    SAMD20UARTState *s = opaque;
    uint8_t ch;

    switch (offset) {
    case SAMD20_UART_CTRLA:
        if (value & CTRLA_SWRST) {
            samd20_uart_reset(DEVICE(s));
            return;
        }
        s->ctrla = (uint32_t)value;
        break;
    case SAMD20_UART_CTRLB:
        s->ctrlb = (uint32_t)value;
        break;
    case SAMD20_UART_DBGCTRL:
        s->dbgctrl = (uint32_t)value;
        break;
    case SAMD20_UART_BAUD:
        s->baud = (uint16_t)value;
        break;
    case SAMD20_UART_INTENCLR:
        s->inten &= ~(uint8_t)value;
        samd20_uart_update_irq(s);
        break;
    case SAMD20_UART_INTENSET:
        s->inten |= (uint8_t)value;
        samd20_uart_update_irq(s);
        break;
    case SAMD20_UART_INTFLAG:
        if (value & INT_TXC) {
            s->intflag &= ~INT_TXC;
        }
        if (value & INT_RXS) {
            s->intflag &= ~INT_RXS;
        }
        samd20_uart_update_irq(s);
        break;
    case SAMD20_UART_STATUS:
        s->status &= ~(uint16_t)value;
        break;
    case SAMD20_UART_DATA:
        ch = (uint8_t)value;
        if ((s->ctrla & CTRLA_ENABLE) && (s->ctrlb & CTRLB_TXEN)) {
            qemu_chr_fe_write_all(&s->chr, &ch, 1);
            s->intflag |= INT_TXC;
            samd20_uart_update_irq(s);
        }
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "%s: Unhandled write offset 0x%" HWADDR_PRIx " val 0x%" PRIx64 "\n",
                      __func__, offset, value);
        break;
    }
}

static const MemoryRegionOps samd20_uart_ops = {
    .read = samd20_uart_read,
    .write = samd20_uart_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static int samd20_uart_post_load(void *opaque, int version_id)
{
    SAMD20UARTState *s = opaque;
    if (s->rx_head >= SAMD20_UART_FIFO_SIZE) {
        s->rx_head = 0;
    }
    if (s->rx_tail >= SAMD20_UART_FIFO_SIZE) {
        s->rx_tail = 0;
    }
    if (s->rx_count > SAMD20_UART_FIFO_SIZE) {
        s->rx_count = SAMD20_UART_FIFO_SIZE;
    }
    samd20_uart_update_irq(s);
    return 0;
}

static const VMStateDescription vmstate_samd20_uart = {
    .name = "samd20-uart",
    .version_id = 1,
    .minimum_version_id = 1,
    .post_load = samd20_uart_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(ctrla, SAMD20UARTState),
        VMSTATE_UINT32(ctrlb, SAMD20UARTState),
        VMSTATE_UINT32(dbgctrl, SAMD20UARTState),
        VMSTATE_UINT16(baud, SAMD20UARTState),
        VMSTATE_UINT8(inten, SAMD20UARTState),
        VMSTATE_UINT8(intflag, SAMD20UARTState),
        VMSTATE_UINT16(status, SAMD20UARTState),
        VMSTATE_BUFFER(rx_fifo, SAMD20UARTState),
        VMSTATE_UINT32(rx_head, SAMD20UARTState),
        VMSTATE_UINT32(rx_tail, SAMD20UARTState),
        VMSTATE_UINT32(rx_count, SAMD20UARTState),
        VMSTATE_END_OF_LIST()
    }
};

static void samd20_uart_realize(DeviceState *dev, Error **errp)
{
    SAMD20UARTState *s = SAMD20_UART(dev);

    memory_region_init_io(&s->iomem, OBJECT(s), &samd20_uart_ops, s,
                          s->name ? s->name : TYPE_SAMD20_UART, 0x100);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->iomem);
    sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->irq);

    qemu_chr_fe_set_handlers(&s->chr, samd20_uart_can_receive,
                             samd20_uart_receive, NULL, NULL,
                             s, NULL, true);
}

static const Property samd20_uart_properties[] = {
    DEFINE_PROP_CHR("chardev", SAMD20UARTState, chr),
    DEFINE_PROP_STRING("name", SAMD20UARTState, name),
};

static void samd20_uart_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = samd20_uart_realize;
    dc->vmsd = &vmstate_samd20_uart;
    device_class_set_legacy_reset(dc, samd20_uart_reset);
    device_class_set_props(dc, samd20_uart_properties);
}

static const TypeInfo samd20_uart_info = {
    .name          = TYPE_SAMD20_UART,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMD20UARTState),
    .class_init    = samd20_uart_class_init,
};

static void samd20_uart_register_types(void)
{
    type_register_static(&samd20_uart_info);
}

type_init(samd20_uart_register_types)
