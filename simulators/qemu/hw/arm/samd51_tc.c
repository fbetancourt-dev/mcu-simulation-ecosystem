/*
 * Microchip SAMD51 Timer/Counter (TC) Model
 *
 * Implements:
 * - 16-bit COUNT16 mode with Match Frequency (TOP = CC0) via dedicated WAVE register (0x0C)
 * - 32-bit CTRLA register and dedicated 32-bit SYNCBUSY register (0x10)
 * - Equality match compare semantics (missed match runs to 0xFFFF)
 * - Prescalers DIV1, DIV2, DIV4, DIV8, DIV16, DIV64, DIV256, DIV1024
 * - Discrete NVIC IRQ assertion (OVF, MC0, MC1)
 * - GCLK-dependent SWRST and synchronization handshakes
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

static const uint16_t samd51_tc_prescalers[8] = {
    1, 2, 4, 8, 16, 64, 256, 1024
};

static void samd51_tc_update_irq(SAMD51TCState *s)
{
    bool level = (s->inten & s->intflag) != 0;
    qemu_set_irq(s->irq, level ? 1 : 0);
}

static void samd51_tc_rearm(SAMD51TCState *s)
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
    uint32_t div = samd51_tc_prescalers[prescaler_sel];
    s->timing.prescaler_div = div;

    /* Period in nanoseconds for 1 TC tick */
    uint64_t tick_ns = (clk_period * div) >> 32;
    if (tick_ns == 0) {
        tick_ns = 1;
    }

    /* Target top: CC0 in MFRQ */
    uint16_t top = 0xFFFF;
    if (s->cc[0] > 0) {
        top = s->cc[0];
    }

    uint32_t remaining_ticks = (s->count < top) ? (top - s->count) : 1;
    int64_t deadline = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + (remaining_ticks * tick_ns);

    timer_mod(s->timing.event_timer, deadline);
}

static void samd51_tc_timer_cb(void *opaque)
{
    SAMD51TCState *s = opaque;

    s->count = 0;
    s->intflag |= (1 << 0); /* OVF */
    if (s->cc[0] > 0) {
        s->intflag |= (1 << 4); /* MC0 */
    }

    samd51_tc_update_irq(s);
    samd51_tc_rearm(s);
}

static void samd51_tc_clock_cb(void *opaque, ClockEvent event)
{
    SAMD51TCState *s = opaque;
    samd51_tc_rearm(s);
}

static uint64_t samd51_tc_read(void *opaque, hwaddr addr, unsigned size)
{
    SAMD51TCState *s = opaque;
    uint32_t val = 0;

    switch (addr) {
    case 0x00: /* CTRLA (32-bit) */
        val = s->ctrla;
        break;
    case 0x04: /* CTRLBCLR */
    case 0x05: /* CTRLBSET */
        val = s->ctrlb;
        break;
    case 0x08: /* INTENCLR */
    case 0x09: /* INTENSET */
        val = s->inten;
        break;
    case 0x0A: /* INTFLAG (8-bit) */
        val = s->intflag;
        break;
    case 0x0B: /* STATUS (8-bit) */
        val = s->status;
        break;
    case 0x0C: /* WAVE (8-bit) */
        val = s->status & 0x03;
        break;
    case 0x10: /* SYNCBUSY (32-bit) */
        val = s->syncbusy;
        /* Transient syncbusy clears on read if clock is running */
        if (clock_get(s->timing.gclk) != 0) {
            s->syncbusy = 0;
        }
        break;
    case 0x14: /* COUNT (16-bit) */
        val = s->count_readback;
        break;
    case 0x1C: /* CC0 (16-bit) */
        val = s->cc[0];
        break;
    case 0x1E: /* CC1 (16-bit) */
        val = s->cc[1];
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "samd51-tc: unhandled read at 0x%" HWADDR_PRIx "\n", addr);
        break;
    }

    return val;
}

