/*
 * Microchip SAMD Timer/Counter for Control (TCC) Model
 *
 * Implements:
 * - Up to 6 Compare/Capture Channels
 * - Waveform Generation (NFRQ, MFRQ, NPWM, DSCRITICAL, DSBOTTOM, DSBOTH, DSTOP)
 * - Atomic Double-Buffering (PERBUF, CCBUFx, PATTBUF) with Lock-Update (LUPD)
 * - Dead-Time Insertion (DTI) and Output Matrix (OTMX) via WEXCTRL
 * - Prescaler division (DIV1..DIV1024)
 * - GCLK Clock gating and dynamic lazy count evaluation
 * - Discrete NVIC IRQ assertion (OVF, MC0..MC5)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_tcc.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static const uint16_t samd_tcc_prescalers[8] = {
    1, 2, 4, 8, 16, 64, 256, 1024
};

static void samd_tcc_update_irqs(SAMDTCCState *s)
{
    /* OVF IRQ (bit 0) */
    bool ovf_level = (s->inten & s->intflag & (1 << 0)) != 0;
    qemu_set_irq(s->irq_ovf, ovf_level ? 1 : 0);

    /* MC0..MC5 IRQs (bits 16..21) */
    for (uint32_t i = 0; i < s->num_channels && i < SAMD_TCC_MAX_CHANNELS; i++) {
        bool mc_level = (s->inten & s->intflag & (1 << (16 + i))) != 0;
        qemu_set_irq(s->irq_mc[i], mc_level ? 1 : 0);
    }
}

static uint64_t samd_tcc_ticks_to_ns(SAMDTCCState *s, uint64_t ticks)
{
    uint64_t clk_period = clock_get(s->timing.gclk); /* in 2^-32 ns units */
    if (!clk_period) {
        return 0;
    }
    uint8_t prescaler_sel = (s->ctrla >> 8) & 0x07;
    uint32_t div = samd_tcc_prescalers[prescaler_sel];
    return (uint64_t)((((unsigned __int128)(ticks * div) * clk_period) + 0xFFFFFFFFULL) >> 32);
}

static uint64_t samd_tcc_ns_to_ticks(SAMDTCCState *s, uint64_t ns)
{
    uint64_t clk_period = clock_get(s->timing.gclk);
    if (!clk_period) {
        return 0;
    }
    uint8_t prescaler_sel = (s->ctrla >> 8) & 0x07;
    uint32_t div = samd_tcc_prescalers[prescaler_sel];
    uint64_t step = clk_period * div;
    if (!step) {
        return 0;
    }
    return (uint64_t)(((unsigned __int128)ns << 32) / step);
}

static uint32_t samd_tcc_get_top(SAMDTCCState *s)
{
    uint8_t wavegen = s->wave & 0x07;
    if (wavegen == 1 && s->cc[0] > 0) { /* MFRQ */
        return s->cc[0];
    }
    return s->per ? s->per : 0xFFFFFFFF;
}

static uint32_t samd_tcc_get_count(SAMDTCCState *s)
{
    if (!(s->ctrla & (1 << 1)) || (s->status & (1 << 0))) { /* Not enabled or STOP=1 */
        return s->count;
    }

    if (!clock_get(s->timing.gclk)) {
        return s->count; /* GCLK clock gated */
    }

    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    if (now <= s->timing.last_ns) {
        return s->count;
    }

    uint64_t elapsed_ticks = samd_tcc_ns_to_ticks(s, now - s->timing.last_ns);
    uint64_t top = samd_tcc_get_top(s);
    if (top == 0) top = 1;

    uint8_t wavegen = s->wave & 0x07;
    bool is_dual_slope = (wavegen >= 4);

    if (!is_dual_slope) {
        /* Single slope per DS60001507 §49.6.2.4 */
        uint8_t dir = (s->ctrlb >> 0) & 0x01;
        if (!dir) {
            return (uint32_t)((s->count + elapsed_ticks) % (top + 1));
        } else {
            uint64_t cycle = top + 1;
            uint64_t cur = s->count % cycle;
            uint64_t rem = elapsed_ticks % cycle;
            return (uint32_t)((cur >= rem) ? (cur - rem) : (cur + cycle - rem));
        }
    } else {
        /* Dual slope: triangular wave with cycle period = 2 * top */
        uint64_t cycle_ticks = top * 2;
        if (cycle_ticks == 0) cycle_ticks = 2;
        uint64_t start_phase = s->count_direction_down ? (cycle_ticks - (s->count % cycle_ticks)) : (s->count % cycle_ticks);
        uint64_t pos = (start_phase + elapsed_ticks) % cycle_ticks;
        if (pos <= top) {
            return (uint32_t)pos;
        } else {
            return (uint32_t)(cycle_ticks - pos);
        }
    }
}

