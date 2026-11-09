/*
 * Microchip SAMD PM (Power Manager) Model for QEMU
 *
 * Implements PM for ATSAMD20 / ATSAMD21:
 * - Base address: 0x40000400, Size: 0x100, IRQ 0
 * - Sleep modes (IDLE0, IDLE1, IDLE2, STANDBY)
 * - Bus clock division (CPUSEL, APBASEL, APBBSEL, APBCSEL)
 * - Peripheral clock gating (AHBMASK, APBAMASK, APBBMASK, APBCMASK)
 * - Reset Cause (RCAUSE: POR, BOD12, BOD33, EXT, WDT, SYST)
 * - Clock ready interrupt (INTFLAG.CKRDY)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_pm.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static void samd_pm_update_irq(SAMDPMState *s)
{
    bool level = (s->intflag & s->inten) != 0;
    qemu_set_irq(s->irq, level);
}

static void samd_pm_ckrdy_timer_cb(void *opaque)
{
    SAMDPMState *s = opaque;

    s->intflag |= 0x01; /* Clock setting is now effective per DS60001504 §16.6.2.2 */
    samd_pm_update_irq(s);
}

static void samd_pm_trigger_ckrdy_sync(SAMDPMState *s)
{
    /*
     * Per DS60001504 §16.6.2.2:
     * "There is a slight delay from when CPUSEL and APBxSEL are written
     * until the new clock setting becomes effective. During this interval,
     * the Clock Ready flag in the Interrupt Flag Status and Clear register
     * (INTFLAG.CKRDY) will read as zero. When the clock is stable,
     * INTFLAG.CKRDY is set to 1."
     */
    s->intflag &= ~0x01;    /* Clear CKRDY during clock transition */
    samd_pm_update_irq(s);
    /* Schedule stabilization in virtual time (2 ms) */
    timer_mod(s->ckrdy_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + 2000000ULL);
}

