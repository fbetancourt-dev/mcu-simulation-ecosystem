/*
 * Renesas RX66N / RX65N Event Link Controller (ELC)
 *
 * Implements:
 *  - ELCR @ 0x0008B100: Global enable ELCON (bit 7).
 *  - ELSRn @ 0x0008B101+n: Event selection routing for up to 64 destinations.
 *  - ELSEGR @ 0x0008B131: Software event generation (auto-clearing bit 0).
 *  - Autonomous event routing: When an event arrives (or software event fires),
 *    if ELCR.ELCON=1, routes trigger pulses to configured peripheral destinations
 *    (such as S12AD ADC on ELSR15, DAC on ELSR16, or DMACA on ELSR18).
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/rx/rx_elc.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static void rx_elc_dispatch_event(RxELCState *s, uint8_t event_id)
{
    /* If ELC is disabled globally (ELCON == 0), drop all events */
    if (!(s->elcr & RX_ELCR_ELCON) || event_id == 0) {
        return;
    }

    /* Destination ELSR15: S12AD ADC conversion trigger */
    if (s->elsr[15] == event_id) {
        qemu_irq_pulse(s->s12ad_trg);
    }

    /* Destination ELSR16: DAC trigger */
    if (s->elsr[16] == event_id) {
        qemu_irq_pulse(s->dac_trg);
    }

    /* Destination ELSR18: DMACA activation */
    if (s->elsr[18] == event_id) {
        qemu_irq_pulse(s->dmaca_trg);
    }
}

void rx_elc_trigger_event(RxELCState *s, uint8_t event_id)
{
    rx_elc_dispatch_event(s, event_id);
}

static uint64_t rx_elc_read(void *opaque, hwaddr offset, unsigned size)
{
    RxELCState *s = RX_ELC(opaque);

    if (offset == RX_ELC_ELCR) {
        return s->elcr;
    } else if (offset == RX_ELC_ELSEGR) {
        return s->elsegr;
    } else if (offset >= RX_ELC_ELSR_BASE && offset < RX_ELC_ELSR_BASE + 64) {
        int idx = offset - RX_ELC_ELSR_BASE;
        return s->elsr[idx];
    }

    return 0;
}

static void rx_elc_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    RxELCState *s = RX_ELC(opaque);
    uint8_t val8 = value & 0xFF;

    if (offset == RX_ELC_ELCR) {
        s->elcr = val8;
    } else if (offset == RX_ELC_ELSEGR) {
        s->elsegr = val8;
        if (val8 & 0x01) {
            /* Software event SEG=1: fire event ID 0x10 (MTU3 Compare Match / Event Link) */
            rx_elc_dispatch_event(s, 0x10);
            /* Auto-clear software event bit */
            s->elsegr &= ~0x01;
        }
    } else if (offset >= RX_ELC_ELSR_BASE && offset < RX_ELC_ELSR_BASE + 64) {
        int idx = offset - RX_ELC_ELSR_BASE;
        s->elsr[idx] = val8;
    }
}

static void rx_elc_input_event(void *opaque, int n, int level)
{
    RxELCState *s = opaque;
    if (level) {
        rx_elc_dispatch_event(s, (uint8_t)n);
    }
}

static const MemoryRegionOps rx_elc_ops = {
    .read = rx_elc_read,
    .write = rx_elc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void rx_elc_reset(DeviceState *dev)
{
    RxELCState *s = RX_ELC(dev);

    s->elcr = 0;
    s->elsegr = 0;
    memset(s->elsr, 0, sizeof(s->elsr));
}

static void rx_elc_init(Object *obj)
{
    RxELCState *s = RX_ELC(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->mmio, obj, &rx_elc_ops, s,
                          TYPE_RX_ELC, 0x100);
    sysbus_init_mmio(sbd, &s->mmio);

    /* Allocate output triggers */
    sysbus_init_irq(sbd, &s->s12ad_trg);
    sysbus_init_irq(sbd, &s->dmaca_trg);
    sysbus_init_irq(sbd, &s->dac_trg);

    /* Allocate 256 input event lines */
    qdev_init_gpio_in(DEVICE(obj), rx_elc_input_event, 256);
}

static const VMStateDescription vmstate_rx_elc = {
    .name = "rx-elc",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (VMStateField[]) {
        VMSTATE_UINT8(elcr, RxELCState),
        VMSTATE_UINT8(elsegr, RxELCState),
        VMSTATE_UINT8_ARRAY(elsr, RxELCState, 64),
        VMSTATE_END_OF_LIST()
    }
};

static void rx_elc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, rx_elc_reset);
    dc->vmsd = &vmstate_rx_elc;
    dc->desc = "Renesas RX66N Event Link Controller";
}

static const TypeInfo rx_elc_info = {
    .name          = TYPE_RX_ELC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(RxELCState),
    .instance_init = rx_elc_init,
    .class_init    = rx_elc_class_init,
};

static void rx_elc_register_types(void)
{
    type_register_static(&rx_elc_info);
}

type_init(rx_elc_register_types)
