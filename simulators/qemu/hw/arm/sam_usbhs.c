/*
 * Microchip ATSAME70 USBHS (High-Speed USB Device/Host) Model
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/sam_usbhs.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/module.h"

#define USBHS_CTRL_FRZCLK (1U << 14)
#define USBHS_CTRL_USBE   (1U << 15)
#define USBHS_CTRL_UIMOD  (1U << 25)
#define USBHS_SR_CLKUSABLE (1U << 14)

static void sam_usbhs_update_irq(SamUSBHSState *s)
{
    bool active = (s->ctrl & USBHS_CTRL_USBE) && ((s->devisr & s->devimr) != 0);
    qemu_set_irq(s->irq, active ? 1 : 0);
}

static bool sam_usbhs_is_enabled(SamUSBHSState *s)
{
    return (s->ctrl & USBHS_CTRL_USBE) && !(s->ctrl & USBHS_CTRL_FRZCLK);
}

static uint64_t sam_usbhs_read(void *opaque, hwaddr offset, unsigned size)
{
    SamUSBHSState *s = SAM_USBHS(opaque);

    switch (offset) {
    case 0x0000: /* USBHS_DEVCTRL */
        return s->devctrl;
    case 0x0004: /* USBHS_DEVISR */
        return s->devisr;
    case 0x0010: /* USBHS_DEVIMR */
        return s->devimr;
    case 0x001C: /* USBHS_DEVEPT */
        return s->devept;
    case 0x0020: /* USBHS_DEVFNUM */
        return 0;
    case 0x0800: /* USBHS_CTRL */
        return s->ctrl;
    case 0x0804: { /* USBHS_SR */
        uint32_t sr = 0x00000400U | s->sr_flags; /* Reset value per DS60001527D §39.6.2 */
        if (s->ctrl & USBHS_CTRL_USBE) {
            sr |= (0x1U << 12); /* SPEED = 1 (High-Speed) */
            if (!(s->ctrl & USBHS_CTRL_FRZCLK)) {
                sr |= USBHS_SR_CLKUSABLE;
            }
        }
        return sr;
    }
    case 0x08FC: /* USBHS_VERSION */
        return 0x00000303U;
    default:
        if (offset >= 0x0100 && offset < 0x0128 && (offset & 3) == 0) {
            return s->deveptcfg[(offset - 0x0100) >> 2];
        }
        if (offset >= 0x0130 && offset < 0x0158 && (offset & 3) == 0) {
            uint32_t ep = (offset - 0x0130) >> 2;
            uint32_t cfgok = (s->deveptcfg[ep] & 0x2U) ? (1U << 15) : 0;
            return s->deveptisr[ep] | cfgok;
        }
        if (offset >= 0x01C0 && offset < 0x01E8 && (offset & 3) == 0) {
            return s->deveptimr[(offset - 0x01C0) >> 2];
        }
        return 0;
    }
}