static uint64_t samd_pm_read(void *opaque, hwaddr offset, unsigned size)
{
    SAMDPMState *s = opaque;

    if (size == 4) {
        switch (offset) {
        case 0x00:
            return (uint32_t)s->ctrl |
                   ((uint32_t)(s->sleep & 0x03) << 8) |
                   ((uint32_t)s->extctrl << 16);
        case 0x08: /* Illegal per DS60001504 §16.8: APBxSEL must only be 8-bit */
            qemu_log_mask(LOG_GUEST_ERROR,
                          "samd_pm: illegal 32-bit read at offset 0x08 "
                          "(APBxSEL must only be accessed with 8-bit access per DS60001504 §16.8)\n");
            return 0;
        case 0x14:
            return s->ahbmask & SAMD_PM_AHBMASK_MASK;
        case 0x18:
            return s->apbamask & SAMD_PM_APBAMASK_MASK;
        case 0x1C:
            return s->apbbmask & SAMD_PM_APBBMASK_MASK;
        case 0x20:
            return s->apbcmask & SAMD_PM_APBCMASK_MASK;
        case 0x34:
            return (uint32_t)s->inten |
                   ((uint32_t)s->inten << 8) |
                   ((uint32_t)s->intflag << 16); /* byte 3 (offset 0x37) is reserved: 0x00 */
        case 0x38:
            return (uint32_t)s->rcause;
        default:
            return 0;
        }
    } else if (size == 2) {
        switch (offset) {
        case 0x00:
            return (uint16_t)s->ctrl | ((uint16_t)(s->sleep & 0x03) << 8);
        case 0x02:
            return s->extctrl;
        case 0x08:
        case 0x0A: /* Illegal per DS60001504 §16.8: APBxSEL must only be 8-bit */
            qemu_log_mask(LOG_GUEST_ERROR,
                          "samd_pm: illegal 16-bit read at offset 0x%" HWADDR_PRIx
                          " (APBxSEL must only be accessed with 8-bit access per DS60001504 §16.8)\n",
                          offset);
            return 0;
        case 0x14:
            return (s->ahbmask & SAMD_PM_AHBMASK_MASK) & 0xFFFF;
        case 0x16:
            return ((s->ahbmask & SAMD_PM_AHBMASK_MASK) >> 16) & 0xFFFF;
        case 0x18:
            return (s->apbamask & SAMD_PM_APBAMASK_MASK) & 0xFFFF;
        case 0x1A:
            return ((s->apbamask & SAMD_PM_APBAMASK_MASK) >> 16) & 0xFFFF;
        case 0x1C:
            return (s->apbbmask & SAMD_PM_APBBMASK_MASK) & 0xFFFF;
        case 0x1E:
            return ((s->apbbmask & SAMD_PM_APBBMASK_MASK) >> 16) & 0xFFFF;
        case 0x20:
            return (s->apbcmask & SAMD_PM_APBCMASK_MASK) & 0xFFFF;
        case 0x22:
            return ((s->apbcmask & SAMD_PM_APBCMASK_MASK) >> 16) & 0xFFFF;
        case 0x34:
            return (uint16_t)s->inten | ((uint16_t)s->inten << 8);
        case 0x36:
            return (uint16_t)s->intflag; /* byte 1 (offset 0x37) is reserved: 0x00 */
        case 0x38:
            return s->rcause;
        default:
            return 0;
        }
    }

    /* size == 1 */
    switch (offset) {
    case 0x00: /* CTRL (8-bit) */
        return s->ctrl;
    case 0x01: /* SLEEP (8-bit) */
        return s->sleep & 0x03;
    case 0x02: /* EXTCTRL (8-bit) */
        return s->extctrl;

    case 0x08: /* CPUSEL (8-bit) */
        return s->cpusel & 0x07;
    case 0x09: /* APBASEL (8-bit) */
        return s->apbasel & 0x07;
    case 0x0A: /* APBBSEL (8-bit) */
        return s->apbbsel & 0x07;
    case 0x0B: /* APBCSEL (8-bit) */
        return s->apbcsel & 0x07;

    case 0x14: /* AHBMASK (32-bit, byte 0) */
        return (s->ahbmask & SAMD_PM_AHBMASK_MASK) & 0xFF;
    case 0x15: /* AHBMASK (byte 1) */
        return ((s->ahbmask & SAMD_PM_AHBMASK_MASK) >> 8) & 0xFF;
    case 0x16: /* AHBMASK (byte 2) */
        return ((s->ahbmask & SAMD_PM_AHBMASK_MASK) >> 16) & 0xFF;
    case 0x17: /* AHBMASK (byte 3) */
        return ((s->ahbmask & SAMD_PM_AHBMASK_MASK) >> 24) & 0xFF;

    case 0x18: /* APBAMASK (32-bit, byte 0) */
        return (s->apbamask & SAMD_PM_APBAMASK_MASK) & 0xFF;
    case 0x19: /* APBAMASK (byte 1) */
        return ((s->apbamask & SAMD_PM_APBAMASK_MASK) >> 8) & 0xFF;
    case 0x1A: /* APBAMASK (byte 2) */
        return ((s->apbamask & SAMD_PM_APBAMASK_MASK) >> 16) & 0xFF;
    case 0x1B: /* APBAMASK (byte 3) */
        return ((s->apbamask & SAMD_PM_APBAMASK_MASK) >> 24) & 0xFF;

    case 0x1C: /* APBBMASK (32-bit, byte 0) */
        return (s->apbbmask & SAMD_PM_APBBMASK_MASK) & 0xFF;
    case 0x1D: /* APBBMASK (byte 1) */
        return ((s->apbbmask & SAMD_PM_APBBMASK_MASK) >> 8) & 0xFF;
    case 0x1E: /* APBBMASK (byte 2) */
        return ((s->apbbmask & SAMD_PM_APBBMASK_MASK) >> 16) & 0xFF;
    case 0x1F: /* APBBMASK (byte 3) */
        return ((s->apbbmask & SAMD_PM_APBBMASK_MASK) >> 24) & 0xFF;

    case 0x20: /* APBCMASK (32-bit, byte 0) */
        return (s->apbcmask & SAMD_PM_APBCMASK_MASK) & 0xFF;
    case 0x21: /* APBCMASK (byte 1) */
        return ((s->apbcmask & SAMD_PM_APBCMASK_MASK) >> 8) & 0xFF;
    case 0x22: /* APBCMASK (byte 2) */
        return ((s->apbcmask & SAMD_PM_APBCMASK_MASK) >> 16) & 0xFF;
    case 0x23: /* APBCMASK (byte 3) */
        return ((s->apbcmask & SAMD_PM_APBCMASK_MASK) >> 24) & 0xFF;

    case 0x34: /* INTENCLR (8-bit) */
    case 0x35: /* INTENSET (8-bit) */
        return s->inten;
    case 0x36: /* INTFLAG (8-bit, pure read) */
        return s->intflag;
    case 0x38: /* RCAUSE (8-bit, Read-Only per §16.8.14) */
        return s->rcause;

    default:
        return 0;
    }
}