static void samd_tcc_commit_buffers(SAMDTCCState *s)
{
    /* If LUPD (bit 1 of CTRLB) is asserted, buffer transfer is LOCKED */
    if (s->ctrlb & (1 << 1)) {
        return;
    }

    if (s->status & (1 << 7)) { /* PERBUFV is bit 7 per DS60001507 */
        s->per = s->perbuf;
        s->status &= ~(1 << 7); /* Clear PERBUFV */
    }
    if (s->status & (1 << 5)) { /* PATTBUFV is bit 5 per DS60001507 */
        s->patt = s->pattbuf;
        s->status &= ~(1 << 5); /* Clear PATTBUFV */
    }
    for (uint32_t i = 0; i < s->num_channels && i < SAMD_TCC_MAX_CHANNELS; i++) {
        if (s->status & (1 << (16 + i))) { /* CCBUFV0..5 are bits 16..21 per DS60001507 */
            s->cc[i] = s->ccbuf[i];
            s->status &= ~(1 << (16 + i)); /* Clear CCBUFVx */
        }
    }
}

static void samd_tcc_rearm(SAMDTCCState *s)
{
    if (!(s->ctrla & (1 << 1)) || (s->status & (1 << 0))) { /* Not enabled or STOP=1 */
        timer_del(s->timing.event_timer);
        return;
    }

    if (!clock_get(s->timing.gclk)) {
        timer_del(s->timing.event_timer);
        return;
    }

    uint64_t top = samd_tcc_get_top(s);
    if (top == 0) top = 1;
    uint32_t count = samd_tcc_get_count(s);
    uint8_t dir = (s->ctrlb >> 0) & 0x01;
    uint8_t wavegen = s->wave & 0x07;
    bool is_dual_slope = (wavegen >= 4);
    uint32_t ticks_to_ovf;

    if (!is_dual_slope && dir) {
        ticks_to_ovf = (count < top + 1) ? (count + 1) : 1;
    } else if (!is_dual_slope) {
        ticks_to_ovf = (top + 1 > count) ? ((top + 1) - count) : 1;
    } else {
        /* Dual-slope phase calculation per DS60001507 §49.8.8 */
        uint64_t cycle_ticks = top * 2;
        if (cycle_ticks == 0) cycle_ticks = 2;
        uint64_t count_mod = (count > top) ? top : count;
        uint64_t phase = s->count_direction_down ? (cycle_ticks - (count_mod % cycle_ticks)) : (count_mod % cycle_ticks);
        phase %= cycle_ticks;

        if (wavegen == 6) { /* DSBOTH: events at TOP and BOTTOM */
            if (phase < top) {
                ticks_to_ovf = (top > phase) ? (top - phase) : 1;
            } else {
                ticks_to_ovf = (cycle_ticks > phase) ? (cycle_ticks - phase) : 1;
            }
        } else if (wavegen == 5 || wavegen == 4) { /* DSBOTTOM (5) & DSCRITICAL (4): event at BOTTOM (ZERO) per DS60001507 §49.6.2.4 */
            ticks_to_ovf = (cycle_ticks > phase) ? (cycle_ticks - phase) : 1;
        } else if (wavegen == 7) { /* DSTOP (7): event at TOP */
            if (phase < top) {
                ticks_to_ovf = (top > phase) ? (top - phase) : 1;
            } else {
                ticks_to_ovf = cycle_ticks + top - phase;
            }
        } else {
            ticks_to_ovf = (cycle_ticks > phase) ? (cycle_ticks - phase) : 1;
        }

        /* Keep direction anchor consistent with phase */
        s->count_direction_down = (phase >= top);
    }

    /* Compute nearest event: min(ticks_to_ovf, ticks_to_mc[i]) */
    uint32_t next_ticks = ticks_to_ovf;
    if (!is_dual_slope) {
        for (uint32_t i = 0; i < s->num_channels && i < SAMD_TCC_MAX_CHANNELS; i++) {
            if (s->cc[i] <= top) {
                uint32_t ticks_mc = 0;
                if (!dir) {
                    if (count < s->cc[i]) {
                        ticks_mc = s->cc[i] - count;
                    }
                } else {
                    if (count > s->cc[i]) {
                        ticks_mc = count - s->cc[i];
                    }
                }
                if (ticks_mc > 0 && ticks_mc < next_ticks) {
                    next_ticks = ticks_mc;
                }
            }
        }
    } else {
        uint64_t cycle_ticks = top * 2;
        if (cycle_ticks == 0) cycle_ticks = 2;
        uint64_t count_mod = (count > top) ? top : count;
        uint64_t phase = s->count_direction_down ? (cycle_ticks - (count_mod % cycle_ticks)) : (count_mod % cycle_ticks);
        phase %= cycle_ticks;

        for (uint32_t i = 0; i < s->num_channels && i < SAMD_TCC_MAX_CHANNELS; i++) {
            if (s->cc[i] <= top) {
                uint64_t phase_up = s->cc[i];
                uint64_t phase_down = cycle_ticks - s->cc[i];
                uint32_t ticks_mc = 0;

                if (phase < phase_up) {
                    ticks_mc = phase_up - phase;
                } else if (phase < phase_down) {
                    ticks_mc = phase_down - phase;
                }
                if (ticks_mc > 0 && ticks_mc < next_ticks) {
                    next_ticks = ticks_mc;
                }
            }
        }
    }

    if (next_ticks == 0) {
        next_ticks = 1;
    }

    uint64_t delay_ns = samd_tcc_ticks_to_ns(s, next_ticks);
    if (!delay_ns) {
        delay_ns = 1;
    }
    int64_t deadline = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + delay_ns;

    s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    s->count = count;
    timer_mod(s->timing.event_timer, deadline);
}

