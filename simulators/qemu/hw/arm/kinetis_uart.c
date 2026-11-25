/*
 * NXP Kinetis Universal Asynchronous Receiver/Transmitter (UART) Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/kinetis_uart.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/qdev-properties-system.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

#define UART_BDH   0x00
#define UART_BDL   0x01
#define UART_C1    0x02
#define UART_C2    0x03
#define UART_S1    0x04
#define UART_S2    0x05
#define UART_C3    0x06
#define UART_D     0x07
#define UART_C4    0x0A
#define UART_MODEM 0x0D

/* S1 Flags */
#define S1_TDRE    (1U << 7)
#define S1_TC      (1U << 6)
#define S1_RDRF    (1U << 5)
#define S1_OR      (1U << 3)
#define S1_FE      (1U << 1)

/* C1 Flags */
#define C1_LOOPS   (1U << 7)

/* C2 Flags */
#define C2_TIE     (1U << 7)
#define C2_TCIE    (1U << 6)
#define C2_RIE     (1U << 5)
#define C2_TE      (1U << 3)
#define C2_RE      (1U << 2)

static void kinetis_uart_update_irq(KinetisUartState *s)
{
    bool level = false;

    if ((s->c2 & C2_TIE) && (s->s1 & S1_TDRE)) {
        level = true;
    }
    if ((s->c2 & C2_TCIE) && (s->s1 & S1_TC)) {
        level = true;
    }
    if ((s->c2 & C2_RIE) && (s->s1 & S1_RDRF)) {
        level = true;
    }
    if ((s->bdh & UART_BDH_LBKDIE) && (s->s2 & UART_S2_LBKDIF)) {
        level = true;
    }

    qemu_set_irq(s->irq, level ? 1 : 0);
}

static uint64_t kinetis_uart_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisUartState *s = opaque;
    uint8_t val = 0;

    switch (offset) {
    case UART_BDH:
        val = s->bdh;
        break;
    case UART_BDL:
        val = s->bdl;
        break;
    case UART_C1:
        val = s->c1;
        break;
    case UART_C2:
        val = s->c2;
        break;
    case UART_S1:
        val = s->s1;
        break;
    case UART_S2:
        val = s->s2;
        break;
    case UART_C3:
        val = s->c3;
        break;
    case UART_D:
        s->s1 &= ~S1_OR;
        if (s->rx_count > 0) {
            val = s->rx_fifo[s->rx_tail];
            s->rx_tail = (s->rx_tail + 1) % KINETIS_UART_RX_FIFO_SIZE;
            s->rx_count--;
            if (s->rx_count == 0) {
                s->s1 &= ~S1_RDRF;
            }
            kinetis_uart_update_irq(s);
            qemu_chr_fe_accept_input(&s->chr);
        } else {
            val = s->d;
            s->s1 &= ~S1_RDRF;
            kinetis_uart_update_irq(s);
        }
        break;
    case UART_C4:
        val = s->c4;
        break;
    case UART_MODEM:
        val = (s->modem & 0x0F) | (s->rts_pin ? 0x80 : 0x00);
        break;
    default:
        break;
    }
    return val;
}