static void samd_pm_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    SAMDPMState *s = opaque;

    if (size == 4) {
        switch (offset) {
        case 0x00:
            s->ctrl = value & 0x01;
            s->sleep = (value >> 8) & 0x03;
            s->extctrl = (value >> 16) & 0x01;
            break;
        case 0x08: /* Illegal per DS60001504 §16.8: APBxSEL must only be 8-bit */
            qemu_log_mask(LOG_GUEST_ERROR,
                          "samd_pm: illegal 32-bit write at offset 0x08 "
                          "(APBxSEL must only be accessed with 8-bit access per DS60001504 §16.8)\n");
            break;
        case 0x14: /* AHBMASK (32-bit) */
            s->ahbmask = (uint32_t)value & SAMD_PM_AHBMASK_MASK;
            break;
        case 0x18: /* APBAMASK (32-bit) */
            s->apbamask = (uint32_t)value & SAMD_PM_APBAMASK_MASK;
            break;
        case 0x1C: /* APBBMASK (32-bit) */
            s->apbbmask = (uint32_t)value & SAMD_PM_APBBMASK_MASK;
            break;
        case 0x20: /* APBCMASK (32-bit) */
            s->apbcmask = (uint32_t)value & SAMD_PM_APBCMASK_MASK;
            break;
        case 0x34: /* Word write across INTENCLR, INTENSET, INTFLAG */
            if (value & 0xFF) {
                s->inten &= ~(uint8_t)value;
            }
            if ((value >> 8) & 0xFF) {
                s->inten |= (uint8_t)((value >> 8) & 0x01);
            }
            if ((value >> 16) & 0xFF) {
                s->intflag &= ~(uint8_t)((value >> 16) & 0x01);
            }
            samd_pm_update_irq(s);
            break;
        default:
            break;
        }
        return;
    }

    if (size == 2) {
        switch (offset) {
        case 0x00:
            s->ctrl = value & 0x01;
            s->sleep = (value >> 8) & 0x03;
            break;
        case 0x02:
            s->extctrl = value & 0x01;
            break;
        case 0x08:
        case 0x0A: /* Illegal per DS60001504 §16.8: APBxSEL must only be 8-bit */
            qemu_log_mask(LOG_GUEST_ERROR,
                          "samd_pm: illegal 16-bit write at offset 0x%" HWADDR_PRIx
                          " (APBxSEL must only be accessed with 8-bit access per DS60001504 §16.8)\n",
                          offset);
            break;
        case 0x14:
            s->ahbmask = ((s->ahbmask & 0xFFFF0000) | (value & 0xFFFF)) & SAMD_PM_AHBMASK_MASK;
            break;
        case 0x16:
            s->ahbmask = ((s->ahbmask & 0x0000FFFF) | ((value & 0xFFFF) << 16)) & SAMD_PM_AHBMASK_MASK;
            break;
        case 0x18:
            s->apbamask = ((s->apbamask & 0xFFFF0000) | (value & 0xFFFF)) & SAMD_PM_APBAMASK_MASK;
            break;
        case 0x1A:
            s->apbamask = ((s->apbamask & 0x0000FFFF) | ((value & 0xFFFF) << 16)) & SAMD_PM_APBAMASK_MASK;
            break;
        case 0x1C:
            s->apbbmask = ((s->apbbmask & 0xFFFF0000) | (value & 0xFFFF)) & SAMD_PM_APBBMASK_MASK;
            break;
        case 0x1E:
            s->apbbmask = ((s->apbbmask & 0x0000FFFF) | ((value & 0xFFFF) << 16)) & SAMD_PM_APBBMASK_MASK;
            break;
        case 0x20:
            s->apbcmask = ((s->apbcmask & 0xFFFF0000) | (value & 0xFFFF)) & SAMD_PM_APBCMASK_MASK;
            break;
        case 0x22:
            s->apbcmask = ((s->apbcmask & 0x0000FFFF) | ((value & 0xFFFF) << 16)) & SAMD_PM_APBCMASK_MASK;
            break;
        case 0x34:
            if (value & 0xFF) {
                s->inten &= ~(uint8_t)value;
            }
            if ((value >> 8) & 0xFF) {
                s->inten |= (uint8_t)((value >> 8) & 0x01);
            }
            samd_pm_update_irq(s);
            break;
        case 0x36:
            s->intflag &= ~(uint8_t)(value & 0x01);
            samd_pm_update_irq(s);
            break;
        default:
            break;
        }
        return;
    }

    /* size == 1 */
    switch (offset) {
    case 0x00: /* CTRL (8-bit) */
        s->ctrl = value & 0x01;
        break;
    case 0x01: /* SLEEP (8-bit) */
        s->sleep = value & 0x03;
        break;
    case 0x02: /* EXTCTRL (8-bit) */
        s->extctrl = value & 0x01;
        break;

    case 0x08: /* CPUSEL (8-bit) */
        if ((value & 0x07) != s->cpusel) {
            s->cpusel = value & 0x07;
            samd_pm_trigger_ckrdy_sync(s);
        }
        break;
    case 0x09: /* APBASEL (8-bit) */
        if ((value & 0x07) != s->apbasel) {
            s->apbasel = value & 0x07;
            samd_pm_trigger_ckrdy_sync(s);
        }
        break;
    case 0x0A: /* APBBSEL (8-bit) */
        if ((value & 0x07) != s->apbbsel) {
            s->apbbsel = value & 0x07;
            samd_pm_trigger_ckrdy_sync(s);
        }
        break;
    case 0x0B: /* APBCSEL (8-bit) */
        if ((value & 0x07) != s->apbcsel) {
            s->apbcsel = value & 0x07;
            samd_pm_trigger_ckrdy_sync(s);
        }
        break;

    case 0x14: /* AHBMASK (32-bit, byte 0) */
        s->ahbmask = ((s->ahbmask & 0xFFFFFF00) | (value & 0xFF)) & SAMD_PM_AHBMASK_MASK;
        break;
    case 0x15: /* AHBMASK (byte 1) */
        s->ahbmask = ((s->ahbmask & 0xFFFF00FF) | ((value & 0xFF) << 8)) & SAMD_PM_AHBMASK_MASK;
        break;
    case 0x16: /* AHBMASK (byte 2) */
        s->ahbmask = ((s->ahbmask & 0xFF00FFFF) | ((value & 0xFF) << 16)) & SAMD_PM_AHBMASK_MASK;
        break;
    case 0x17: /* AHBMASK (byte 3) */
        s->ahbmask = ((s->ahbmask & 0x00FFFFFF) | ((value & 0xFF) << 24)) & SAMD_PM_AHBMASK_MASK;
        break;

    case 0x18: /* APBAMASK (32-bit, byte 0) */
        s->apbamask = ((s->apbamask & 0xFFFFFF00) | (value & 0xFF)) & SAMD_PM_APBAMASK_MASK;
        break;
    case 0x19: /* APBAMASK (byte 1) */
        s->apbamask = ((s->apbamask & 0xFFFF00FF) | ((value & 0xFF) << 8)) & SAMD_PM_APBAMASK_MASK;
        break;
    case 0x1A: /* APBAMASK (byte 2) */
        s->apbamask = ((s->apbamask & 0xFF00FFFF) | ((value & 0xFF) << 16)) & SAMD_PM_APBAMASK_MASK;
        break;
    case 0x1B: /* APBAMASK (byte 3) */
        s->apbamask = ((s->apbamask & 0x00FFFFFF) | ((value & 0xFF) << 24)) & SAMD_PM_APBAMASK_MASK;
        break;

    case 0x1C: /* APBBMASK (32-bit, byte 0) */
        s->apbbmask = ((s->apbbmask & 0xFFFFFF00) | (value & 0xFF)) & SAMD_PM_APBBMASK_MASK;
        break;
    case 0x1D: /* APBBMASK (byte 1) */
        s->apbbmask = ((s->apbbmask & 0xFFFF00FF) | ((value & 0xFF) << 8)) & SAMD_PM_APBBMASK_MASK;
        break;
    case 0x1E: /* APBBMASK (byte 2) */
        s->apbbmask = ((s->apbbmask & 0xFF00FFFF) | ((value & 0xFF) << 16)) & SAMD_PM_APBBMASK_MASK;
        break;
    case 0x1F: /* APBBMASK (byte 3) */
        s->apbbmask = ((s->apbbmask & 0x00FFFFFF) | ((value & 0xFF) << 24)) & SAMD_PM_APBBMASK_MASK;
        break;

    case 0x20: /* APBCMASK (32-bit, byte 0) */
        s->apbcmask = ((s->apbcmask & 0xFFFFFF00) | (value & 0xFF)) & SAMD_PM_APBCMASK_MASK;
        break;
    case 0x21: /* APBCMASK (byte 1) */
        s->apbcmask = ((s->apbcmask & 0xFFFF00FF) | ((value & 0xFF) << 8)) & SAMD_PM_APBCMASK_MASK;
        break;
    case 0x22: /* APBCMASK (byte 2) */
        s->apbcmask = ((s->apbcmask & 0xFF00FFFF) | ((value & 0xFF) << 16)) & SAMD_PM_APBCMASK_MASK;
        break;
    case 0x23: /* APBCMASK (byte 3) */
        s->apbcmask = ((s->apbcmask & 0x00FFFFFF) | ((value & 0xFF) << 24)) & SAMD_PM_APBCMASK_MASK;
        break;

    case 0x34: /* INTENCLR (8-bit) */
        s->inten &= ~(uint8_t)value;
        samd_pm_update_irq(s);
        break;
    case 0x35: /* INTENSET (8-bit) */
        s->inten |= ((uint8_t)value & 0x01);
        samd_pm_update_irq(s);
        break;
    case 0x36: /* INTFLAG (8-bit, W1C) */
        s->intflag &= ~((uint8_t)value & 0x01);
        samd_pm_update_irq(s);
        break;
    case 0x38: /* RCAUSE (Read-Only per §16.8.14: writes silently ignored) */
        break;

    default:
        break;
    }
}

