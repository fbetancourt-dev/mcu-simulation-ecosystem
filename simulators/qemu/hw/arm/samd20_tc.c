/*
 * Microchip SAMD20 Timer/Counter (TC) Model
 *
 * Implements:
 * - 16-bit COUNT16 mode with Match Frequency (TOP = CC0) and Normal modes
 * - Prescalers DIV1, DIV2, DIV4, DIV8, DIV16, DIV64, DIV256, DIV1024
 * - Discrete NVIC IRQ assertion (OVF, MC0, MC1)
 * - READREQ CPU-synchronized readback
 * - QEMU Clock* dynamic frequency scaling
 * - VMStateDescription migration serialization
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_tc.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static const uint16_t samd_tc_prescalers[8] = {
    1, 2, 4, 8, 16, 64, 256, 1024
};

static void samd20_tc_update_irq(SAMD20TCState *s)
{
    bool level = (s->inten & s->intflag) != 0;
    qemu_set_irq(s->irq, level ? 1 : 0);
}

static void samd20_tc_rearm(SAMD20TCState *s)
{
    if (!(s->ctrla & (1 << 1))) { /* ENABLE bit 1 */
        timer_del(s->timing.event_timer);
        return;
    }

    uint64_t clk_period = clock_get(s->timing.gclk);
    if (!clk_period) {
        timer_del(s->timing.event_timer);
        return;
    }

    uint8_t prescaler_sel = (s->ctrla >> 8) & 0x07;
    uint32_t div = samd_tc_prescalers[prescaler_sel];
    s->timing.prescaler_div = div;

    /* Period in nanoseconds for 1 TC tick */
    /* clk_period is in 2^-32 ns units */
    uint64_t tick_ns = (clk_period * div) >> 32;
    if (tick_ns == 0) {
        tick_ns = 1;
    }

    /* Target top */
    uint16_t top = 0xFFFF;
    uint8_t wavegen = (s->ctrla >> 5) & 0x03;
    if (wavegen == 1 && s->cc[0] > 0) { /* MFRQ */
        top = s->cc[0];
    }

    uint32_t remaining_ticks = (s->count < top) ? (top - s->count) : 1;
    int64_t deadline = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + (remaining_ticks * tick_ns);

    timer_mod(s->timing.event_timer, deadline);
}

static void samd20_tc_timer_cb(void *opaque)
{
    SAMD20TCState *s = opaque;

    uint8_t wavegen = (s->ctrla >> 5) & 0x03;
    s->count = 0;
    s->intflag |= (1 << 0); /* OVF */
    if (wavegen == 1) {
        s->intflag |= (1 << 4); /* MC0 */
    }

    samd20_tc_update_irq(s);
    samd20_tc_rearm(s);
}

static void samd20_tc_clock_cb(void *opaque, ClockEvent event)
{
    SAMD20TCState *s = opaque;
    samd20_tc_rearm(s);
}

static uint64_t samd20_tc_read(void *opaque, hwaddr addr, unsigned size)
{
    SAMD20TCState *s = opaque;
    uint32_t val = 0;

    switch (addr) {
    case 0x00: /* CTRLA */
        val = s->ctrla;
        break;
    case 0x02: /* READREQ */
        val = s->readreq;
        break;
    case 0x04: /* CTRLBCLR */
    case 0x05: /* CTRLBSET */
        val = s->ctrlb;
        break;
    case 0x06: /* CTRLC */
        val = s->ctrlc;
        break;
    case 0x0C: /* INTENCLR */
    case 0x0D: /* INTENSET */
        val = s->inten;
        break;
    case 0x0E: /* INTFLAG */
        val = s->intflag;
        break;
    case 0x0F: /* STATUS */
        val = s->status;
        /* Transient SYNCBUSY clears upon read if clock is running */
        if (clock_get(s->timing.gclk) != 0) {
            s->status &= ~(1 << 7);
        }
        break;
    case 0x10: /* COUNT */
        val = s->count_readback;
        break;
    case 0x18: /* CC0 */
        val = s->cc[0];
        break;
    case 0x1A: /* CC1 */
        val = s->cc[1];
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "samd20-tc: unhandled read at 0x%" HWADDR_PRIx "\n", addr);
        break;
    }

    return val;
}

