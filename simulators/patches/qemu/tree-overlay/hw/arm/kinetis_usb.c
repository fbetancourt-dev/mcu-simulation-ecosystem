/*
 * NXP Kinetis Full-Speed USB OTG Controller (USB0) Peripheral Implementation
 *
 * Datasheet: K64 Sub-Family Reference Manual (K64P144M120SF5RM) Chapter 43
 *
 * Copyright (c) 2026 Francisco Betancourt & Antigravity
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/arm/kinetis_usb.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

#define USB_PERID      0x00
#define USB_IDCOMP     0x04
#define USB_REV        0x08
#define USB_ADDINFO    0x0C
#define USB_ISTAT      0x80
#define USB_INTEN      0x84
#define USB_ERRSTAT    0x88
#define USB_ERREN      0x8C
#define USB_STAT       0x90
#define USB_CTL        0x94
#define USB_ADDR       0x98
#define USB_BDTPAGE1   0x9C
#define USB_FRMNUML    0xA0
#define USB_FRMNUMH    0xA4
#define USB_BDTPAGE2   0xB0
#define USB_BDTPAGE3   0xB4
#define USB_ENDPT_BASE 0xC0
#define USB_USBCTRL    0x100
#define USB_USBTRC0    0x108

/* CTL Bits */
#define CTL_USBEN      (1U << 0)
#define CTL_ODDRST     (1U << 1)

/* ISTAT Bits */
#define ISTAT_USBRST   (1U << 0)
#define ISTAT_ERROR    (1U << 1)
#define ISTAT_SOFTOK   (1U << 2)
#define ISTAT_TOKDNE   (1U << 3)
#define ISTAT_SLEEP    (1U << 4)
#define ISTAT_RESUME   (1U << 5)
#define ISTAT_STALL    (1U << 7)

static void kinetis_usb_update_irq(KinetisUSBState *s)
{
    bool level = (s->istat & s->inten) != 0;
    qemu_set_irq(s->irq, level ? 1 : 0);
}

static uint64_t kinetis_usb_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisUSBState *s = opaque;

    if (offset >= USB_ENDPT_BASE && offset <= 0xFC) {
        int ep = (offset - USB_ENDPT_BASE) >> 2;
        if (ep >= 0 && ep < 16) {
            return s->endpt[ep];
        }
    }

    switch (offset) {
    case USB_PERID:
        return 0x04; /* Peripheral ID */
    case USB_IDCOMP:
        return 0xFB; /* Complement: ~0x04 */
    case USB_REV:
        return 0x01; /* Revision 1 */
    case USB_ADDINFO:
        return 0x01; /* Host/Device mode */
    case USB_ISTAT:
        return s->istat;
    case USB_INTEN:
        return s->inten;
    case USB_ERRSTAT:
        return s->errstat;
    case USB_ERREN:
        return s->erren;
    case USB_STAT:
        return s->stat;
    case USB_CTL:
        return s->ctl;
    case USB_ADDR:
        return s->addr;
    case USB_BDTPAGE1:
        return s->bdtpage1;
    case USB_FRMNUML:
        return s->frmnum & 0xFF;
    case USB_FRMNUMH:
        return (s->frmnum >> 8) & 0x07;
    case USB_BDTPAGE2:
        return s->bdtpage2;
    case USB_BDTPAGE3:
        return s->bdtpage3;
    case USB_USBCTRL:
        return s->usbctrl;
    case USB_USBTRC0:
        return s->usbtrc0;
    default:
        return 0;
    }
}

static void kinetis_usb_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisUSBState *s = opaque;
    uint8_t val8 = (uint8_t)value;

    if (offset >= USB_ENDPT_BASE && offset <= 0xFC) {
        int ep = (offset - USB_ENDPT_BASE) >> 2;
        if (ep >= 0 && ep < 16) {
            /*
             * Silicon Truth & NC-76 Invariant:
             * When CTL.USBEN=0, endpoint control registers ENDPTx cannot be modified.
             */
            if (!(s->ctl & CTL_USBEN)) {
                qemu_log_mask(LOG_GUEST_ERROR,
                              "[QEMU USB0] Write to ENDPT%d rejected: controller disabled (CTL.USBEN=0)\n", ep);
                return;
            }
            s->endpt[ep] = val8;
            return;
        }
    }

    switch (offset) {
    case USB_ISTAT:
        /* W1C: writing 1 clears corresponding bit */
        s->istat &= ~val8;
        kinetis_usb_update_irq(s);
        break;
    case USB_INTEN:
        s->inten = val8;
        kinetis_usb_update_irq(s);
        break;
    case USB_ERRSTAT:
        s->errstat &= ~val8;
        break;
    case USB_ERREN:
        s->erren = val8;
        break;
    case USB_CTL:
        s->ctl = val8;
        if (!(val8 & CTL_USBEN)) {
            /* Disabling USBEN resets address and endpoint controls */
            s->addr = 0;
            memset(s->endpt, 0, sizeof(s->endpt));
        }
        break;
    case USB_ADDR:
        /*
         * Silicon Truth & NC-76 Invariant:
         * When CTL.USBEN=0, writes to ADDR are ignored.
         */
        if (!(s->ctl & CTL_USBEN)) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "[QEMU USB0] Write to ADDR rejected: controller disabled (CTL.USBEN=0)\n");
            return;
        }
        s->addr = val8 & 0x7F;
        break;
    case USB_BDTPAGE1:
        s->bdtpage1 = val8;
        break;
    case USB_BDTPAGE2:
        s->bdtpage2 = val8;
        break;
    case USB_BDTPAGE3:
        s->bdtpage3 = val8;
        break;
    case USB_USBCTRL:
        s->usbctrl = val8;
        break;
    case USB_USBTRC0:
        s->usbtrc0 = val8;
        if (val8 & 0x01) { /* USB_RESET trigger */
            s->istat |= ISTAT_USBRST;
            kinetis_usb_update_irq(s);
        }
        break;
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_usb_ops = {
    .read = kinetis_usb_read,
    .write = kinetis_usb_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

static void kinetis_usb_reset(DeviceState *dev)
{
    KinetisUSBState *s = KINETIS_USB(dev);

    s->istat = 0;
    s->inten = 0;
    s->errstat = 0;
    s->erren = 0;
    s->stat = 0;
    s->ctl = 0; /* USBEN=0 at reset */
    s->addr = 0;
    s->bdtpage1 = 0;
    s->bdtpage2 = 0;
    s->bdtpage3 = 0;
    s->frmnum = 0;
    memset(s->endpt, 0, sizeof(s->endpt));
    s->usbctrl = 0xC0; /* SUSP=1, PDE=1 */
    s->usbtrc0 = 0;
    qemu_set_irq(s->irq, 0);
}

static void kinetis_usb_init(Object *obj)
{
    KinetisUSBState *s = KINETIS_USB(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &kinetis_usb_ops, s,
                          "kinetis-usb", 0x1000);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);
}

static const Property kinetis_usb_properties[] = {
    DEFINE_PROP_STRING("name", KinetisUSBState, name),
};

static void kinetis_usb_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, kinetis_usb_reset);
    device_class_set_props(dc, kinetis_usb_properties);
}

static const TypeInfo kinetis_usb_info = {
    .name          = TYPE_KINETIS_USB,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisUSBState),
    .instance_init = kinetis_usb_init,
    .class_init    = kinetis_usb_class_init,
};

static void kinetis_usb_register_types(void)
{
    type_register_static(&kinetis_usb_info);
}

type_init(kinetis_usb_register_types)