static const MemoryRegionOps samd_pm_ops = {
    .read = samd_pm_read,
    .write = samd_pm_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void samd_pm_reset(DeviceState *dev)
{
    SAMDPMState *s = SAMD_PM(dev);

    s->ctrl = 0;
    s->sleep = 0;
    s->extctrl = 0;
    s->cpusel = 0;
    s->apbasel = 0;
    s->apbbsel = 0;
    s->apbcsel = 0;

    s->ahbmask = SAMD_PM_AHBMASK_RESET;
    s->apbamask = SAMD_PM_APBAMASK_RESET;
    s->apbbmask = SAMD_PM_APBBMASK_RESET;
    s->apbcmask = SAMD_PM_APBCMASK_RESET;

    s->inten = 0;
    s->intflag = 0; /* Reset value: 0x00 per DS60001504 §16.8.9 */
    if (s->rcause == 0) {
        s->rcause = SAMD_PM_RCAUSE_POR; /* Default Power-on reset = 0x01 */
    }

    timer_del(s->ckrdy_timer);

    samd_pm_update_irq(s);
}

void samd_pm_set_rcause(SAMDPMState *s, uint8_t cause)
{
    s->rcause = cause;
}

static void samd_pm_init(Object *obj)
{
    SAMDPMState *s = SAMD_PM(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &samd_pm_ops, s,
                          TYPE_SAMD_PM, 0x100);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);

    s->ckrdy_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, samd_pm_ckrdy_timer_cb, s);
}

