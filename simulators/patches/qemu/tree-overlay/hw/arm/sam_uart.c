/*
 * Microchip SAM UART / USART Controller Model for QEMU
 *
 * Compatible with SAM_USART / UART in ATSAME70 / SAM4S.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/sam_uart.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/qdev-properties-system.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* Register Offsets */
#define US_CR    0x00  /* Control Register */
#define US_MR    0x04  /* Mode Register */
#define US_IER   0x08  /* Interrupt Enable Register */
#define US_IDR   0x0C  /* Interrupt Disable Register */
#define US_IMR   0x10  /* Interrupt Mask Register */
#define US_CSR   0x14  /* Channel Status Register */
#define US_RHR   0x18  /* Receiver Holding Register */
#define US_THR   0x1C  /* Transmitter Holding Register */
#define US_BRGR  0x20  /* Baud Rate Generator Register */

/* US_CR Bits */
#define US_CR_RSTRX    (1 << 2)
#define US_CR_RSTTX    (1 << 3)
#define US_CR_RXEN     (1 << 4)
#define US_CR_RXDIS    (1 << 5)
#define US_CR_TXEN     (1 << 6)
#define US_CR_TXDIS    (1 << 7)
#define US_CR_RSTSTA   (1 << 8)

/* US_CSR / US_IER / US_IDR / US_IMR Bits */
#define US_CSR_RXRDY   (1 << 0)
#define US_CSR_TXRDY   (1 << 1)
#define US_CSR_OVRE    (1 << 5)
#define US_CSR_FRAME   (1 << 6)
#define US_CSR_PARE    (1 << 7)
#define US_CSR_TXEMPTY (1 << 9)

static void sam_uart_update_irq(SamUartState *s)
{
    bool level = (s->csr & s->imr) != 0;
    qemu_set_irq(s->irq, level);
}

static int sam_uart_can_receive(void *opaque)
{
    SamUartState *s = opaque;
    /* Can receive if receiver is enabled and RXRDY is not already asserted */
    if ((s->cr & US_CR_RXEN) && !(s->csr & US_CSR_RXRDY)) {
        return 1;
    }
    return 0;
}

static void sam_uart_receive(void *opaque, const uint8_t *buf, int size)
{
    SamUartState *s = opaque;
    if (size > 0 && (s->cr & US_CR_RXEN)) {
        s->rhr = buf[0];
        s->csr |= US_CSR_RXRDY;
        sam_uart_update_irq(s);
    }
}

static uint64_t sam_uart_read(void *opaque, hwaddr offset, unsigned size)
{
    SamUartState *s = opaque;
    uint32_t val = 0;

    switch (offset) {
    case US_CR:
        /* DS60001527D §44.7.1: US_CR is Write-Only */
        val = 0;
        break;
    case US_MR:
        val = s->mr;
        break;
    case US_IMR:
        val = s->imr;
        break;
    case US_CSR:
        val = s->csr;
        break;
    case US_RHR:
        val = s->rhr;
        s->csr &= ~US_CSR_RXRDY;
        sam_uart_update_irq(s);
        qemu_chr_fe_accept_input(&s->chr);
        break;
    case US_BRGR:
        val = s->brgr;
        break;
    case 0x24: /* US_RTOR / UART_CMPR */
        val = s->rtor;
        break;
    case 0x28: /* US_TTGR */
        val = s->is_usart ? s->ttgr : 0;
        break;
    case 0x40: /* US_FIDI */
        val = s->is_usart ? s->fidi : 0;
        break;
    case 0x4C: /* US_IF */
        val = s->is_usart ? s->if_reg : 0;
        break;
    case 0x50: /* US_MAN */
        val = s->is_usart ? s->man : 0;
        break;
    case 0x54: /* US_LINMR */
        val = s->is_usart ? s->linmr : 0;
        break;
    case 0x58: /* US_LINIR */
        val = s->is_usart ? s->linir : 0;
        break;
    case 0x5C: /* US_LINBRR */
        val = s->is_usart ? s->linbrr : 0;
        break;
    case 0xFC: /* US_VERSION / UART_VERSION */
        val = 0x00000830U;
        break;
    case 0xE4: /* US_WPMR */
        val = s->wpmr & 1U;
        break;
    case 0xE8: /* US_WPSR (USART only; UART has no WPSR) */
        if (s->is_usart) {
            val = s->wpsr;
            s->wpsr = 0;
        }
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "%s: Unimplemented read at offset 0x%" HWADDR_PRIx "\n",
                      __func__, offset);
        break;
    }
    return val;
}