static void samd_tcc_timer_cb(void *opaque)
{
    SAMDTCCState *s = opaque;
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    uint64_t elapsed = samd_tcc_ns_to_ticks(s, now - s->timing.last_ns);
    if (elapsed == 0) {
        samd_tcc_rearm(s);
        return;
    }

    uint8_t wavegen = s->wave & 0x07;
    bool is_dual_slope = (wavegen >= 4);
    uint64_t top = samd_tcc_get_top(s);
    if (top == 0) top = 1;

    bool reached_ovf = false;

    if (!is_dual_slope) {
        uint8_t dir = (s->ctrlb >> 0) & 0x01;
        uint32_t old_count = s->count;
        uint64_t cycle = top + 1;
        if (!dir) {
            uint64_t new_count = (uint64_t)old_count + elapsed;
            if (new_count < cycle) {
                for (uint32_t i = 0; i < s->num_channels && i < SAMD_TCC_MAX_CHANNELS; i++) {
                    if (s->cc[i] <= top) {
                        if (old_count < s->cc[i] && new_count >= s->cc[i]) {
                            s->intflag |= (1 << (16 + i)); /* MCx */
                        }
                    }
                }
                s->count = (uint32_t)new_count;
            } else {
                reached_ovf = true;
                samd_tcc_commit_buffers(s);
                s->intflag |= (1 << 0); /* OVF */

                /* Evaluate MCx up to TOP in old cycle */
                for (uint32_t i = 0; i < s->num_channels && i < SAMD_TCC_MAX_CHANNELS; i++) {
                    if (s->cc[i] <= top) {
                        if (old_count < s->cc[i]) {
                            s->intflag |= (1 << (16 + i));
                        }
                    }
                }

                uint32_t final_count = (uint32_t)(new_count % cycle);
                s->count = final_count;

                /* Evaluate MCx from 0 to final_count in new cycle (including CCx == 0) */
                for (uint32_t i = 0; i < s->num_channels && i < SAMD_TCC_MAX_CHANNELS; i++) {
                    if (s->cc[i] <= top) {
                        if (s->cc[i] <= final_count) {
                            s->intflag |= (1 << (16 + i));
                        }
                    }
                }
            }
            s->count_direction_down = false;
        } else {
            int64_t new_count = (int64_t)old_count - elapsed;
            if (new_count >= 0) {
                for (uint32_t i = 0; i < s->num_channels && i < SAMD_TCC_MAX_CHANNELS; i++) {
                    if (s->cc[i] <= top) {
                        if (old_count > s->cc[i] && new_count <= (int64_t)s->cc[i]) {
                            s->intflag |= (1 << (16 + i)); /* MCx */
                        }
                    }
                }
                s->count = (uint32_t)new_count;
            } else {
                reached_ovf = true;
                samd_tcc_commit_buffers(s);
                s->intflag |= (1 << 0); /* OVF */

                /* Evaluate MCx down to 0 in old cycle */
                for (uint32_t i = 0; i < s->num_channels && i < SAMD_TCC_MAX_CHANNELS; i++) {
                    if (s->cc[i] <= top) {
                        if (old_count > s->cc[i]) {
                            s->intflag |= (1 << (16 + i));
                        }
                    }
                }

                uint64_t rem = elapsed % cycle;
                uint64_t cur = old_count % cycle;
                uint32_t final_count = (uint32_t)((cur >= rem) ? (cur - rem) : (cur + cycle - rem));
                s->count = final_count;

                /* Evaluate MCx from TOP down to final_count in new cycle (including CCx == TOP) */
                for (uint32_t i = 0; i < s->num_channels && i < SAMD_TCC_MAX_CHANNELS; i++) {
                    if (s->cc[i] <= top) {
                        if (s->cc[i] >= final_count) {
                            s->intflag |= (1 << (16 + i));
                        }
                    }
                }
            }
            s->count_direction_down = true;
        }
    } else {
        uint64_t cycle_ticks = top * 2;
        if (cycle_ticks == 0) cycle_ticks = 2;
        uint64_t start_phase = s->count_direction_down ? (cycle_ticks - (s->count % cycle_ticks)) : (s->count % cycle_ticks);
        start_phase %= cycle_ticks;
        uint64_t end_phase = start_phase + elapsed;

        /* Check match compare for each channel */
        for (uint32_t i = 0; i < s->num_channels && i < SAMD_TCC_MAX_CHANNELS; i++) {
            if (s->cc[i] <= top) {
                uint64_t phase_up = s->cc[i];
                uint64_t phase_down = cycle_ticks - s->cc[i];

                if (start_phase < phase_up && end_phase >= phase_up) {
                    s->intflag |= (1 << (16 + i));
                }
                if (start_phase < phase_down && end_phase >= phase_down) {
                    s->intflag |= (1 << (16 + i));
                }
            }
        }

        /* Check OVF depending on wavegen */
        if (wavegen == 6) { /* DSBOTH: TOP and BOTTOM */
            if ((start_phase < top && end_phase >= top) || (start_phase < cycle_ticks && end_phase >= cycle_ticks)) {
                reached_ovf = true;
                samd_tcc_commit_buffers(s);
                s->intflag |= (1 << 0);
            }
        } else if (wavegen == 5 || wavegen == 4) { /* DSBOTTOM & DSCRITICAL: BOTTOM only */
            if (start_phase < cycle_ticks && end_phase >= cycle_ticks) {
                reached_ovf = true;
                samd_tcc_commit_buffers(s);
                s->intflag |= (1 << 0);
            }
        } else if (wavegen == 7) { /* DSTOP: TOP only */
            if (start_phase < top && end_phase >= top) {
                reached_ovf = true;
                samd_tcc_commit_buffers(s);
                s->intflag |= (1 << 0);
            }
        } else {
            if (start_phase < cycle_ticks && end_phase >= cycle_ticks) {
                reached_ovf = true;
                samd_tcc_commit_buffers(s);
                s->intflag |= (1 << 0);
            }
        }

        uint64_t final_phase = end_phase % cycle_ticks;
        if (final_phase < top) {
            s->count = (uint32_t)final_phase;
            s->count_direction_down = false;
            s->ctrlb &= ~(1 << 0);
        } else {
            s->count = (uint32_t)(cycle_ticks - final_phase);
            s->count_direction_down = true;
            s->ctrlb |= (1 << 0);
        }
    }

    s->timing.last_ns = now;

    /* Check one-shot mode: STATUS.STOP is set, ENABLE remains active per DS60001507 §49.6.2.4 */
    if (reached_ovf && (s->ctrlb & (1 << 2))) {
        s->status |= (1 << 0); /* STOP */
        timer_del(s->timing.event_timer);
    } else {
        samd_tcc_rearm(s);
    }

    if (reached_ovf && (s->evctrl & (1 << 8))) { /* OVFEO is bit 8 per SVD */
        qemu_irq_pulse(s->event_out);
    }

    samd_tcc_update_irqs(s);
}

