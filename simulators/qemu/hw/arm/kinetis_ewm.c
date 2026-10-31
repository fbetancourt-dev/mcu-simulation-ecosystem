/*
 * NXP Kinetis EWM (External Watchdog Monitor)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "qemu/log.h"
#include "migration/vmstate.h"
#include "hw/arm/kinetis_ewm.h"
#include "hw/core/irq.h"
#include "qemu/timer.h"

#define EWM_LPO_PERIOD_NS 1000000ULL /* 1 kHz base LPO clock (1 ms) */

static void kinetis_ewm_update_irq(KinetisEwmState *s)
{
    bool level = s->fault_latched && (s->ctrl & EWM_CTRL_IEN);
    qemu_set_irq(s->irq, level ? 1 : 0);
}

static void kinetis_ewm_trigger_fault(KinetisEwmState *s, const char *reason)
{
    s->fault_latched = true;
    qemu_set_irq(s->fault_out, 1);
    kinetis_ewm_update_irq(s);
}

static void kinetis_ewm_timer_cb(void *opaque)
{
    KinetisEwmState *s = opaque;

    if (!(s->ctrl & EWM_CTRL_EWMEN)) {
        return;
    }

    s->counter++;

    /* Expiration check: counter > CMPH (unless CMPH == 0xFF which disables expiration) */
    if (s->cmph != 0xFF && s->counter > s->cmph) {
        kinetis_ewm_trigger_fault(s, "EWM Timeout Violation (counter > CMPH)");
        s->counter = 0;
    }

    /* Schedule next tick */
    uint64_t interval = EWM_LPO_PERIOD_NS * (s->clkprescaler + 1);
    timer_mod(s->timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + interval);
}

static uint64_t kinetis_ewm_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisEwmState *s = opaque;
    uint8_t reg = offset & 0xFF;

    switch (reg) {
    case KINETIS_EWM_CTRL:
        return s->ctrl;
    case KINETIS_EWM_SERV:
        return 0x00; /* Write-only */
    case KINETIS_EWM_CMPL:
        return s->cmpl;
    case KINETIS_EWM_CMPH:
        return s->cmph;
    case KINETIS_EWM_CLKCTRL:
        return s->clkprescaler;
    default:
        return 0;
    }
}

static void kinetis_ewm_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisEwmState *s = opaque;
    uint8_t reg = offset & 0xFF;
    uint8_t val = (uint8_t)value;

    switch (reg) {
    case KINETIS_EWM_CTRL:
        if (!s->ctrl_locked) {
            /* First write can configure EWMEN, ASSIN, INEN, INTEN */
            s->ctrl = val & 0x0F;
            if (s->ctrl & EWM_CTRL_EWMEN) {
                s->ctrl_locked = true;
                s->counter = 0;
                uint64_t interval = EWM_LPO_PERIOD_NS * (s->clkprescaler + 1);
                timer_mod(s->timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + interval);
            }
        } else {
            /* Once locked, only IEN (bit 2) is writable */
            s->ctrl = (s->ctrl & ~EWM_CTRL_IEN) | (val & EWM_CTRL_IEN);
        }
        kinetis_ewm_update_irq(s);
        break;

    case KINETIS_EWM_SERV:
        if (!(s->ctrl & EWM_CTRL_EWMEN)) {
            break;
        }

        if (val == 0xB4) {
            s->serv_state = 1;
        } else if (val == 0x2C) {
            if (s->serv_state == 1) {
                s->serv_state = 0;

                /* Service sequence completed: evaluate window */
                if (s->counter < s->cmpl) {
                    /* NC-15: Out-of-window early service fault trap */
                    kinetis_ewm_trigger_fault(s, "NC-15 Out-of-Window Early Service Fault");
                    s->counter = 0;
                } else if (s->cmph != 0xFF && s->counter > s->cmph) {
                    /* Late service / expired */
                    kinetis_ewm_trigger_fault(s, "EWM Late Service Fault");
                    s->counter = 0;
                } else {
                    /* Valid window service (CMPL <= counter <= CMPH) */
                    s->counter = 0;
                }
            } else {
                s->serv_state = 0;
            }
        } else {
            s->serv_state = 0;
        }
        break;

    case KINETIS_EWM_CMPL:
        if (!s->cmpl_locked) {
            s->cmpl = val;
            if (s->ctrl & EWM_CTRL_EWMEN) {
                s->cmpl_locked = true;
            }
        }
        break;

    case KINETIS_EWM_CMPH:
        if (!s->cmph_locked) {
            s->cmph = val;
            if (s->ctrl & EWM_CTRL_EWMEN) {
                s->cmph_locked = true;
            }
        }
        break;

    case KINETIS_EWM_CLKCTRL:
        s->clkprescaler = val;
        break;

    default:
        break;
    }
}