static void sam_uart_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    SamUartState *s = opaque;
    uint32_t val32 = value;

    switch (offset) {
    case US_CR:
        if (val32 & US_CR_RSTRX) {
            s->cr &= ~US_CR_RXEN;
            s->csr &= ~US_CSR_RXRDY;
        }
        if (val32 & US_CR_RSTTX) {
            s->cr &= ~US_CR_TXEN;
            s->rts_level = false;
            s->csr &= ~US_CSR_RTS_IMAGE;
        }
        if (val32 & US_CR_RXEN) {
            s->cr |= US_CR_RXEN;
        }
        if (val32 & US_CR_RXDIS) {
            s->cr &= ~US_CR_RXEN;
        }
        if (val32 & US_CR_TXEN) {
            s->cr |= US_CR_TXEN;
            s->csr |= (US_CSR_TXRDY | US_CSR_TXEMPTY);
        }
        if (val32 & US_CR_TXDIS) {
            s->cr &= ~US_CR_TXEN;
            s->rts_level = false;
            s->csr &= ~US_CSR_RTS_IMAGE;
        }
        if (val32 & US_CR_RSTSTA) {
            s->csr &= ~(US_CSR_OVRE | US_CSR_FRAME | US_CSR_PARE |
                         US_CSR_LINBK | US_CSR_LINID | US_CSR_LINTC);
        }
        if (val32 & US_CR_RTSEN) {
            s->rts_level = true;
            s->csr |= US_CSR_RTS_IMAGE;
        }
        if (val32 & US_CR_RTSDIS) {
            s->rts_level = false;
            s->csr &= ~US_CSR_RTS_IMAGE;
        }
        sam_uart_update_irq(s);
        break;

    case US_MR:
        if (s->wpmr & 1U) {
            s->wpsr = 1U | ((uint32_t)offset << 8);
            break;
        }
        s->mr = s->is_usart ? (val32 & 0xF7FFFFFFU) : (val32 & 0x0000DE10U);
        break;

    case US_IER:
        s->imr = (s->imr | val32) & (s->is_usart ? 0xFFFFFFFFU : 0x000082E3U);
        sam_uart_update_irq(s);
        break;

    case US_IDR:
        s->imr = (s->imr & ~val32) & (s->is_usart ? 0xFFFFFFFFU : 0x000082E3U);
        sam_uart_update_irq(s);
        break;

    case US_THR:
        if (!(s->cr & US_CR_TXEN)) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "%s: Write to THR while transmitter disabled (TXEN=0)\n",
                          __func__);
            s->rts_level = false;
            s->csr &= ~US_CSR_RTS_IMAGE;
            break;
        }
        s->thr = val32 & 0xFF;
        {
            uint8_t ch = (uint8_t)s->thr;
            bool is_rs485 = ((s->mr & US_MR_MODE_MASK) == US_MR_MODE_RS485);
            bool is_lin_mstr = ((s->mr & US_MR_MODE_MASK) == US_MR_MODE_LIN_MSTR);

            if (is_rs485) {
                /* Hardware automatically asserts RTS/DE active before driving the bus */
                s->rts_level = true;
                s->csr |= US_CSR_RTS_IMAGE;
            }

            if (is_lin_mstr) {
                /* Hardware automatically drives Synch Break and sets LINBK & LINTC */
                s->csr |= (US_CSR_LINBK | US_CSR_LINTC);
                if (ch == 0x55 || ch == 0x20 || (ch & 0xC0) != 0) {
                    s->csr |= US_CSR_LINID;
                }
            }

            /* Route to local RX holding register if CHMODE == 0x2 (Local Loopback) */
            if (((s->mr >> 14) & 0x3) == 0x2) {
                if (s->cr & US_CR_RXEN) {
                    if (s->csr & US_CSR_RXRDY) {
                        s->csr |= US_CSR_OVRE;
                    } else {
                        s->rhr = ch;
                        s->csr |= US_CSR_RXRDY;
                    }
                }
            } else {
                /* Send byte out to chardev */
                qemu_chr_fe_write_all(&s->chr, &ch, 1);
            }

            if (is_rs485) {
                /*
                 * Once transmission completes and TXEMPTY asserts, the hardware
                 * automatically deasserts the RTS/DE line back to High-Z / Receive mode.
                 */
                s->rts_level = false;
                s->csr &= ~US_CSR_RTS_IMAGE;
            }

            s->csr |= (US_CSR_TXRDY | US_CSR_TXEMPTY);
            sam_uart_update_irq(s);
        }
        break;

    case US_BRGR:
        if (s->wpmr & 1U) {
            s->wpsr = 1U | ((uint32_t)offset << 8);
            break;
        }
        s->brgr = s->is_usart ? (val32 & 0x0007FFFFU) : (val32 & 0x0000FFFFU);
        break;

    case 0x24: /* US_RTOR / UART_CMPR */
        if (s->wpmr & 1U) {
            s->wpsr = 1U | ((uint32_t)offset << 8);
            break;
        }
        s->rtor = s->is_usart ? (val32 & 0xFFFFU) : (val32 & 0x00FF50FFU);
        break;

    case 0x28: /* US_TTGR */
        if (s->is_usart) {
            if (s->wpmr & 1U) {
                s->wpsr = 1U | ((uint32_t)offset << 8);
                break;
            }
            s->ttgr = val32 & 0xFFU;
        }
        break;

    case 0x40: /* US_FIDI */
        if (s->is_usart) {
            if (s->wpmr & 1U) {
                s->wpsr = 1U | ((uint32_t)offset << 8);
                break;
            }
            s->fidi = val32 & 0x7FFU;
        }
        break;

    case 0x4C: /* US_IF */
        if (s->is_usart) {
            if (s->wpmr & 1U) {
                s->wpsr = 1U | ((uint32_t)offset << 8);
                break;
            }
            s->if_reg = val32 & 0xFFU;
        }
        break;

    case 0x50: /* US_MAN */
        if (s->is_usart) {
            if (s->wpmr & 1U) {
                s->wpsr = 1U | ((uint32_t)offset << 8);
                break;
            }
            s->man = val32 & 0xF30F130FU;
        }
        break;

    case 0x54: /* US_LINMR */
        if (s->is_usart) {
            s->linmr = val32 & 0x0003FFFFU;
        }
        break;

    case 0x58: /* US_LINIR */
        if (s->is_usart) {
            s->linir = val32 & 0xFFU;
        }
        break;

    case 0xE4: /* US_WPMR / UART_WPMR */
    {
        uint32_t expected_key = s->is_usart ? 0x555341U : 0x554152U; /* "USA" vs "UAR" */
        if ((val32 >> 8) == expected_key) {
            s->wpmr = val32 & 1U;
        } else if (s->is_usart && (s->wpmr & 1U)) {
            s->wpsr = 1U | (0xE4U << 8);
        }
        break;
    }

    default:
        qemu_log_mask(LOG_UNIMP, "%s: Unimplemented write 0x%x at offset 0x%" HWADDR_PRIx "\n",
                      __func__, val32, offset);
        break;
    }
}