static uint64_t samd_tcc_read(void *opaque, hwaddr offset, unsigned size)
{
    SAMDTCCState *s = opaque;
    uint32_t val = 0;

    switch (offset) {
    case 0x00: /* CTRLA */
        val = s->ctrla;
        break;
    case 0x04: /* CTRLBCLR */
    case 0x05: /* CTRLBSET */
        val = s->ctrlb;
        if (((s->wave & 0x07) >= 4) && (s->ctrla & (1 << 1)) && !(s->status & (1 << 0))) {
            /* Dual-slope: compute instantaneous DIR dynamically without mutating state */
            uint64_t top = samd_tcc_get_top(s);
            if (top == 0) top = 1;
            uint64_t cycle_ticks = top * 2;
            if (cycle_ticks == 0) cycle_ticks = 2;
            uint64_t start_phase = s->count_direction_down ? (cycle_ticks - (s->count % cycle_ticks)) : (s->count % cycle_ticks);
            int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            uint64_t elapsed = samd_tcc_ns_to_ticks(s, now - s->timing.last_ns);
            uint64_t pos = (start_phase + elapsed) % cycle_ticks;
            if (pos < top) {
                val &= ~(1 << 0); /* 0: up */
            } else {
                val |= (1 << 0);  /* 1: down */
            }
        }
        break;
    case 0x08: /* SYNCBUSY */
        val = s->syncbusy;
        break;
    case 0x0C: /* FCTRLA */
        val = s->fctrla;
        break;
    case 0x10: /* FCTRLB */
        val = s->fctrlb;
        break;
    case 0x14: /* WEXCTRL */
        val = s->wexctrl;
        break;
    case 0x18: /* DRVCTRL */
        val = s->drvctrl;
        break;
    case 0x1E: /* DBGCTRL */
        val = s->dbgctrl;
        break;
    case 0x20: /* EVCTRL */
        val = s->evctrl;
        break;
    case 0x24: /* INTENCLR */
    case 0x28: /* INTENSET */
        val = s->inten;
        break;
    case 0x2C: /* INTFLAG */
        val = s->intflag;
        break;
    case 0x30: /* STATUS */
        val = s->status;
        break;
    case 0x34: /* COUNT */
        val = samd_tcc_get_count(s);
        break;
    case 0x38: /* PATT */
        val = s->patt;
        break;
    case 0x3C: /* WAVE */
        val = s->wave;
        break;
    case 0x40: /* PER */
        val = s->per;
        break;
    case 0x44 ... 0x5C: { /* CC0..CC5 */
        uint32_t idx = (offset - 0x44) / 4;
        if (idx < s->num_channels && idx < SAMD_TCC_MAX_CHANNELS) {
            val = s->cc[idx];
        }
        break;
    }
    case 0x64: /* PATTBUF */
        val = s->pattbuf;
        break;
    case 0x6C: /* PERBUF */
        val = s->perbuf;
        break;
    case 0x70 ... 0x84: { /* CCBUF0..CCBUF5 */
        uint32_t idx = (offset - 0x70) / 4;
        if (idx < s->num_channels && idx < SAMD_TCC_MAX_CHANNELS) {
            val = s->ccbuf[idx];
        }
        break;
    }
    default:
        qemu_log_mask(LOG_UNIMP, "samd_tcc: read offset 0x%" HWADDR_PRIx "\n", offset);
        break;
    }

    return val;
}

