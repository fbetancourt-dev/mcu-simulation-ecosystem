/*
 * Microchip SAMD51 Timer/Counter (TC v2) Model
 *
 * Implements:
 * - 32-bit CTRLA register, dedicated SYNCBUSY register at 0x10
 * - Dedicated WAVE register at 0x0C (NFRQ, MFRQ, NPWM, MPWM)
 * - STATUS register at 0x0B (STOP bit 0)
 * - COUNT8, COUNT16, and COUNT32 modes
 * - Double-buffered registers (PERBUF at 0x2F, CCBUF at 0x30/0x34)
 * - Dynamic lazy tick evaluation
 * - Discrete NVIC IRQ assertion (OVF, MC0, MC1)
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

static uint64_t samd51_tc_ticks_to_ns(SAMD51TCState *s, uint64_t ticks)
{
    uint64_t clk_period = clock_get(s->timing.gclk); /* in 2^-32 ns units */
    if (!clk_period) {
        return 0;
    }
    uint8_t prescaler_sel = (s->ctrla >> 8) & 0x07;
    uint32_t div = samd51_tc_prescalers[prescaler_sel];
    return (uint64_t)(((unsigned __int128)(ticks * div) * clk_period) >> 32);
}

static uint64_t samd51_tc_ns_to_ticks(SAMD51TCState *s, uint64_t ns)
{
    uint64_t clk_period = clock_get(s->timing.gclk);
    if (!clk_period) {
        return 0;
    }
    uint8_t prescaler_sel = (s->ctrla >> 8) & 0x07;
    uint32_t div = samd51_tc_prescalers[prescaler_sel];
    uint64_t step = clk_period * div;
    if (!step) {
        return 0;
    }
    return (uint64_t)(((unsigned __int128)ns << 32) / step);
}

static uint32_t samd51_tc_get_top(SAMD51TCState *s)
{
    uint8_t mode = (s->ctrla >> 2) & 0x03;
    uint8_t wavegen = s->wave & 0x07;

    if (mode == 1) { /* COUNT8 */
        return s->per ? s->per : 0xFF;
    } else if (mode == 2) { /* COUNT32 */
        if (wavegen == 1 || wavegen == 3) { /* MFRQ / MPWM */
            return s->cc[0];
        }
        return 0xFFFFFFFF;
    } else { /* COUNT16 */
        if (wavegen == 1 || wavegen == 3) { /* MFRQ / MPWM */
            return s->cc[0];
        }
        return 0xFFFF;
    }
}

static uint32_t samd51_tc_get_count(SAMD51TCState *s)
{
    if (!(s->ctrla & (1 << 1)) || (s->status & (1 << 0))) { /* Not enabled or STOP=1 */
        return s->count;
    }

    if (!clock_get(s->timing.gclk)) {
        return s->count; /* Clock gated */
    }

    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    if (now <= s->timing.last_ns) {
        return s->count;
    }

    uint64_t elapsed_ticks = samd51_tc_ns_to_ticks(s, now - s->timing.last_ns);
    uint64_t top = samd51_tc_get_top(s);
    if (top == 0) {
        return 0;
    }

    uint8_t dir = (s->ctrlb >> 0) & 0x01;
    if (!dir) {
        /* Up-counting per DS60001507 §48.6.2.4 */
        return (uint32_t)((s->count + elapsed_ticks) % (top + 1));
    } else {
        /* Down-counting per DS60001507 §48.6.2.4 */
        uint64_t cycle = top + 1;
        uint64_t cur = s->count % cycle;
        uint64_t rem = elapsed_ticks % cycle;
        return (uint32_t)((cur >= rem) ? (cur - rem) : (cur + cycle - rem));
    }
}

static void samd51_tc_rearm(SAMD51TCState *s)
{
    if (!(s->ctrla & (1 << 1)) || (s->status & (1 << 0))) { /* Not enabled or STOP=1 */
        timer_del(s->timing.event_timer);
        return;
    }

    if (!clock_get(s->timing.gclk)) {
        timer_del(s->timing.event_timer);
        return;
    }

    uint64_t top = samd51_tc_get_top(s);
    uint32_t count = samd51_tc_get_count(s);
    uint8_t dir = (s->ctrlb >> 0) & 0x01;
    uint32_t remaining_ticks;
    if (!dir) {
        remaining_ticks = (count < top) ? (top - count) : 1;
    } else {
        remaining_ticks = (count > 0) ? count : 1;
    }
    uint64_t delay_ns = samd51_tc_ticks_to_ns(s, remaining_ticks);
    if (!delay_ns) {
        delay_ns = 1;
    }
    int64_t deadline = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + delay_ns;

    s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    s->count = count;
    timer_mod(s->timing.event_timer, deadline);
}