static const MemoryRegionOps sam_uart_ops = {
    .read = sam_uart_read,
    .write = sam_uart_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
};

static void sam_uart_reset(DeviceState *dev)
{
    SamUartState *s = SAM_UART(dev);
    s->cr = 0;
    s->mr = 0;
    s->ier = 0;
    s->idr = 0;
    s->imr = 0;
    /* DS60001527D §44.7.10: US_CSR resets to 0x00000000 (TXRDY/TXEMPTY set on TXEN) */
    s->csr = 0;
    s->rts_level = false;
    s->rhr = 0;
    s->thr = 0;
    s->brgr = 0;
    s->rtor = 0;
    s->ttgr = 0;
    s->fidi = 0x174U;
    s->if_reg = 0;
    s->man = 0xB0011004U;
    s->linmr = 0;
    s->linir = 0;
    s->linbrr = 0;
    s->wpmr = 0;
    s->wpsr = 0;
    qemu_set_irq(s->irq, 0);
}

static void sam_uart_realize(DeviceState *dev, Error **errp)
{
    SamUartState *s = SAM_UART(dev);

    qemu_chr_fe_set_handlers(&s->chr, sam_uart_can_receive,
                             sam_uart_receive, NULL, NULL,
                             s, NULL, true);
}

static void sam_uart_init(Object *obj)
{
    SamUartState *s = SAM_UART(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &sam_uart_ops, s, TYPE_SAM_UART, 0x100);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);
    s->name = g_strdup("UART0");
}

static const Property sam_uart_properties[] = {
    DEFINE_PROP_CHR("chardev", SamUartState, chr),
    DEFINE_PROP_STRING("name", SamUartState, name),
    DEFINE_PROP_BOOL("is-usart", SamUartState, is_usart, false),
};

static void sam_uart_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = sam_uart_realize;
    device_class_set_legacy_reset(dc, sam_uart_reset);
    device_class_set_props(dc, sam_uart_properties);
}

static const TypeInfo sam_uart_info = {
    .name          = TYPE_SAM_UART,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamUartState),
    .instance_init = sam_uart_init,
    .class_init    = sam_uart_class_init,
};

static void sam_uart_register_types(void)
{
    type_register_static(&sam_uart_info);
}

type_init(sam_uart_register_types)