static void kinetis_uart_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisUartState *s = opaque;
    uint8_t val8 = value & 0xFF;

    switch (offset) {
    case UART_BDH:
        s->bdh = val8;
        kinetis_uart_update_irq(s);
        break;
    case UART_BDL:
        s->bdl = val8;
        break;
    case UART_C1:
        s->c1 = val8;
        break;
    case UART_C2:
        s->c2 = val8;
        if ((s->c2 & C2_TE) && (val8 & UART_C2_SBK)) {
            /* If LIN break detect is enabled, loopback detects the break */
            if (s->s2 & UART_S2_LBKDE) {
                s->s2 |= UART_S2_LBKDIF;
            }
        }
        kinetis_uart_update_irq(s);
        break;
    case UART_S1:
        /* Most S1 flags are read-only or cleared by read S1 then access D */
        break;
    case UART_S2:
        /* LBKDIF (bit 1) is W1C: writing 1 clears the flag, writing 0 retains it */
        if (val8 & UART_S2_LBKDIF) {
            s->s2 &= ~UART_S2_LBKDIF;
        }
        /* Update configurable control bits such as LBKDE (bit 2) */
        s->s2 = (s->s2 & ~UART_S2_LBKDE) | (val8 & UART_S2_LBKDE);
        kinetis_uart_update_irq(s);
        break;
    case UART_C3:
        s->c3 = val8;
        break;
    case UART_D:
        if (!(s->c2 & C2_TE)) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "%s: Write to UART_D while transmitter disabled (TE=0)\n",
                          __func__);
            s->rts_pin = false;
            break;
        }
        s->d = val8;
        {
            bool txrtse = (s->modem & UART_MODEM_TXRTSE) != 0;
            bool active_pol = (s->modem & UART_MODEM_TXRTSPOL) != 0;

            if (txrtse) {
                /* Hardware automatically asserts RTS/DE active before byte transmission */
                s->rts_pin = active_pol;
            }

            if (s->c1 & C1_LOOPS) {
                if (s->c2 & C2_RE) {
                    if (s->rx_count < KINETIS_UART_RX_FIFO_SIZE) {
                        s->rx_fifo[s->rx_head] = val8;
                        s->rx_head = (s->rx_head + 1) % KINETIS_UART_RX_FIFO_SIZE;
                        s->rx_count++;
                        s->s1 |= S1_RDRF;
                    } else {
                        s->s1 |= S1_OR;
                    }
                }
            } else if (qemu_chr_fe_backend_connected(&s->chr)) {
                qemu_chr_fe_write_all(&s->chr, &val8, 1);
            }

            if (txrtse) {
                /* Once transmission completes and S1[TC]=1, hardware deasserts RTS/DE */
                s->rts_pin = !active_pol;
            }

            s->s1 |= S1_TDRE | S1_TC;
            kinetis_uart_update_irq(s);
        }
        break;
    case UART_C4:
        s->c4 = val8;
        break;
    case UART_MODEM:
        s->modem = val8 & 0x0F;
        break;
    default:
        break;
    }
}

static int kinetis_uart_can_receive(void *opaque)
{
    KinetisUartState *s = opaque;
    return s->rx_count < KINETIS_UART_RX_FIFO_SIZE;
}

static void kinetis_uart_receive(void *opaque, const uint8_t *buf, int size)
{
    KinetisUartState *s = opaque;

    if (!(s->c2 & C2_RE)) {
        return;
    }

    for (int i = 0; i < size; i++) {
        if (s->rx_count < KINETIS_UART_RX_FIFO_SIZE) {
            s->rx_fifo[s->rx_head] = buf[i];
            s->rx_head = (s->rx_head + 1) % KINETIS_UART_RX_FIFO_SIZE;
            s->rx_count++;
            s->s1 |= S1_RDRF;
        }
    }

    kinetis_uart_update_irq(s);
}

static const MemoryRegionOps kinetis_uart_ops = {
    .read = kinetis_uart_read,
    .write = kinetis_uart_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void kinetis_uart_init(Object *obj)
{
    KinetisUartState *s = KINETIS_UART(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &kinetis_uart_ops, s,
                          "kinetis.uart", 0x1000);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);

    s->s1 = S1_TDRE | S1_TC;
    s->bdl = 0x04;
    s->modem = 0;
    s->rts_pin = false;
}

static void kinetis_uart_realize(DeviceState *dev, Error **errp)
{
    KinetisUartState *s = KINETIS_UART(dev);
    qemu_chr_fe_set_handlers(&s->chr, kinetis_uart_can_receive,
                             kinetis_uart_receive, NULL, NULL,
                             s, NULL, true);
}

static void kinetis_uart_reset(DeviceState *dev)
{
    KinetisUartState *s = KINETIS_UART(dev);
    s->bdh = 0;
    s->bdl = 0x04;
    s->c1 = 0;
    s->c2 = 0;
    s->s1 = S1_TDRE | S1_TC;
    s->s2 = 0;
    s->c3 = 0;
    s->d = 0;
    s->c4 = 0;
    s->rx_head = 0;
    s->rx_tail = 0;
    s->rx_count = 0;
}

static const Property kinetis_uart_properties[] = {
    DEFINE_PROP_CHR("chardev", KinetisUartState, chr),
    DEFINE_PROP_STRING("name", KinetisUartState, name),
};

static void kinetis_uart_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = kinetis_uart_realize;
    device_class_set_legacy_reset(dc, kinetis_uart_reset);
    device_class_set_props(dc, kinetis_uart_properties);
}

static const TypeInfo kinetis_uart_info = {
    .name          = TYPE_KINETIS_UART,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisUartState),
    .instance_init = kinetis_uart_init,
    .class_init    = kinetis_uart_class_init,
};

static void kinetis_uart_register_types(void)
{
    type_register_static(&kinetis_uart_info);
}

type_init(kinetis_uart_register_types)