static void samd51_tc_timer_cb(void *opaque)
{
    SAMD51TCState *s = opaque;

    /* Latch buffer registers on UPDATE if LUPD is not set */
    if (!(s->ctrlb & (1 << 1))) {
        if (s->status & (1 << 4)) { /* CCBUFV0 */
            s->cc[0] = s->ccbuf[0];
            s->status &= ~(1 << 4); /* Clear CCBUFV0 */
        }
        if (s->status & (1 << 5)) { /* CCBUFV1 */
            s->cc[1] = s->ccbuf[1];
            s->status &= ~(1 << 5); /* Clear CCBUFV1 */
        }
        if (s->status & (1 << 3)) { /* PERBUFV is bit 3 */
            s->per = s->perbuf;
            s->status &= ~(1 << 3); /* Clear PERBUFV */
        }
    }

    uint8_t dir = (s->ctrlb >> 0) & 0x01;
    s->count = dir ? samd51_tc_get_top(s) : 0;
    s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    s->intflag |= (1 << 0); /* OVF */
    if (s->cc[0] > 0) {
        s->intflag |= (1 << 4); /* MC0 */
    }
    if (s->cc[1] > 0) {
        s->intflag |= (1 << 5); /* MC1 */
    }

    /* Check one-shot mode: STATUS.STOP is set, ENABLE remains active per DS60001507 §48.6.3.1 */
    if (s->ctrlb & (1 << 2)) {
        s->status |= (1 << 0); /* STOP */
        timer_del(s->timing.event_timer);
    } else {
        samd51_tc_rearm(s);
    }

    if (s->evctrl & (1 << 8)) { /* OVFEO is bit 8 per SVD */
        qemu_irq_pulse(s->event_out);
    }

    samd51_tc_update_irq(s);
}

static uint64_t samd51_tc_read(void *opaque, hwaddr offset, unsigned size)
{
    SAMD51TCState *s = opaque;
    uint32_t val = 0;

    switch (offset) {
    case 0x00: /* CTRLA */
        val = s->ctrla;
        break;
    case 0x04: /* CTRLBCLR */
    case 0x05: /* CTRLBSET */
        val = s->ctrlb;
        break;
    case 0x06: /* EVCTRL */
        val = s->evctrl;
        break;
    case 0x08: /* INTENCLR */
    case 0x09: /* INTENSET */
        val = s->inten;
        break;
    case 0x0A: /* INTFLAG */
        val = s->intflag;
        break;
    case 0x0B: /* STATUS */ {
        uint8_t mode = (s->ctrla >> 2) & 0x03;
        val = s->status;
        if (mode == 2) { /* 32-bit mode masks CCBUFV0/1 per DS60001507 */
            val &= ~((1 << 4) | (1 << 5));
        }
        break;
    }
    case 0x0C: /* WAVE */
        val = s->wave;
        break;
    case 0x0D: /* DRVCTRL */
        val = s->drvctrl;
        break;
    case 0x0F: /* DBGCTRL */
        val = s->dbgctrl;
        break;
    case 0x10: /* SYNCBUSY */
        val = s->syncbusy;
        /* Silicon Handshake: When firmware polls SYNCBUSY, clear the in-flight synchronization flags */
        s->syncbusy = 0;
        break;
    case 0x14: /* COUNT */
    case 0x15:
    case 0x16:
    case 0x17:
        val = samd51_tc_get_count(s);
        break;
    case 0x1B: /* PER (COUNT8) */
        val = s->per;
        break;
    case 0x1C: /* CC0 */
    case 0x1D:
        val = s->cc[0];
        break;
    case 0x1E: /* CC1 in 16-bit, upper CC0 in 32-bit */
    case 0x1F:
        if (((s->ctrla >> 2) & 0x03) == 0) { /* COUNT16 */
            val = s->cc[1];
        } else {
            val = s->cc[0] >> 16;
        }
        break;
    case 0x20: /* CC1 in 32-bit */
    case 0x21:
    case 0x22:
    case 0x23:
        val = s->cc[1];
        break;
    case 0x2F: /* PERBUF */
        val = s->perbuf;
        break;
    case 0x30: /* CCBUF0 */
    case 0x31:
        val = s->ccbuf[0];
        break;
    case 0x32: /* CCBUF1 in 16-bit, upper CCBUF0 in 32-bit */
    case 0x33:
        if (((s->ctrla >> 2) & 0x03) == 0) { /* COUNT16 */
            val = s->ccbuf[1];
        } else {
            val = s->ccbuf[0] >> 16;
        }
        break;
    case 0x34: /* CCBUF1 in 32-bit */
    case 0x35:
    case 0x36:
    case 0x37:
        val = s->ccbuf[1];
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "samd51_tc: read offset 0x%" HWADDR_PRIx "\n", offset);
        break;
    }

    return val;
}

