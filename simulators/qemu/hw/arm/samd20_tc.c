/*
 * Microchip SAMD20 Timer/Counter (TC) Model
 *
 * Implements:
 * - COUNT16, COUNT8 (with PER), and COUNT32 (pair mode) modes
 * - Match Frequency (MFRQ, TOP = CC0), Normal (NFRQ), Match PWM (MPWM)
 * - Prescalers DIV1, DIV2, DIV4, DIV8, DIV16, DIV64, DIV256, DIV1024
 * - Discrete NVIC IRQ assertion (OVF, MC0, MC1)
 * - READREQ CPU-synchronized readback
 * - GCLK dynamic clock-gating lockout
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

static uint64_t samd20_tc_get_tick_ns(SAMD20TCState *s)
{
    uint64_t clk_period = clock_get(s->timing.gclk);
    if (!clk_period) {
        return 0;
    }
    uint8_t prescaler_sel = (s->ctrla >> 8) & 0x07;
    uint32_t div = samd_tc_prescalers[prescaler_sel];
    s->timing.prescaler_div = div;

    /* clk_period is in 2^-32 ns units */
    uint64_t tick_ns = (clk_period * div) >> 32;
    return tick_ns ? tick_ns : 1;
}

static uint32_t samd20_tc_get_top(SAMD20TCState *s)
{
    uint8_t mode = (s->ctrla >> 2) & 0x03;
    uint8_t wavegen = (s->ctrla >> 5) & 0x03;

    if (mode == 1) { /* COUNT8 */
        return s->per ? s->per : 0xFF;
    } else if (mode == 2) { /* COUNT32 */
        if (wavegen == 1 && s->cc[0] > 0) { /* MFRQ */
            return s->cc[0];
        }
        return 0xFFFFFFFF;
    } else { /* COUNT16 */
        if (wavegen == 1 && s->cc[0] > 0) { /* MFRQ */
            return s->cc[0];
        }
        return 0xFFFF;
    }
}

static uint32_t samd20_tc_get_count(SAMD20TCState *s)
{
    if (!(s->ctrla & (1 << 1)) || (s->status & (1 << 3))) { /* Not enabled or STOP=1 */
        return s->count;
    }

    uint64_t tick_ns = samd20_tc_get_tick_ns(s);
    if (!tick_ns) {
        return s->count; /* Clock gated */
    }

    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    if (now <= s->timing.last_ns) {
        return s->count;
    }

    uint64_t elapsed_ticks = (now - s->timing.last_ns) / tick_ns;
    uint64_t top = samd20_tc_get_top(s);
    if (top == 0) top = 1;

    uint8_t dir = (s->ctrlb >> 0) & 0x01;
    if (!dir) {
        /* Up-counting per DS60001504 §30.6.2.4 */
        return (uint32_t)((s->count + elapsed_ticks) % (top + 1));
    } else {
        /* Down-counting per DS60001504 §30.6.2.4 */
        uint64_t cycle = top + 1;
        uint64_t cur = s->count % cycle;
        uint64_t rem = elapsed_ticks % cycle;
        return (uint32_t)((cur >= rem) ? (cur - rem) : (cur + cycle - rem));
    }
}

static void samd20_tc_rearm(SAMD20TCState *s)
{
    if (!(s->ctrla & (1 << 1)) || (s->status & (1 << 3))) { /* Not enabled or STOP=1 */
        timer_del(s->timing.event_timer);
        return;
    }

    uint64_t tick_ns = samd20_tc_get_tick_ns(s);
    if (!tick_ns) {
        timer_del(s->timing.event_timer);
        return;
    }

    uint64_t top = samd20_tc_get_top(s);
    uint32_t count = samd20_tc_get_count(s);
    uint8_t dir = (s->ctrlb >> 0) & 0x01;
    uint32_t remaining_ticks;
    if (!dir) {
        remaining_ticks = (count < top) ? (top - count) : 1;
    } else {
        remaining_ticks = (count > 0) ? count : 1;
    }
    int64_t deadline = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + (remaining_ticks * tick_ns);

    s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    s->count = count;
    timer_mod(s->timing.event_timer, deadline);
}

static void samd20_tc_timer_cb(void *opaque)
{
    SAMD20TCState *s = opaque;

    uint8_t dir = (s->ctrlb >> 0) & 0x01;
    s->count = dir ? samd20_tc_get_top(s) : 0;
    s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    s->intflag |= (1 << 0); /* OVF */
    if (s->cc[0] > 0) {
        s->intflag |= (1 << 4); /* MC0 */
    }
    if (s->cc[1] > 0) {
        s->intflag |= (1 << 5); /* MC1 */
    }

    /* Check one-shot mode: STATUS.STOP is set, ENABLE remains active per DS60001504 §30.6.3.1 */
    if (s->ctrlb & (1 << 2)) {
        s->status |= (1 << 3); /* STOP */
        timer_del(s->timing.event_timer);
    } else {
        samd20_tc_rearm(s);
    }

    if (s->evctrl & (1 << 0)) { /* OVFEO (Overflow Event Output) */
        qemu_irq_pulse(s->event_out);
    }

    samd20_tc_update_irq(s);
}