static void sam_usbhs_write(void *opaque, hwaddr offset, uint64_t value,
                            unsigned size)
{
    SamUSBHSState *s = SAM_USBHS(opaque);
    uint32_t val = (uint32_t)value;

    switch (offset) {
    case 0x0800: /* USBHS_CTRL */
        s->ctrl = val & 0x0300C110U;
        if (!(s->ctrl & USBHS_CTRL_USBE)) {
            s->devctrl = 0x00000100; /* DETACH=1 */
            s->devisr = 0;
            s->devimr = 0;
            s->devept = 0;
            memset(s->deveptcfg, 0, sizeof(s->deveptcfg));
            memset(s->deveptisr, 0, sizeof(s->deveptisr));
            memset(s->deveptimr, 0, sizeof(s->deveptimr));
        }
        sam_usbhs_update_irq(s);
        break;
    case 0x0000: /* USBHS_DEVCTRL */
        if (!sam_usbhs_is_enabled(s)) {
            return;
        }
        s->devctrl = val & 0x0000FFFFU;
        break;
    case 0x0008: /* USBHS_DEVICR (W1C) */
        s->devisr &= ~val;
        sam_usbhs_update_irq(s);
        break;
    case 0x000C: /* USBHS_DEVIFR (W1S) */
        if (!sam_usbhs_is_enabled(s)) {
            return;
        }
        s->devisr |= val;
        sam_usbhs_update_irq(s);
        break;
    case 0x0014: /* USBHS_DEVIDR */
        s->devimr &= ~(val & 0xFE3FF07FU);
        sam_usbhs_update_irq(s);
        break;
    case 0x0018: /* USBHS_DEVIER */
        s->devimr |= (val & 0xFE3FF07FU);
        sam_usbhs_update_irq(s);
        break;
    case 0x001C: /* USBHS_DEVEPT */
        if (!sam_usbhs_is_enabled(s)) {
            return;
        }
        s->devept = val & 0x03FF03FFU;
        break;
    case 0x0808: /* USBHS_SCR */
        s->sr_flags &= ~val;
        break;
    case 0x080C: /* USBHS_SFR */
        s->sr_flags |= val;
        break;
    default:
        if (offset >= 0x0100 && offset < 0x0128 && (offset & 3) == 0) {
            if (!sam_usbhs_is_enabled(s)) {
                return;
            }
            s->deveptcfg[(offset - 0x0100) >> 2] = val & 0x00007B7EU;
        } else if (offset >= 0x0160 && offset < 0x0188 && (offset & 3) == 0) {
            if (sam_usbhs_is_enabled(s)) {
                s->deveptisr[(offset - 0x0160) >> 2] &= ~val;
            }
        } else if (offset >= 0x0190 && offset < 0x01B8 && (offset & 3) == 0) {
            if (sam_usbhs_is_enabled(s)) {
                s->deveptisr[(offset - 0x0190) >> 2] |= val;
            }
        } else if (offset >= 0x01F0 && offset < 0x0218 && (offset & 3) == 0) {
            if (sam_usbhs_is_enabled(s)) {
                uint32_t ep = (offset - 0x01F0) >> 2;
                s->deveptimr[ep] = (s->deveptimr[ep] | val) & 0x000770FFU;
            }
        } else if (offset >= 0x0220 && offset < 0x0248 && (offset & 3) == 0) {
            if (sam_usbhs_is_enabled(s)) {
                uint32_t ep = (offset - 0x0220) >> 2;
                s->deveptimr[ep] = (s->deveptimr[ep] & ~val) & 0x000770FFU;
            }
        }
        break;
    }
}

static const MemoryRegionOps sam_usbhs_ops = {
    .read = sam_usbhs_read,
    .write = sam_usbhs_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid.min_access_size = 4,
    .valid.max_access_size = 4,
};

static void sam_usbhs_reset(DeviceState *dev)
{
    SamUSBHSState *s = SAM_USBHS(dev);
    s->devctrl = 0x00000100; /* DETACH=1 */
    s->devisr = 0;
    s->devimr = 0;
    s->devept = 0;
    memset(s->deveptcfg, 0, sizeof(s->deveptcfg));
    memset(s->deveptisr, 0, sizeof(s->deveptisr));
    memset(s->deveptimr, 0, sizeof(s->deveptimr));
    s->ctrl = USBHS_CTRL_UIMOD | USBHS_CTRL_FRZCLK | (1U << 24);
    s->sr_flags = 0;
    qemu_set_irq(s->irq, 0);
}

static void sam_usbhs_realize(DeviceState *dev, Error **errp)
{
    SamUSBHSState *s = SAM_USBHS(dev);
    sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->irq);
    memory_region_init_io(&s->iomem, OBJECT(dev), &sam_usbhs_ops, s,
                          TYPE_SAM_USBHS, 0x1000);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->iomem);
}

static const VMStateDescription vmstate_sam_usbhs = {
    .name = TYPE_SAM_USBHS,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(devctrl, SamUSBHSState),
        VMSTATE_UINT32(devisr, SamUSBHSState),
        VMSTATE_UINT32(devimr, SamUSBHSState),
        VMSTATE_UINT32(devept, SamUSBHSState),
        VMSTATE_UINT32_ARRAY(deveptcfg, SamUSBHSState, 10),
        VMSTATE_UINT32(ctrl, SamUSBHSState),
        VMSTATE_END_OF_LIST()
    }
};

static void sam_usbhs_class_init(ObjectClass *oc, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(oc);
    dc->realize = sam_usbhs_realize;
    device_class_set_legacy_reset(dc, sam_usbhs_reset);
    dc->vmsd = &vmstate_sam_usbhs;
}

static const TypeInfo sam_usbhs_info = {
    .name = TYPE_SAM_USBHS,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamUSBHSState),
    .class_init = sam_usbhs_class_init,
};

static void sam_usbhs_register_types(void)
{
    type_register_static(&sam_usbhs_info);
}

type_init(sam_usbhs_register_types)