static void samd51_tc_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    SAMD51TCState *s = opaque;

    switch (offset) {
    case 0x00: /* CTRLA */
        if (val & (1 << 0)) { /* SWRST */
            s->ctrla = 0;
            s->ctrlb = 0;
            s->inten = 0;
            s->intflag = 0;
            s->status = (1 << 0); /* STOP=1 */
            s->wave = 0;
            s->count = 0;
            s->per = 0xFF;
            s->perbuf = 0xFF;
            s->cc[0] = 0;
            s->cc[1] = 0;
            s->ccbuf[0] = 0;
            s->ccbuf[1] = 0;
            s->syncbusy = (1 << 0); /* Assert SYNCBUSY.SWRST */
            timer_del(s->timing.event_timer);
            samd51_tc_update_irq(s);
            return;
        }

        /*
         * Silicon Rule: Write Collision Gate.
         * Writing to CTRLA while SYNCBUSY.ENABLE (bit 1) or SWRST (bit 0) is asserted
         * is discarded per DS60001507 synchronization rules.
         */
        if (s->syncbusy & ((1 << 0) | (1 << 1))) {
            return; /* Discard secondary write during active synchronization */
        }

        s->ctrla = val;
        s->syncbusy |= (1 << 1); /* Assert SYNCBUSY.ENABLE on CTRLA write */
        if (s->ctrla & (1 << 1)) { /* ENABLE */
            s->status &= ~(1 << 0); /* Clear STOP */
            s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            samd51_tc_rearm(s);
        } else {
            uint8_t dir = (s->ctrlb >> 0) & 0x01;
            s->count = dir ? samd51_tc_get_top(s) : 0; /* Reload start value per DS60001507 */
            s->status |= (1 << 0); /* STOP */
            timer_del(s->timing.event_timer);
        }
        break;

    case 0x04: /* CTRLBCLR */
        if ((val & (1 << 0)) && (s->ctrlb & (1 << 0))) { /* Clearing DIR while DIR=1 */
            if ((s->ctrla & (1 << 1)) && !(s->status & (1 << 0))) { /* Running */
                s->count = samd51_tc_get_count(s);
                s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                s->ctrlb &= ~(val & 0x07);
                samd51_tc_rearm(s);
                break;
            }
        }
        s->ctrlb &= ~(val & 0x07);
        break;

    case 0x05: { /* CTRLBSET */
        if ((val & (1 << 0)) && !(s->ctrlb & (1 << 0))) { /* Setting DIR while DIR=0 */
            if ((s->ctrla & (1 << 1)) && !(s->status & (1 << 0))) { /* Running */
                s->count = samd51_tc_get_count(s);
                s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                s->ctrlb |= (val & 0x07);
                samd51_tc_rearm(s);
            } else {
                s->ctrlb |= (val & 0x07);
            }
        } else {
            s->ctrlb |= (val & 0x07); /* Control bits: DIR, LUPD, ONESHOT */
        }
        uint8_t cmd = (val >> 5) & 0x07;
        if (cmd == 1) { /* CMD = Retrigger per DS60001507 §48.6.2.5.2 */
            if (!(s->status & (1 << 0))) { /* If running, reload start value per DIR */
                uint8_t dir = (s->ctrlb >> 0) & 0x01;
                s->count = dir ? samd51_tc_get_top(s) : 0;
            }
            s->status &= ~(1 << 0); /* Clear STOP */
            s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            samd51_tc_rearm(s);
        } else if (cmd == 2) { /* CMD = Stop */
            uint8_t dir = (s->ctrlb >> 0) & 0x01;
            s->count = dir ? samd51_tc_get_top(s) : 0; /* Reload start value per DS60001507 */
            s->status |= (1 << 0);
            timer_del(s->timing.event_timer);
        } else if (cmd == 3) { /* CMD = Update (Software UPDATE acts unconditionally, bypassing LUPD) */
            if (s->status & (1 << 4)) {
                s->cc[0] = s->ccbuf[0];
                s->status &= ~(1 << 4); /* Clear CCBUFV0 */
            }
            if (s->status & (1 << 5)) {
                s->cc[1] = s->ccbuf[1];
                s->status &= ~(1 << 5); /* Clear CCBUFV1 */
            }
            if (s->status & (1 << 3)) { /* PERBUFV */
                s->per = s->perbuf;
                s->status &= ~(1 << 3); /* Clear PERBUFV */
            }
            samd51_tc_rearm(s);
        } else if (cmd == 4) { /* CMD = READSYNC */
            s->syncbusy |= (1 << 4); /* Assert SYNCBUSY.COUNT per DS60001507 */
        }
        break;
    }

    case 0x06: /* EVCTRL */
        s->evctrl = val;
        break;

    case 0x08: /* INTENCLR */
        s->inten &= ~val;
        samd51_tc_update_irq(s);
        break;

    case 0x09: /* INTENSET */
        s->inten |= val;
        samd51_tc_update_irq(s);
        break;

    case 0x0A: /* INTFLAG */
        s->intflag &= ~val; /* Write-1-to-Clear */
        samd51_tc_update_irq(s);
        break;

    case 0x0C: /* WAVE */
        s->wave = val & 0x07;
        break;

    case 0x0D: /* DRVCTRL */
        s->drvctrl = val;
        break;

    case 0x0F: /* DBGCTRL */
        s->dbgctrl = val;
        break;

    case 0x10: /* SYNCBUSY */
        /* Silicon Rule: SYNCBUSY is strictly Read-Only. Direct software writes are discarded. */
        return;

    case 0x14: /* COUNT */
    case 0x15:
    case 0x16:
    case 0x17:
        /* Silicon Rule: Discard write collision while SYNCBUSY.COUNT (bit 4) is asserted */
        if (s->syncbusy & (1 << 4)) {
            return;
        }
        s->count = val;
        s->syncbusy |= (1 << 4);
        s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        samd51_tc_rearm(s);
        break;

    case 0x1B: /* PER */
        s->per = val & 0xFF;
        samd51_tc_rearm(s);
        break;

    case 0x1C: /* CC0 */
    case 0x1D:
        /* Silicon Rule: Discard write collision while SYNCBUSY.CC0 (bit 6) is asserted */
        if (s->syncbusy & (1 << 6)) {
            return;
        }
        s->cc[0] = (s->cc[0] & ~0xFFFF) | (val & 0xFFFF);
        s->syncbusy |= (1 << 6);
        samd51_tc_rearm(s);
        break;
    case 0x1E: /* CC1 in 16-bit, upper CC0 in 32-bit */
    case 0x1F:
        if (((s->ctrla >> 2) & 0x03) == 0) { /* COUNT16 */
            if (s->syncbusy & (1 << 7)) {
                return;
            }
            s->cc[1] = val & 0xFFFF;
            s->syncbusy |= (1 << 7);
        } else {
            if (s->syncbusy & (1 << 6)) {
                return;
            }
            s->cc[0] = (s->cc[0] & 0xFFFF) | ((uint32_t)val << 16);
            s->syncbusy |= (1 << 6);
        }
        samd51_tc_rearm(s);
        break;

    case 0x20: /* CC1 in 32-bit */
    case 0x21:
    case 0x22:
    case 0x23:
        if (s->syncbusy & (1 << 7)) {
            return;
        }
        s->cc[1] = val;
        s->syncbusy |= (1 << 7);
        samd51_tc_rearm(s);
        break;

    case 0x2F: /* PERBUF */
        s->perbuf = val & 0xFF;
        s->status |= (1 << 3); /* PERBUFV is bit 3 per DS60001507 */
        break;

    case 0x30: /* CCBUF0 */
    case 0x31:
        s->ccbuf[0] = (s->ccbuf[0] & ~0xFFFF) | (val & 0xFFFF);
        s->status |= (1 << 4); /* CCBUFV0 */
        break;

    case 0x32: /* CCBUF1 in 16-bit, upper CCBUF0 in 32-bit */
    case 0x33:
        if (((s->ctrla >> 2) & 0x03) == 0) { /* COUNT16 */
            s->ccbuf[1] = val & 0xFFFF;
            s->status |= (1 << 5); /* CCBUFV1 */
        } else {
            s->ccbuf[0] = (s->ccbuf[0] & 0xFFFF) | ((uint32_t)val << 16);
            s->status |= (1 << 4); /* CCBUFV0 */
        }
        break;

    case 0x34: /* CCBUF1 in 32-bit */
    case 0x35:
    case 0x36:
    case 0x37:
        s->ccbuf[1] = val;
        s->status |= (1 << 5); /* CCBUFV1 */
        break;

    default:
        qemu_log_mask(LOG_UNIMP, "samd51_tc: write offset 0x%" HWADDR_PRIx " = 0x%" PRIx64 "\n", offset, val);
        break;
    }
}