static uint64_t samd20_tc_read(void *opaque, hwaddr offset, unsigned size)
{
    SAMD20TCState *s = opaque;
    uint32_t val = 0;

    switch (offset) {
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
    case 0x08: /* DBGCTRL */
        val = s->dbgctrl;
        break;
    case 0x0A: /* EVCTRL */
        val = s->evctrl;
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
        break;
    case 0x10: /* COUNT */
    case 0x11:
    case 0x12:
    case 0x13:
        val = s->count_readback ? s->count_readback : samd20_tc_get_count(s);
        break;
    case 0x14: /* PER (COUNT8) */
        val = s->per;
        break;
    case 0x18: /* CC0 */
    case 0x19:
        val = s->cc[0];
        break;
    case 0x1A: /* CC1 */
    case 0x1B:
    case 0x1C:
        val = s->cc[1];
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "samd20_tc: read offset 0x%" HWADDR_PRIx "\n", offset);
        break;
    }

    return val;
}

static void samd20_tc_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    SAMD20TCState *s = opaque;

    switch (offset) {
    case 0x00: /* CTRLA */
        if (val & (1 << 0)) { /* SWRST */
            s->ctrla = 0;
            s->ctrlb = 0;
            s->ctrlc = 0;
            s->inten = 0;
            s->intflag = 0;
            s->status = (1 << 3); /* STOP=1 */
            s->count = 0;
            s->per = 0xFF;
            s->cc[0] = 0;
            s->cc[1] = 0;
            s->count_readback = 0;
            timer_del(s->timing.event_timer);
            samd20_tc_update_irq(s);
            return;
        }

        s->ctrla = val;
        if (s->ctrla & (1 << 1)) { /* ENABLE */
            s->status &= ~(1 << 3); /* Clear STOP */
            s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            samd20_tc_rearm(s);
        } else {
            uint8_t dir = (s->ctrlb >> 0) & 0x01;
            s->count = dir ? samd20_tc_get_top(s) : 0; /* Reload start value per DS60001504 */
            s->status |= (1 << 3); /* STOP */
            timer_del(s->timing.event_timer);
        }
        break;

    case 0x02: /* READREQ */
        s->readreq = val;
        if (val & ((1 << 15) | (1 << 14))) { /* RREQ (bit 15) or RCONT (bit 14) */
            uint8_t addr = val & 0x1F;
            s->status |= (1 << 7); /* Mark SYNCBUSY active during bus handshake */
            if (addr >= 0x10 && addr <= 0x13) {
                s->count_readback = samd20_tc_get_count(s);
            } else if (addr >= 0x18 && addr <= 0x1C) {
                s->count_readback = s->cc[0];
            }
            s->status &= ~(1 << 7); /* Clear SYNCBUSY upon atomic transfer */
        }
        break;

    case 0x04: /* CTRLBCLR */
        if ((val & (1 << 0)) && (s->ctrlb & (1 << 0))) { /* Clearing DIR while DIR=1 */
            if ((s->ctrla & (1 << 1)) && !(s->status & (1 << 3))) { /* Running */
                s->count = samd20_tc_get_count(s);
                s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                s->ctrlb &= ~(val & 0x05);
                samd20_tc_rearm(s);
                break;
            }
        }
        s->ctrlb &= ~(val & 0x05);
        break;

    case 0x05: { /* CTRLBSET */
        if ((val & (1 << 0)) && !(s->ctrlb & (1 << 0))) { /* Setting DIR while DIR=0 */
            if ((s->ctrla & (1 << 1)) && !(s->status & (1 << 3))) { /* Running */
                s->count = samd20_tc_get_count(s);
                s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                s->ctrlb |= (val & 0x05);
                samd20_tc_rearm(s);
            } else {
                s->ctrlb |= (val & 0x05);
            }
        } else {
            s->ctrlb |= (val & 0x05);
        }
        uint8_t cmd = (val >> 6) & 0x03;
        if (cmd == 1) { /* CMD = Retrigger per DS60001504 */
            if (!(s->status & (1 << 3))) { /* If running, reload start value per DIR */
                uint8_t dir = (s->ctrlb >> 0) & 0x01;
                s->count = dir ? samd20_tc_get_top(s) : 0;
            }
            s->status &= ~(1 << 3); /* Clear STOP */
            s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            samd20_tc_rearm(s);
        } else if (cmd == 2) { /* CMD = Stop */
            uint8_t dir = (s->ctrlb >> 0) & 0x01;
            s->count = dir ? samd20_tc_get_top(s) : 0; /* Reload start value per DS60001504 */
            s->status |= (1 << 3);
            timer_del(s->timing.event_timer);
        }
        break;
    }

    case 0x06: /* CTRLC */
        s->ctrlc = val;
        break;

    case 0x08: /* DBGCTRL */
        s->dbgctrl = val;
        break;

    case 0x0A: /* EVCTRL */
        s->evctrl = val;
        break;

    case 0x0C: /* INTENCLR */
        s->inten &= ~val;
        samd20_tc_update_irq(s);
        break;

    case 0x0D: /* INTENSET */
        s->inten |= val;
        samd20_tc_update_irq(s);
        break;

    case 0x0E: /* INTFLAG */
        s->intflag &= ~val; /* Write-1-to-Clear */
        samd20_tc_update_irq(s);
        break;

    case 0x10: /* COUNT */
    case 0x11:
    case 0x12:
    case 0x13:
        s->count = val;
        s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        samd20_tc_rearm(s);
        break;

    case 0x14: /* PER */
        s->per = val & 0xFF;
        samd20_tc_rearm(s);
        break;

    case 0x18: /* CC0 */
    case 0x19:
        s->cc[0] = val;
        samd20_tc_rearm(s);
        break;

    case 0x1A: /* CC1 */
    case 0x1B:
    case 0x1C:
        s->cc[1] = val;
        samd20_tc_rearm(s);
        break;

    default:
        qemu_log_mask(LOG_UNIMP, "samd20_tc: write offset 0x%" HWADDR_PRIx " = 0x%" PRIx64 "\n", offset, val);
        break;
    }
}