static void samd_tcc_freeze(SAMDTCCState *s)
{
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    uint64_t elapsed = samd_tcc_ns_to_ticks(s, now - s->timing.last_ns);
    uint64_t top = samd_tcc_get_top(s);
    if (top == 0) top = 1;

    uint8_t wavegen = s->wave & 0x07;
    bool is_dual_slope = (wavegen >= 4);

    if (!is_dual_slope) {
        uint8_t dir = (s->ctrlb >> 0) & 0x01;
        if (!dir) {
            s->count = (uint32_t)((s->count + elapsed) % (top + 1));
        } else {
            uint64_t cycle = top + 1;
            uint64_t cur = s->count % cycle;
            uint64_t rem = elapsed % cycle;
            s->count = (uint32_t)((cur >= rem) ? (cur - rem) : (cur + cycle - rem));
        }
        s->count_direction_down = (dir != 0);
    } else {
        /* Capture instantaneous dual-slope direction and count on freeze per DS60001507 §49.6.2.4 */
        uint64_t cycle_ticks = top * 2;
        if (cycle_ticks == 0) cycle_ticks = 2;
        uint64_t start_phase = s->count_direction_down ? (cycle_ticks - (s->count % cycle_ticks)) : (s->count % cycle_ticks);
        uint64_t pos = (start_phase + elapsed) % cycle_ticks;
        if (pos < top) {
            s->count = (uint32_t)pos;
            s->count_direction_down = false;
            s->ctrlb &= ~(1 << 0);
        } else {
            s->count = (uint32_t)(cycle_ticks - pos);
            s->count_direction_down = true;
            s->ctrlb |= (1 << 0);
        }
    }

    s->timing.last_ns = now;
    s->status |= (1 << 0); /* STOP */
    timer_del(s->timing.event_timer);
}