static const MemoryRegionOps kinetis_ewm_ops = {
    .read = kinetis_ewm_read,
    .write = kinetis_ewm_write,
    .endianness = DEVICE_NATIVE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
    .impl = {
        .min_access_size = 1,
        .max_access_size = 1,
    },
};

static void kinetis_ewm_reset(DeviceState *dev)
{
    KinetisEwmState *s = KINETIS_EWM(dev);

    timer_del(s->timer);
    s->ctrl = 0x00;
    s->cmpl = 0x00;
    s->cmph = 0xFE;
    s->clkprescaler = 0x00;

    s->ctrl_locked = false;
    s->cmpl_locked = false;
    s->cmph_locked = false;

    s->serv_state = 0;
    s->counter = 0;
    s->fault_latched = false;

    qemu_set_irq(s->irq, 0);
    qemu_set_irq(s->fault_out, 0);
}

static void kinetis_ewm_init(Object *obj)
{
    KinetisEwmState *s = KINETIS_EWM(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->mmio, obj, &kinetis_ewm_ops, s,
                          TYPE_KINETIS_EWM, 0x1000);
    sysbus_init_mmio(sbd, &s->mmio);
    sysbus_init_irq(sbd, &s->irq);
    sysbus_init_irq(sbd, &s->fault_out);

    s->timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, kinetis_ewm_timer_cb, s);
}

static const VMStateDescription vmstate_kinetis_ewm = {
    .name = "kinetis-ewm",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (VMStateField[]) {
        VMSTATE_UINT8(ctrl, KinetisEwmState),
        VMSTATE_UINT8(cmpl, KinetisEwmState),
        VMSTATE_UINT8(cmph, KinetisEwmState),
        VMSTATE_UINT8(clkprescaler, KinetisEwmState),
        VMSTATE_BOOL(ctrl_locked, KinetisEwmState),
        VMSTATE_BOOL(cmpl_locked, KinetisEwmState),
        VMSTATE_BOOL(cmph_locked, KinetisEwmState),
        VMSTATE_UINT8(serv_state, KinetisEwmState),
        VMSTATE_UINT8(counter, KinetisEwmState),
        VMSTATE_BOOL(fault_latched, KinetisEwmState),
        VMSTATE_TIMER_PTR(timer, KinetisEwmState),
        VMSTATE_END_OF_LIST()
    }
};

static void kinetis_ewm_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, kinetis_ewm_reset);
    dc->vmsd = &vmstate_kinetis_ewm;
    dc->desc = "NXP Kinetis External Watchdog Monitor (EWM)";
}

static const TypeInfo kinetis_ewm_info = {
    .name          = TYPE_KINETIS_EWM,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisEwmState),
    .instance_init = kinetis_ewm_init,
    .class_init    = kinetis_ewm_class_init,
};

static void kinetis_ewm_register_types(void)
{
    type_register_static(&kinetis_ewm_info);
}

type_init(kinetis_ewm_register_types)