static const MemoryRegionOps samd51_tc_ops = {
    .read = samd51_tc_read,
    .write = samd51_tc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void samd51_tc_clock_update(void *opaque, ClockEvent event)
{
    SAMD51TCState *s = opaque;
    samd51_tc_rearm(s);
}

static void samd51_tc_event_in(void *opaque, int n, int level)
{
    SAMD51TCState *s = opaque;
    if (!level || !(s->evctrl & (1 << 5))) { /* TCEI bit 5 per SVD */
        return;
    }

    uint8_t evact = s->evctrl & 0x07;
    switch (evact) {
    case 1: /* RETRIGGER per DS60001507 §48.6.2.5.2 */
        if (!(s->status & (1 << 0))) { /* If running, reload start value per DIR */
            uint8_t dir = (s->ctrlb >> 0) & 0x01;
            s->count = dir ? samd51_tc_get_top(s) : 0;
        }
        s->status &= ~(1 << 0); /* Clear STOP */
        s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        samd51_tc_rearm(s);
        break;
    case 2: /* COUNT */
        s->count++;
        break;
    case 3: /* START */
        s->ctrla |= (1 << 1);
        s->status &= ~(1 << 0); /* Clear STOP */
        s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        samd51_tc_rearm(s);
        break;
    default:
        break;
    }
}

static void samd51_tc_init(Object *obj)
{
    SAMD51TCState *s = SAMD51_TC(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &samd51_tc_ops, s, "samd51-tc", 0x400);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);
    sysbus_init_irq(sbd, &s->event_out);

    qdev_init_gpio_in_named(DEVICE(obj), samd51_tc_event_in, "event_in", 1);

    s->timing.gclk = qdev_init_clock_in(DEVICE(obj), "gclk", samd51_tc_clock_update, s, ClockUpdate);
    s->pclk = qdev_init_clock_in(DEVICE(obj), "pclk", NULL, s, 0);

    s->status = (1 << 0); /* STOP = 1 */
    s->per = 0xFF;
    s->perbuf = 0xFF;
}