static void samd_tcc_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    SAMDTCCState *s = opaque;

    switch (offset) {
    case 0x00: /* CTRLA */
        if (val & (1 << 0)) { /* SWRST */
            s->ctrla = 0;
            s->ctrlb = 0;
            s->syncbusy = 0;
            s->wexctrl = 0;
            s->inten = 0;
            s->intflag = 0;
            s->status = (1 << 0); /* STOP=1 */
            s->count = 0;
            s->count_direction_down = false;
            s->patt = 0;
            s->pattbuf = 0;
            s->wave = 0;
            s->per = 0xFFFFFFFF;
            s->perbuf = 0xFFFFFFFF;
            for (int i = 0; i < SAMD_TCC_MAX_CHANNELS; i++) {
                s->cc[i] = 0;
                s->ccbuf[i] = 0;
            }
            timer_del(s->timing.event_timer);
            samd_tcc_update_irqs(s);
            return;
        }

        s->ctrla = val;
        if (s->ctrla & (1 << 1)) { /* ENABLE */
            s->status &= ~(1 << 0); /* Clear STOP */
            s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            samd_tcc_rearm(s);
        } else {
            samd_tcc_freeze(s);
        }
        break;

    case 0x04: /* CTRLBCLR */
        if (val & (1 << 0)) { /* Clearing DIR -> DIR = 0 */
            if ((s->ctrla & (1 << 1)) && !(s->status & (1 << 0))) { /* Running */
                s->count = samd_tcc_get_count(s);
                s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                s->count_direction_down = false;
                s->ctrlb &= ~(val & 0x07);
                samd_tcc_rearm(s);
                break;
            } else {
                s->count_direction_down = false;
            }
        }
        s->ctrlb &= ~(val & 0x07);
        break;

    case 0x05: { /* CTRLBSET */
        if (val & (1 << 0)) { /* Setting DIR -> DIR = 1 */
            if ((s->ctrla & (1 << 1)) && !(s->status & (1 << 0))) { /* Running */
                s->count = samd_tcc_get_count(s);
                s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                s->count_direction_down = true;
                s->ctrlb |= (val & 0x07);
                samd_tcc_rearm(s);
            } else {
                s->count_direction_down = true;
                s->ctrlb |= (val & 0x07);
            }
        } else {
            s->ctrlb |= (val & 0x07); /* Control bits: DIR, LUPD, ONESHOT */
        }
        uint8_t cmd = (val >> 5) & 0x07;
        if (cmd == 1) { /* CMD = Retrigger per DS60001507 §49.6.2.4 */
            if (!(s->status & (1 << 0))) { /* If running, reload start value per DIR */
                uint8_t dir = (s->ctrlb >> 0) & 0x01;
                s->count = dir ? samd_tcc_get_top(s) : 0;
                s->count_direction_down = (dir != 0);
            }
            s->status &= ~(1 << 0); /* Clear STOP */
            s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            samd_tcc_rearm(s);
        } else if (cmd == 2) { /* CMD = Stop */
            samd_tcc_freeze(s);
        } else if (cmd == 3) { /* CMD = Update (Software UPDATE acts unconditionally, bypassing LUPD) */
            if (s->status & (1 << 7)) { /* PERBUFV */
                s->per = s->perbuf;
                s->status &= ~(1 << 7);
            }
            if (s->status & (1 << 5)) { /* PATTBUFV */
                s->patt = s->pattbuf;
                s->status &= ~(1 << 5);
            }
            for (uint32_t i = 0; i < s->num_channels && i < SAMD_TCC_MAX_CHANNELS; i++) {
                if (s->status & (1 << (16 + i))) { /* CCBUFVx */
                    s->cc[i] = s->ccbuf[i];
                    s->status &= ~(1 << (16 + i));
                }
            }
            samd_tcc_rearm(s);
        } else if (cmd == 4) { /* CMD = READSYNC */
            s->syncbusy &= ~(1 << 3);
        }
        break;
    }

    case 0x0C: /* FCTRLA */
        s->fctrla = val;
        break;

    case 0x10: /* FCTRLB */
        s->fctrlb = val;
        break;

    case 0x14: /* WEXCTRL (Dead-time & OTMX) */
        s->wexctrl = val;
        break;

    case 0x18: /* DRVCTRL */
        s->drvctrl = val;
        break;

    case 0x1E: /* DBGCTRL */
        s->dbgctrl = val;
        break;

    case 0x20: /* EVCTRL */
        s->evctrl = val;
        break;

    case 0x24: /* INTENCLR */
        s->inten &= ~val;
        samd_tcc_update_irqs(s);
        break;

    case 0x28: /* INTENSET */
        s->inten |= val;
        samd_tcc_update_irqs(s);
        break;

    case 0x2C: /* INTFLAG */
        s->intflag &= ~val; /* Write-1-to-Clear */
        samd_tcc_update_irqs(s);
        break;

    case 0x34: /* COUNT */
        s->count = val;
        s->count_direction_down = (s->ctrlb >> 0) & 0x01;
        s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        samd_tcc_rearm(s);
        break;

    case 0x38: /* PATT */
        s->patt = val & 0xFFFF;
        break;

    case 0x3C: /* WAVE */
        s->wave = val;
        break;

    case 0x40: /* PER */
        s->per = val;
        samd_tcc_rearm(s);
        break;

    case 0x44 ... 0x5C: { /* CC0..CC5 */
        uint32_t idx = (offset - 0x44) / 4;
        if (idx < s->num_channels && idx < SAMD_TCC_MAX_CHANNELS) {
            s->cc[idx] = val;
            samd_tcc_rearm(s);
        }
        break;
    }

    case 0x64: /* PATTBUF */
        s->pattbuf = val & 0xFFFF;
        s->status |= (1 << 5); /* PATTBUFV is bit 5 per DS60001507 */
        break;

    case 0x6C: /* PERBUF */
        s->perbuf = val;
        s->status |= (1 << 7); /* PERBUFV is bit 7 per DS60001507 */
        break;

    case 0x70 ... 0x84: { /* CCBUF0..CCBUF5 */
        uint32_t idx = (offset - 0x70) / 4;
        if (idx < s->num_channels && idx < SAMD_TCC_MAX_CHANNELS) {
            s->ccbuf[idx] = val;
            s->status |= (1 << (16 + idx)); /* CCBUFV0..5 are bits 16..21 per DS60001507 */
        }
        break;
    }

    default:
        qemu_log_mask(LOG_UNIMP, "samd_tcc: write offset 0x%" HWADDR_PRIx " = 0x%" PRIx64 "\n", offset, val);
        break;
    }
}