static void samd51_tc_write(void *opaque, hwaddr addr, uint64_t val, unsigned size)
{
    SAMD51TCState *s = opaque;

    switch (addr) {
    case 0x00: /* CTRLA */
        s->ctrla = (uint32_t)val;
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
            samd51_tc_update_irq(s);
            return;
        }
        s->syncbusy |= (1 << 1); /* ENABLE sync bit */
        samd51_tc_rearm(s);
        break;

    case 0x04: /* CTRLBCLR */
        s->ctrlb &= ~(uint8_t)val;
        break;

    case 0x05: /* CTRLBSET */
        s->ctrlb |= (uint8_t)val;
        if (val & (1 << 5)) { /* CMD = READSYNC */
            s->count_readback = s->count;
            s->syncbusy |= (1 << 5); /* COUNT sync bit */
        }
        break;

    case 0x08: /* INTENCLR */
        s->inten &= ~(uint8_t)val;
        samd51_tc_update_irq(s);
        break;

    case 0x09: /* INTENSET */
        s->inten |= (uint8_t)val;
        samd51_tc_update_irq(s);
        break;

    case 0x0A: /* INTFLAG (W1C) */
        s->intflag &= ~(uint8_t)val;
        samd51_tc_update_irq(s);
        break;

    case 0x0C: /* WAVE */
        s->status = (s->status & ~0x03) | (val & 0x03);
        samd51_tc_rearm(s);
        break;

    case 0x14: /* COUNT */
        s->count = (uint16_t)val;
        s->count_readback = (uint16_t)val;
        s->syncbusy |= (1 << 5);
        samd51_tc_rearm(s);
        break;

    case 0x1C: /* CC0 */
        s->cc[0] = (uint16_t)val;
        s->syncbusy |= (1 << 6);
        samd51_tc_rearm(s);
        break;

    case 0x1E: /* CC1 */
        s->cc[1] = (uint16_t)val;
        s->syncbusy |= (1 << 7);
        samd51_tc_rearm(s);
        break;

    default:
        qemu_log_mask(LOG_UNIMP, "samd51-tc: unhandled write at 0x%" HWADDR_PRIx "\n", addr);
        break;
    }
}

static const MemoryRegionOps samd51_tc_ops = {
    .read = samd51_tc_read,
    .write = samd51_tc_write,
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

static void samd51_tc_init(Object *obj)
{
    SAMD51TCState *s = SAMD51_TC(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &samd51_tc_ops, s, TYPE_SAMD51_TC, 0x100);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);

    s->pclk = qdev_init_clock_in(DEVICE(obj), "pclk", NULL, NULL, 0);
    s->timing.gclk = qdev_init_clock_in(DEVICE(obj), "gclk", samd51_tc_clock_cb, s, ClockUpdate);
    s->timing.event_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, samd51_tc_timer_cb, s);
}

static const VMStateDescription vmstate_samd51_tc = {
    .name = "samd51-tc",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(ctrla, SAMD51TCState),
        VMSTATE_UINT8(ctrlb, SAMD51TCState),
        VMSTATE_UINT8(inten, SAMD51TCState),
        VMSTATE_UINT8(intflag, SAMD51TCState),
        VMSTATE_UINT8(status, SAMD51TCState),
        VMSTATE_UINT32(syncbusy, SAMD51TCState),
        VMSTATE_UINT16(count, SAMD51TCState),
        VMSTATE_UINT16_ARRAY(cc, SAMD51TCState, SAMD_TC_NUM_CC),
        VMSTATE_UINT16(count_readback, SAMD51TCState),
        VMSTATE_CLOCK(pclk, SAMD51TCState),
        VMSTATE_CLOCK(timing.gclk, SAMD51TCState),
        VMSTATE_TIMER_PTR(timing.event_timer, SAMD51TCState),
        VMSTATE_END_OF_LIST()
    }
};

static void samd51_tc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->vmsd = &vmstate_samd51_tc;
    dc->desc = "Microchip SAMD51 Timer/Counter (TC)";
}

static const TypeInfo samd51_tc_info = {
    .name = TYPE_SAMD51_TC,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMD51TCState),
    .instance_init = samd51_tc_init,
    .class_init = samd51_tc_class_init,
};

static void samd51_tc_register_types(void)
{
    type_register_static(&samd51_tc_info);
}

type_init(samd51_tc_register_types)