static void samd51_tc_realize(DeviceState *dev, Error **errp)
{
    SAMD51TCState *s = SAMD51_TC(dev);
    s->timing.event_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, samd51_tc_timer_cb, s);
}

static const VMStateDescription vmstate_samd51_tc = {
    .name = "samd51-tc",
    .version_id = 2,
    .minimum_version_id = 2,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(ctrla, SAMD51TCState),
        VMSTATE_UINT8(ctrlb, SAMD51TCState),
        VMSTATE_UINT16(evctrl, SAMD51TCState),
        VMSTATE_UINT8(inten, SAMD51TCState),
        VMSTATE_UINT8(intflag, SAMD51TCState),
        VMSTATE_UINT8(status, SAMD51TCState),
        VMSTATE_UINT8(wave, SAMD51TCState),
        VMSTATE_UINT8(drvctrl, SAMD51TCState),
        VMSTATE_UINT8(dbgctrl, SAMD51TCState),
        VMSTATE_UINT32(syncbusy, SAMD51TCState),
        VMSTATE_UINT32(count, SAMD51TCState),
        VMSTATE_UINT8(per, SAMD51TCState),
        VMSTATE_UINT8(perbuf, SAMD51TCState),
        VMSTATE_UINT32_ARRAY(cc, SAMD51TCState, SAMD_TC_NUM_CC),
        VMSTATE_UINT32_ARRAY(ccbuf, SAMD51TCState, SAMD_TC_NUM_CC),
        VMSTATE_INT64(timing.last_ns, SAMD51TCState),
        VMSTATE_UINT32(timing.prescaler_div, SAMD51TCState),
        VMSTATE_TIMER_PTR(timing.event_timer, SAMD51TCState),
        VMSTATE_END_OF_LIST()
    }
};

static void samd51_tc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->realize = samd51_tc_realize;
    dc->vmsd = &vmstate_samd51_tc;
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