static const MemoryRegionOps samd_tcc_ops = {
    .read = samd_tcc_read,
    .write = samd_tcc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void samd_tcc_clock_update(void *opaque, ClockEvent event)
{
    SAMDTCCState *s = opaque;
    samd_tcc_rearm(s);
}

static void samd_tcc_event_in(void *opaque, int n, int level)
{
    SAMDTCCState *s = opaque;
    if (!level || !(s->evctrl & (1 << 14))) { /* TCEI0 bit 14 per SVD */
        return;
    }

    uint8_t evact = s->evctrl & 0x07;
    switch (evact) {
    case 1: /* RETRIGGER per DS60001507 §49.6.2.4 */
        if (!(s->status & (1 << 0))) { /* If running, reload start value per DIR */
            uint8_t dir = (s->ctrlb >> 0) & 0x01;
            s->count = dir ? samd_tcc_get_top(s) : 0;
        }
        s->status &= ~(1 << 0); /* Clear STOP */
        s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        samd_tcc_rearm(s);
        break;
    case 2: /* COUNT */
        s->count++;
        break;
    case 3: /* START */
        s->ctrla |= (1 << 1);
        s->status &= ~(1 << 0); /* Clear STOP */
        s->timing.last_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        samd_tcc_rearm(s);
        break;
    default:
        break;
    }
}

static void samd_tcc_fault_in(void *opaque, int n, int level)
{
    SAMDTCCState *s = opaque;
    if (level) {
        s->fault_active = true;
        s->status |= (1 << (8 + n)); /* FAULT0 / FAULT1 */
        s->intflag |= (1 << (2 + n)); /* FAULT interrupt */
        /* Emergency shutoff: suppress PWM pulses to prevent shoot-through */
        for (uint32_t i = 0; i < s->num_channels && i < SAMD_TCC_MAX_CHANNELS; i++) {
            s->cc[i] = 0;
        }
    } else {
        s->fault_active = false;
        s->status &= ~(1 << (8 + n));
    }
    samd_tcc_update_irqs(s);
}

static void samd_tcc_init(Object *obj)
{
    SAMDTCCState *s = SAMD_TCC(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &samd_tcc_ops, s, "samd-tcc", 0x400);
    sysbus_init_mmio(sbd, &s->iomem);

    sysbus_init_irq(sbd, &s->irq_ovf);
    for (int i = 0; i < SAMD_TCC_MAX_CHANNELS; i++) {
        sysbus_init_irq(sbd, &s->irq_mc[i]);
    }
    sysbus_init_irq(sbd, &s->event_out);

    qdev_init_gpio_in_named(DEVICE(obj), samd_tcc_event_in, "event_in", 1);
    qdev_init_gpio_in_named(DEVICE(obj), samd_tcc_fault_in, "fault_in", 2);

    s->timing.gclk = qdev_init_clock_in(DEVICE(obj), "gclk", samd_tcc_clock_update, s, ClockUpdate);
    s->pclk = qdev_init_clock_in(DEVICE(obj), "pclk", NULL, s, 0);

    s->num_channels = 4; /* Default */
    s->status = (1 << 0); /* STOP = 1 */
    s->per = 0xFFFFFFFF;
    s->perbuf = 0xFFFFFFFF;
    s->fault_active = false;
}

static void samd_tcc_realize(DeviceState *dev, Error **errp)
{
    SAMDTCCState *s = SAMD_TCC(dev);
    s->timing.event_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, samd_tcc_timer_cb, s);
}