static void samd20_tc_write(void *opaque, hwaddr addr, uint64_t val, unsigned size)
{
    SAMD20TCState *s = opaque;

    switch (addr) {
    case 0x00: /* CTRLA */
        s->ctrla = (uint16_t)val;
        if (val & (1 << 0)) { /* SWRST */
            s->ctrla = 0;
            s->ctrlb = 0;
            s->inten = 0;
            s->intflag = 0;
            s->count = 0;
            s->count_readback = 0;
            s->cc[0] = 0;
            s->cc[1] = 0;
            timer_del(s->timing.event_timer);
            samd20_tc_update_irq(s);
            return;
        }
        /* SYNCBUSY set on enable change */
        s->status |= (1 << 7);
        samd20_tc_rearm(s);
        break;

    case 0x02: /* READREQ */
        s->readreq = (uint16_t)val;
        /* Snapshot live COUNT into count_readback */
        s->count_readback = s->count;
        break;

    case 0x04: /* CTRLBCLR */
        s->ctrlb &= ~(uint8_t)val;
        break;

    case 0x05: /* CTRLBSET */
        s->ctrlb |= (uint8_t)val;
        break;

    case 0x0C: /* INTENCLR */
        s->inten &= ~(uint8_t)val;
        samd20_tc_update_irq(s);
        break;

    case 0x0D: /* INTENSET */
        s->inten |= (uint8_t)val;
        samd20_tc_update_irq(s);
        break;

    case 0x0E: /* INTFLAG (W1C) */
        s->intflag &= ~(uint8_t)val;
        samd20_tc_update_irq(s);
        break;

    case 0x10: /* COUNT */
        s->count = (uint16_t)val;
        s->count_readback = (uint16_t)val;
        s->status |= (1 << 7);
        samd20_tc_rearm(s);
        break;

    case 0x18: /* CC0 */
        s->cc[0] = (uint16_t)val;
        s->status |= (1 << 7);
        samd20_tc_rearm(s);
        break;

    case 0x1A: /* CC1 */
        s->cc[1] = (uint16_t)val;
        s->status |= (1 << 7);
        samd20_tc_rearm(s);
        break;

    default:
        qemu_log_mask(LOG_UNIMP, "samd20-tc: unhandled write at 0x%" HWADDR_PRIx "\n", addr);
        break;
    }
}

static const MemoryRegionOps samd20_tc_ops = {
    .read = samd20_tc_read,
    .write = samd20_tc_write,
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

static void samd20_tc_init(Object *obj)
{
    SAMD20TCState *s = SAMD20_TC(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &samd20_tc_ops, s, TYPE_SAMD20_TC, 0x100);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);

    s->pclk = qdev_init_clock_in(DEVICE(obj), "pclk", NULL, NULL, 0);
    s->timing.gclk = qdev_init_clock_in(DEVICE(obj), "gclk", samd20_tc_clock_cb, s, ClockUpdate);
    s->timing.event_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, samd20_tc_timer_cb, s);
}

static const VMStateDescription vmstate_samd20_tc = {
    .name = "samd20-tc",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(ctrla, SAMD20TCState),
        VMSTATE_UINT16(readreq, SAMD20TCState),
        VMSTATE_UINT8(ctrlb, SAMD20TCState),
        VMSTATE_UINT8(ctrlc, SAMD20TCState),
        VMSTATE_UINT8(inten, SAMD20TCState),
        VMSTATE_UINT8(intflag, SAMD20TCState),
        VMSTATE_UINT8(status, SAMD20TCState),
        VMSTATE_UINT16(count, SAMD20TCState),
        VMSTATE_UINT16_ARRAY(cc, SAMD20TCState, SAMD_TC_NUM_CC),
        VMSTATE_UINT16(count_readback, SAMD20TCState),
        VMSTATE_CLOCK(pclk, SAMD20TCState),
        VMSTATE_CLOCK(timing.gclk, SAMD20TCState),
        VMSTATE_TIMER_PTR(timing.event_timer, SAMD20TCState),
        VMSTATE_END_OF_LIST()
    }
};

static void samd20_tc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->vmsd = &vmstate_samd20_tc;
    dc->desc = "Microchip SAMD20 Timer/Counter (TC)";
}

static const TypeInfo samd20_tc_info = {
    .name = TYPE_SAMD20_TC,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMD20TCState),
    .instance_init = samd20_tc_init,
    .class_init = samd20_tc_class_init,
};

static void samd20_tc_register_types(void)
{
    type_register_static(&samd20_tc_info);
}

type_init(samd20_tc_register_types)