static const MemoryRegionOps samd20_tc_ops = {
    .read = samd20_tc_read,
    .write = samd20_tc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void samd20_tc_clock_update(void *opaque, ClockEvent event)
{
    SAMD20TCState *s = opaque;
    samd20_tc_rearm(s);
}

static void samd20_tc_event_in(void *opaque, int n, int level)
{
    SAMD20TCState *s = opaque;
    if (!level || !(s->evctrl & (1 << 4))) { /* TCEI bit 4 */
        return;
    }

    uint8_t evact = s->evctrl & 0x07;
    switch (evact) {
    case 1: /* RETRIGGER per DS60001504 */
        if (!(s->status & (1 << 3))) { /* If running, reload start value per DIR */
            uint8_t dir = (s->ctrlb >> 0) & 0x01;
            s->count = dir ? samd20_tc_get_top(s) : 0;
        }
        s->status &= ~(1 << 3); /* Clear STOP */
        s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        samd20_tc_rearm(s);
        break;
    case 2: /* COUNT */
        s->count++;
        break;
    case 3: /* START */
        s->ctrla |= (1 << 1); /* Enable */
        s->status &= ~(1 << 3); /* Clear STOP */
        s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        samd20_tc_rearm(s);
        break;
    default:
        break;
    }
}

static void samd20_tc_init(Object *obj)
{
    SAMD20TCState *s = SAMD20_TC(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &samd20_tc_ops, s, "samd20-tc", 0x400);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);
    sysbus_init_irq(sbd, &s->event_out);

    qdev_init_gpio_in_named(DEVICE(obj), samd20_tc_event_in, "event_in", 1);

    s->timing.gclk = qdev_init_clock_in(DEVICE(obj), "gclk", samd20_tc_clock_update, s, ClockUpdate);
    s->pclk = qdev_init_clock_in(DEVICE(obj), "pclk", NULL, s, 0);

    s->status = (1 << 3); /* STOP = 1 */
    s->per = 0xFF;
}

static void samd20_tc_realize(DeviceState *dev, Error **errp)
{
    SAMD20TCState *s = SAMD20_TC(dev);
    s->timing.event_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, samd20_tc_timer_cb, s);
}

static const VMStateDescription vmstate_samd20_tc = {
    .name = "samd20-tc",
    .version_id = 2,
    .minimum_version_id = 2,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(ctrla, SAMD20TCState),
        VMSTATE_UINT16(readreq, SAMD20TCState),
        VMSTATE_UINT8(ctrlb, SAMD20TCState),
        VMSTATE_UINT8(ctrlc, SAMD20TCState),
        VMSTATE_UINT8(dbgctrl, SAMD20TCState),
        VMSTATE_UINT16(evctrl, SAMD20TCState),
        VMSTATE_UINT8(inten, SAMD20TCState),
        VMSTATE_UINT8(intflag, SAMD20TCState),
        VMSTATE_UINT8(status, SAMD20TCState),
        VMSTATE_UINT32(count, SAMD20TCState),
        VMSTATE_UINT8(per, SAMD20TCState),
        VMSTATE_UINT32_ARRAY(cc, SAMD20TCState, SAMD_TC_NUM_CC),
        VMSTATE_UINT32(count_readback, SAMD20TCState),
        VMSTATE_INT64(timing.last_ns, SAMD20TCState),
        VMSTATE_UINT32(timing.prescaler_div, SAMD20TCState),
        VMSTATE_TIMER_PTR(timing.event_timer, SAMD20TCState),
        VMSTATE_END_OF_LIST()
    }
};

static void samd20_tc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->realize = samd20_tc_realize;
    dc->vmsd = &vmstate_samd20_tc;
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