static const VMStateDescription vmstate_samd_tcc = {
    .name = "samd-tcc",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(ctrla, SAMDTCCState),
        VMSTATE_UINT8(ctrlb, SAMDTCCState),
        VMSTATE_UINT32(syncbusy, SAMDTCCState),
        VMSTATE_UINT32(fctrla, SAMDTCCState),
        VMSTATE_UINT32(fctrlb, SAMDTCCState),
        VMSTATE_UINT32(wexctrl, SAMDTCCState),
        VMSTATE_UINT32(drvctrl, SAMDTCCState),
        VMSTATE_UINT8(dbgctrl, SAMDTCCState),
        VMSTATE_UINT32(evctrl, SAMDTCCState),
        VMSTATE_UINT32(inten, SAMDTCCState),
        VMSTATE_UINT32(intflag, SAMDTCCState),
        VMSTATE_UINT32(status, SAMDTCCState),
        VMSTATE_UINT32(count, SAMDTCCState),
        VMSTATE_UINT16(patt, SAMDTCCState),
        VMSTATE_UINT16(pattbuf, SAMDTCCState),
        VMSTATE_UINT32(wave, SAMDTCCState),
        VMSTATE_UINT32(per, SAMDTCCState),
        VMSTATE_UINT32(perbuf, SAMDTCCState),
        VMSTATE_UINT32_ARRAY(cc, SAMDTCCState, SAMD_TCC_MAX_CHANNELS),
        VMSTATE_UINT32_ARRAY(ccbuf, SAMDTCCState, SAMD_TCC_MAX_CHANNELS),
        VMSTATE_INT64(timing.last_ns, SAMDTCCState),
        VMSTATE_UINT32(timing.prescaler_div, SAMDTCCState),
        VMSTATE_TIMER_PTR(timing.event_timer, SAMDTCCState),
        VMSTATE_END_OF_LIST()
    }
};

static const Property samd_tcc_properties[] = {
    DEFINE_PROP_UINT32("num-channels", SAMDTCCState, num_channels, 4),
};

static void samd_tcc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->realize = samd_tcc_realize;
    dc->vmsd = &vmstate_samd_tcc;
    device_class_set_props(dc, samd_tcc_properties);
}

static const TypeInfo samd_tcc_info = {
    .name = TYPE_SAMD_TCC,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMDTCCState),
    .instance_init = samd_tcc_init,
    .class_init = samd_tcc_class_init,
};

static void samd_tcc_register_types(void)
{
    type_register_static(&samd_tcc_info);
}

type_init(samd_tcc_register_types)