static const VMStateDescription vmstate_samd_pm = {
    .name = "samd_pm",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8(ctrl, SAMDPMState),
        VMSTATE_UINT8(sleep, SAMDPMState),
        VMSTATE_UINT8(extctrl, SAMDPMState),
        VMSTATE_UINT8(cpusel, SAMDPMState),
        VMSTATE_UINT8(apbasel, SAMDPMState),
        VMSTATE_UINT8(apbbsel, SAMDPMState),
        VMSTATE_UINT8(apbcsel, SAMDPMState),
        VMSTATE_UINT32(ahbmask, SAMDPMState),
        VMSTATE_UINT32(apbamask, SAMDPMState),
        VMSTATE_UINT32(apbbmask, SAMDPMState),
        VMSTATE_UINT32(apbcmask, SAMDPMState),
        VMSTATE_UINT8(inten, SAMDPMState),
        VMSTATE_UINT8(intflag, SAMDPMState),
        VMSTATE_UINT8(rcause, SAMDPMState),
        VMSTATE_TIMER_PTR(ckrdy_timer, SAMDPMState),
        VMSTATE_END_OF_LIST()
    }
};

static void samd_pm_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, samd_pm_reset);
    set_bit(DEVICE_CATEGORY_MISC, dc->categories);
    dc->vmsd = &vmstate_samd_pm;
    dc->desc = "Microchip SAMD Power Manager (PM)";
}

static const TypeInfo samd_pm_info = {
    .name          = TYPE_SAMD_PM,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMDPMState),
    .instance_init = samd_pm_init,
    .class_init    = samd_pm_class_init,
};

static void samd_pm_register_types(void)
{
    type_register_static(&samd_pm_info);
}

type_init(samd_pm_register_types)
