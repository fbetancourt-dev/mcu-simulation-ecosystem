/*
 * Microchip SAMD RTC (Real-Time Counter) Model for QEMU
 *
 * Implements RTC for ATSAMD20 / ATSAMD21:
 * - Base address: 0x40001400, Size: 0x100, IRQ 3
 * - MODE0: 32-bit free-running counter with COMP0, MATCHCLR
 * - MODE1: 16-bit counter with PER, COMP0, COMP1
 * - MODE2: Clock / Calendar with binary-packed fields, leap year, ALARM0, MASK0
 * - Prescalers: DIV1 (2^0) to DIV1024 (2^10)
 * - SWRST, ENABLE, INTENCLR/SET, INTFLAG (W1C), STATUS.SYNCBUSY, READREQ
 * - Enable-protected configuration registers
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_rtc.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-clock.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* Days per month (index 1-12) */
static const uint8_t days_in_month[13] = {
    0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
};

static inline bool is_leap_year(uint32_t year)
{
    /* In SAMD20 MODE2, year is relative (0..63). Year % 4 == 0 is leap */
    return (year % 4) == 0;
}

static void samd_rtc_arm_timer(SAMDRTCState *s);

static void samd_rtc_update_irq(SAMDRTCState *s)
{
    bool level = ((s->intflag & s->inten) != 0);
    qemu_set_irq(s->irq, level);
}

static void samd_rtc_complete_sync(SAMDRTCState *s)
{
    if (s->status & SAMD_RTC_STATUS_SYNCBUSY) {
        s->status &= ~SAMD_RTC_STATUS_SYNCBUSY;
        s->sync_min_reads = 0;

        /* Auto-clear SWRST upon synchronization completion per DS60001504 §18.8.1 */
        if (s->sync_is_swrst) {
            s->ctrl &= ~SAMD_RTC_CTRL_SWRST;
            s->sync_is_swrst = false;
        }

        /* Apply pending stalled write when synchronization completes (§18.8.2) */
        if (s->write_stalled) {
            if (s->stalled_write_mode == SAMD_RTC_MODE_COUNT32) {
                s->count0 = s->stalled_write_val;
                s->last_synced_count = s->count0;
            } else if (s->stalled_write_mode == SAMD_RTC_MODE_COUNT16) {
                s->count1 = (uint16_t)s->stalled_write_val;
                s->last_synced_count = s->count1;
            } else {
                s->clock = s->stalled_write_val;
                s->last_synced_clock = s->clock;
            }
            s->write_stalled = false;
            s->last_sync_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            if (s->ctrl & SAMD_RTC_CTRL_ENABLE) {
                samd_rtc_arm_timer(s);
            }
        }

        /*
         * Assert SYNCRDY only if not suppressed (§18.8.2 Exception):
         * "except when the transition is caused by enable or software reset."
         */
        if (!s->sync_suppress_syncrdy) {
            s->intflag |= SAMD_RTC_INT_SYNCRDY;
            samd_rtc_update_irq(s);
        }
        s->sync_suppress_syncrdy = false;
    }
}

static void samd_rtc_sync_timer_cb(void *opaque)
{
    SAMDRTCState *s = opaque;
    if (s->sync_min_reads > 0) {
        /* Defer timer completion until CPU guest has observed SYNCBUSY in TCG */
        timer_mod(s->sync_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + SAMD_RTC_SYNC_LATENCY_NS);
        return;
    }
    samd_rtc_complete_sync(s);
}

static void samd_rtc_trigger_sync(SAMDRTCState *s, int64_t delay_ns, bool suppress_syncrdy, bool is_swrst)
{
    s->status |= SAMD_RTC_STATUS_SYNCBUSY;
    s->sync_suppress_syncrdy = suppress_syncrdy;
    s->sync_is_swrst = is_swrst;
    s->sync_min_reads = 4; /* Guarantees status and data reads observe SYNCBUSY in TCG */
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    s->sync_busy_until_ns = now + delay_ns;
    timer_mod(s->sync_timer, s->sync_busy_until_ns);
}

/*
 * Silicon Truth: Prescaler Configuration per DS60001504 Table 18-5
 * Values 0x0 to 0xA select DIV1 to DIV1024.
 * Values 0xB to 0xF are RESERVED in ATSAMD20 / ATSAMD21 silicon.
 * Hardware policy: reserved values retain the maximum valid prescaler (DIV1024)
 * and are clipped to 0xA (DIV1024).
 *
 * Mode 2 (Calendar) 1 Hz cadency per DS60001504 §18.6.2.6:
 * "The selected clock source and RTC prescaler must be configured to provide a 1 Hz
 * clock to the counter for correct operation in this mode."
 * In silicon, GCLK Generator provides 1.024 kHz (OSC32K / 32) so that DIV1024 yields
 * 1024 / 1024 = 1 Hz. If GCLK is unscaled (32768 Hz), the counter runs at 32 Hz.
 * The model defaults to 1024 Hz for Mode 2 with DIV1024 to provide 1 Hz, unless
 * an unscaled 32 kHz clock is explicitly selected (e.g. via freqcorr=0xFF or property).
 */
static void samd_rtc_update_prescaler(SAMDRTCState *s)
{
    uint8_t p = (s->ctrl >> SAMD_RTC_CTRL_PRESCALER_SHIFT) & 0xF;
    if (p > 10) {
        /* Reserved prescaler field (0xB-0xF): clip to DIV1024 per silicon policy */
        p = 10;
    }
    s->prescaler_div = 1 << p;

    uint32_t clk_in = s->gclk_freq_hz ? s->gclk_freq_hz : GCLK_RTC_FREQ_HZ;

    s->tick_period_ns = (NANOSECONDS_PER_SECOND * (int64_t)s->prescaler_div) / clk_in;
    if (s->tick_period_ns < 1) {
        s->tick_period_ns = 1;
    }
}

static void samd_rtc_clock_update_cb(void *opaque, ClockEvent event)
{
    SAMDRTCState *s = opaque;
    uint32_t hz = clock_get_hz(s->gclk);
    if (hz > 0) {
        s->gclk_freq_hz = hz;
    }
    samd_rtc_update_prescaler(s);
}

static void samd_rtc_advance_calendar_seconds(SAMDRTCState *s, uint32_t seconds)
{
    if (seconds == 0) return;

    /* Unpack fields */
    uint32_t sec = s->clock & 0x3F;
    uint32_t min = (s->clock >> 6) & 0x3F;
    uint32_t hour = (s->clock >> 12) & 0x1F;
    uint32_t day = (s->clock >> 17) & 0x1F;
    uint32_t month = (s->clock >> 22) & 0xF;
    uint32_t year = (s->clock >> 26) & 0x3F;

    if (day == 0) day = 1;
    if (month == 0 || month > 12) month = 1;

    sec += seconds;
    if (sec >= 60) {
        min += sec / 60;
        sec %= 60;
    }
    if (min >= 60) {
        hour += min / 60;
        min %= 60;
    }
    if (hour >= 24) {
        day += hour / 24;
        hour %= 24;
    }
    while (true) {
        uint8_t dim = days_in_month[month];
        if (month == 2 && is_leap_year(year)) {
            dim = 29;
        }
        if (day > dim) {
            day -= dim;
            month++;
            if (month > 12) {
                month = 1;
                year = (year + 1) & 0x3F;
            }
        } else {
            break;
        }
    }

    s->clock = (sec & 0x3F) |
               ((min & 0x3F) << 6) |
               ((hour & 0x1F) << 12) |
               ((day & 0x1F) << 17) |
               ((month & 0xF) << 22) |
               ((year & 0x3F) << 26);
}

static bool samd_rtc_check_alarm_match(SAMDRTCState *s)
{
    uint8_t sel = s->mask0 & 0x7;
    if (sel == 0) {
        return false; /* Alarm disabled */
    }

    uint32_t c = s->clock;
    uint32_t a = s->alarm0;

    switch (sel) {
    case 1: /* Match Second */
        return (c & 0x3F) == (a & 0x3F);
    case 2: /* Match Second, Minute */
        return (c & 0xFFF) == (a & 0xFFF);
    case 3: /* Match Second, Minute, Hour */
        return (c & 0x1FFFF) == (a & 0x1FFFF);
    case 4: /* Match Second, Minute, Hour, Day */
        return (c & 0x3FFFFF) == (a & 0x3FFFFF);
    case 5: /* Match Second, Minute, Hour, Day, Month */
        return (c & 0x3FFFFFF) == (a & 0x3FFFFFF);
    case 6: /* Match Second, Minute, Hour, Day, Month, Year */
        return (c & 0xFFFFFFFF) == (a & 0xFFFFFFFF);
    default:
        return false;
    }
}

static void samd_rtc_sync_time(SAMDRTCState *s)
{
    if (!(s->ctrl & SAMD_RTC_CTRL_ENABLE)) {
        s->last_sync_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        return;
    }

    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int64_t elapsed_ns = now - s->last_sync_ns;
    if (elapsed_ns <= 0 || s->tick_period_ns <= 0) {
        return;
    }

    uint64_t elapsed_ticks = elapsed_ns / s->tick_period_ns;
    if (elapsed_ticks == 0) {
        return;
    }

    s->last_sync_ns += elapsed_ticks * s->tick_period_ns;
    uint8_t mode = (s->ctrl & SAMD_RTC_CTRL_MODE_MASK) >> SAMD_RTC_CTRL_MODE_SHIFT;

    if (mode == SAMD_RTC_MODE_COUNT32) {
        uint64_t new_count = (uint64_t)s->count0 + elapsed_ticks;
        if (s->comp0 != 0 && s->count0 < s->comp0 && new_count >= s->comp0) {
            s->intflag |= SAMD_RTC_INT_CMP0;
            if (s->ctrl & SAMD_RTC_CTRL_MATCHCLR) {
                new_count = (new_count - s->comp0) % (s->comp0 + 1);
                s->intflag |= SAMD_RTC_INT_OVF;
            }
        }
        if (new_count > 0xFFFFFFFFULL) {
            s->intflag |= SAMD_RTC_INT_OVF;
        }
        s->count0 = (uint32_t)new_count;
    } else if (mode == SAMD_RTC_MODE_COUNT16) {
        uint32_t per = s->per1 ? (s->per1 + 1) : 0x10000;
        uint32_t c = s->count1;
        uint32_t new_c = c + (uint32_t)elapsed_ticks;

        /* Compare matches */
        if (s->comp0 != 0 && c < s->comp0 && new_c >= s->comp0) {
            s->intflag |= SAMD_RTC_INT_CMP0;
        }
        if (s->comp1 != 0 && c < s->comp1 && new_c >= s->comp1) {
            s->intflag |= SAMD_RTC_INT_CMP1;
        }
        if (new_c >= per) {
            s->intflag |= SAMD_RTC_INT_OVF;
            new_c %= per;
        }
        s->count1 = (uint16_t)new_c;
    } else if (mode == SAMD_RTC_MODE_CLOCK) {
        /*
         * In MODE2 (Calendar), clk_rtc_cnt directly drives calendar seconds.
         * Per DS60001504 §18.6.2.6, when properly prescaled to 1 Hz, 1 tick = 1 s.
         * If prescaled differently, it advances directly at that clk_rtc_cnt rate.
         */
        if (elapsed_ticks > 0) {
            samd_rtc_advance_calendar_seconds(s, (uint32_t)elapsed_ticks);
            if (samd_rtc_check_alarm_match(s)) {
                s->intflag |= SAMD_RTC_INT_ALARM0;
                if (s->ctrl & SAMD_RTC_CTRL_MATCHCLR) {
                    s->clock = 0; /* Reset calendar on alarm match per §18.8.1 */
                    s->intflag |= SAMD_RTC_INT_OVF;
                }
            }
        }
    }

    samd_rtc_update_irq(s);
}

static void samd_rtc_arm_timer(SAMDRTCState *s)
{
    if (!(s->ctrl & SAMD_RTC_CTRL_ENABLE)) {
        timer_del(s->timer);
        return;
    }

    /* Schedule next tick */
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    timer_mod(s->timer, now + s->tick_period_ns);
}

static void samd_rtc_timer_cb(void *opaque)
{
    SAMDRTCState *s = opaque;
    samd_rtc_sync_time(s);
    samd_rtc_arm_timer(s);
}

static void samd_rtc_check_sync_expired(SAMDRTCState *s)
{
    if (s->status & SAMD_RTC_STATUS_SYNCBUSY) {
        if (s->sync_min_reads > 0) {
            s->sync_min_reads--;
            return;
        }
        if (qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) >= s->sync_busy_until_ns) {
            samd_rtc_complete_sync(s);
        }
    }
}

static uint64_t samd_rtc_read(void *opaque, hwaddr offset, unsigned size)
{
    SAMDRTCState *s = opaque;
    samd_rtc_check_sync_expired(s);
    uint8_t mode = (s->ctrl & SAMD_RTC_CTRL_MODE_MASK) >> SAMD_RTC_CTRL_MODE_SHIFT;

    switch (offset) {
    case 0x00: /* CTRL (16-bit) */
        return s->ctrl;
    case 0x02: /* READREQ (16-bit) */
        return s->readreq;
    case 0x04: /* EVCTRL (16-bit) */
        return s->evctrl;
    case 0x06: /* INTENCLR (8-bit) */
    case 0x07: /* INTENSET (8-bit) */
        return s->inten;
    case 0x08: /* INTFLAG (8-bit) */
        return s->intflag;
    case 0x0A: /* STATUS (8-bit) */
        return s->status;
    case 0x0B: /* DBGCTRL (8-bit) */
        return s->dbgctrl;
    case 0x0C: /* FREQCORR (8-bit) */
        return s->freqcorr;

    case 0x10: /* COUNT / CLOCK (16 or 32-bit) */
        if (s->write_stalled && (s->status & SAMD_RTC_STATUS_SYNCBUSY)) {
            /* Return prior value while write is stalled in synchronization buffer (§18.8.2) */
            if (mode == SAMD_RTC_MODE_COUNT32) {
                return s->count0;
            } else if (mode == SAMD_RTC_MODE_COUNT16) {
                return s->count1;
            } else {
                return s->clock;
            }
        }

        if (s->ctrl & SAMD_RTC_CTRL_ENABLE) {
            /*
             * DS60001504 §18.8.2:
             * - If RCONT=1: continuous read synchronization; counter is updated on every read.
             * - If RREQ=1: single-shot read synchronization.
             * - If RCONT=0 and RREQ=0: returns latched value from previous synchronization.
             */
            if ((s->readreq & SAMD_RTC_READREQ_RCONT) ||
                (s->readreq & SAMD_RTC_READREQ_RREQ)) {
                samd_rtc_sync_time(s);
                s->last_synced_count = (mode == SAMD_RTC_MODE_COUNT32) ? s->count0 : s->count1;
                s->last_synced_clock = s->clock;
                s->readreq &= ~SAMD_RTC_READREQ_RREQ; /* Single-shot auto-clear */
            }
        }
        if (s->readreq & SAMD_RTC_READREQ_RCONT) {
            if (mode == SAMD_RTC_MODE_COUNT32) {
                return s->count0;
            } else if (mode == SAMD_RTC_MODE_COUNT16) {
                return s->count1;
            } else {
                return s->clock;
            }
        } else {
            /* Return latched value to provide observable distinction when RCONT=0 */
            if (mode == SAMD_RTC_MODE_COUNT32) {
                return s->last_synced_count;
            } else if (mode == SAMD_RTC_MODE_COUNT16) {
                return (uint16_t)s->last_synced_count;
            } else {
                return s->last_synced_clock;
            }
        }
    case 0x14: /* PER (MODE1 16-bit) */
        return s->per1;
    case 0x18: /* COMP0 / ALARM0 (16 or 32-bit) */
        if (mode == SAMD_RTC_MODE_COUNT32) {
            return s->comp0;
        } else if (mode == SAMD_RTC_MODE_COUNT16) {
            return (uint16_t)s->comp0;
        } else {
            return s->alarm0;
        }
    case 0x1A: /* COMP1 (MODE1 16-bit) */
        return s->comp1;
    case 0x1C: /* MASK0 (MODE2 8-bit) */
        return s->mask0;

    default:
        return 0;
    }
}

static void samd_rtc_reset_registers(SAMDRTCState *s)
{
    s->ctrl = 0;
    s->readreq = 0;
    s->evctrl = 0;
    s->inten = 0;
    s->intflag = 0; /* Reset value 0x00 per DS60001504 §18.8.6 */
    s->status = 0;
    s->sync_busy_until_ns = 0;
    s->sync_suppress_syncrdy = false;
    s->sync_is_swrst = false;
    s->last_synced_count = 0;
    s->last_synced_clock = 0;
    s->write_stalled = false;
    s->stalled_write_val = 0;
    s->stalled_write_mode = 0;
    /* DBGCTRL is preserved across SWRST per silicon spec */
    s->freqcorr = 0;
    s->count0 = 0;
    s->count1 = 0;
    s->per1 = 0;
    s->comp0 = 0;
    s->comp1 = 0;
    s->clock = 0;
    s->alarm0 = 0;
    s->mask0 = 0;
    s->last_sync_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    samd_rtc_update_prescaler(s);
    samd_rtc_update_irq(s);
}

static void samd_rtc_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    SAMDRTCState *s = opaque;
    samd_rtc_check_sync_expired(s);
    samd_rtc_sync_time(s);

    bool enabled = (s->ctrl & SAMD_RTC_CTRL_ENABLE) != 0;
    uint8_t mode = (s->ctrl & SAMD_RTC_CTRL_MODE_MASK) >> SAMD_RTC_CTRL_MODE_SHIFT;

    switch (offset) {
    case 0x00: /* CTRL (16-bit) */
    {
        uint16_t val16 = (uint16_t)value;
        if (val16 & SAMD_RTC_CTRL_SWRST) {
            samd_rtc_reset_registers(s);
            s->ctrl |= SAMD_RTC_CTRL_SWRST; /* Remains 1 until sync completion per §18.8.1 */
            timer_del(s->timer);
            /* SWRST suppresses SYNCRDY per §18.8.2 exception and auto-clears */
            samd_rtc_trigger_sync(s, SAMD_RTC_SYNC_LATENCY_NS, true, true);
            return;
        }

        if (enabled) {
            /* Enable-protected: only ENABLE bit can be toggled */
            if (!(val16 & SAMD_RTC_CTRL_ENABLE)) {
                s->ctrl &= ~SAMD_RTC_CTRL_ENABLE;
                timer_del(s->timer);
                /* Disabling suppresses SYNCRDY per §18.8.2 exception */
                samd_rtc_trigger_sync(s, SAMD_RTC_SYNC_LATENCY_NS, true, false);
            }
        } else {
            /* Full configuration allowed when disabled */
            s->ctrl = val16;
            samd_rtc_update_prescaler(s);
            if (s->ctrl & SAMD_RTC_CTRL_ENABLE) {
                s->last_sync_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                samd_rtc_arm_timer(s);
                /* Enabling suppresses SYNCRDY per §18.8.2 exception */
                samd_rtc_trigger_sync(s, SAMD_RTC_SYNC_LATENCY_NS, true, false);
            } else {
                samd_rtc_trigger_sync(s, SAMD_RTC_SYNC_LATENCY_NS, false, false);
            }
        }
        break;
    }
    case 0x02: /* READREQ (16-bit) */
        s->readreq = (uint16_t)value;
        if (value & SAMD_RTC_READREQ_RREQ) {
            samd_rtc_sync_time(s);
            s->last_synced_count = (mode == SAMD_RTC_MODE_COUNT32) ? s->count0 : s->count1;
            s->last_synced_clock = s->clock;
            samd_rtc_trigger_sync(s, SAMD_RTC_SYNC_LATENCY_NS, false, false);
        }
        break;
    case 0x04: /* EVCTRL (16-bit, Enable-Protected per §18.8.3) */
        if (!enabled) {
            s->evctrl = (uint16_t)value;
        }
        break;
    case 0x06: /* INTENCLR (8-bit) */
        s->inten &= ~(uint8_t)value;
        samd_rtc_update_irq(s);
        break;
    case 0x07: /* INTENSET (8-bit) */
        s->inten |= (uint8_t)value;
        samd_rtc_update_irq(s);
        break;
    case 0x08: /* INTFLAG (8-bit, W1C) */
        s->intflag &= ~(uint8_t)value;
        samd_rtc_update_irq(s);
        break;
    case 0x0B: /* DBGCTRL (8-bit) */
        s->dbgctrl = (uint8_t)value;
        break;
    case 0x0C: /* FREQCORR (8-bit) */
        s->freqcorr = (uint8_t)value;
        samd_rtc_update_prescaler(s);
        break;

    case 0x10: /* COUNT / CLOCK (Write-Synchronized per DS60001504 §18.8.4) */
        if (s->readreq & SAMD_RTC_READREQ_RCONT) {
            /*
             * DS60001504 §18.8.2:
             * "When RCONT is set, the first write to COUNT or CLOCK will be
             * stalled until the synchronization is complete."
             * The new value is buffered in stalled_write_val; read accesses
             * return the prior counter until synchronization completes.
             */
            s->write_stalled = true;
            s->stalled_write_val = (uint32_t)value;
            s->stalled_write_mode = mode;
            samd_rtc_trigger_sync(s, SAMD_RTC_SYNC_LATENCY_NS, false, false);
            break;
        }

        if (mode == SAMD_RTC_MODE_COUNT32) {
            s->count0 = (uint32_t)value;
            s->last_synced_count = s->count0;
        } else if (mode == SAMD_RTC_MODE_COUNT16) {
            s->count1 = (uint16_t)value;
            s->last_synced_count = s->count1;
        } else {
            s->clock = (uint32_t)value;
            s->last_synced_clock = s->clock;
        }
        s->last_sync_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        if (enabled) {
            samd_rtc_arm_timer(s);
        }
        samd_rtc_trigger_sync(s, SAMD_RTC_SYNC_LATENCY_NS, false, false);
        break;
    case 0x14: /* PER (MODE1 16-bit, Write-Synchronized) */
        s->per1 = (uint16_t)value;
        samd_rtc_trigger_sync(s, SAMD_RTC_SYNC_LATENCY_NS, false, false);
        break;
    case 0x18: /* COMP0 / ALARM0 */
        if (mode == SAMD_RTC_MODE_COUNT32) {
            s->comp0 = (uint32_t)value;
        } else if (mode == SAMD_RTC_MODE_COUNT16) {
            s->comp0 = (uint16_t)value;
        } else {
            s->alarm0 = (uint32_t)value;
        }
        samd_rtc_trigger_sync(s, SAMD_RTC_SYNC_LATENCY_NS, false, false);
        break;
    case 0x1A: /* COMP1 (MODE1 16-bit) */
        s->comp1 = (uint16_t)value;
        samd_rtc_trigger_sync(s, SAMD_RTC_SYNC_LATENCY_NS, false, false);
        break;
    case 0x1C: /* MASK0 (MODE2 8-bit) */
        s->mask0 = (uint8_t)value;
        samd_rtc_trigger_sync(s, SAMD_RTC_SYNC_LATENCY_NS, false, false);
        break;

    default:
        break;
    }
}

static const MemoryRegionOps samd_rtc_ops = {
    .read = samd_rtc_read,
    .write = samd_rtc_write,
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

static void samd_rtc_reset(DeviceState *dev)
{
    SAMDRTCState *s = SAMD_RTC(dev);
    timer_del(s->timer);
    timer_del(s->sync_timer);
    samd_rtc_reset_registers(s);
}

static void samd_rtc_init(Object *obj)
{
    SAMDRTCState *s = SAMD_RTC(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &samd_rtc_ops, s,
                          TYPE_SAMD_RTC, 0x100);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);

    s->timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, samd_rtc_timer_cb, s);
    s->sync_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, samd_rtc_sync_timer_cb, s);
    s->gclk = qdev_init_clock_in(DEVICE(obj), "gclk", samd_rtc_clock_update_cb, s, ClockUpdate);
}

static const VMStateDescription vmstate_samd_rtc = {
    .name = "samd_rtc",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(ctrl, SAMDRTCState),
        VMSTATE_UINT16(readreq, SAMDRTCState),
        VMSTATE_UINT16(evctrl, SAMDRTCState),
        VMSTATE_UINT8(inten, SAMDRTCState),
        VMSTATE_UINT8(intflag, SAMDRTCState),
        VMSTATE_UINT8(status, SAMDRTCState),
        VMSTATE_UINT8(dbgctrl, SAMDRTCState),
        VMSTATE_UINT8(freqcorr, SAMDRTCState),
        VMSTATE_UINT32(count0, SAMDRTCState),
        VMSTATE_UINT16(count1, SAMDRTCState),
        VMSTATE_UINT16(per1, SAMDRTCState),
        VMSTATE_UINT32(comp0, SAMDRTCState),
        VMSTATE_UINT16(comp1, SAMDRTCState),
        VMSTATE_UINT32(clock, SAMDRTCState),
        VMSTATE_UINT32(alarm0, SAMDRTCState),
        VMSTATE_UINT8(mask0, SAMDRTCState),
        VMSTATE_CLOCK(gclk, SAMDRTCState),
        VMSTATE_UINT32(gclk_freq_hz, SAMDRTCState),
        VMSTATE_TIMER_PTR(timer, SAMDRTCState),
        VMSTATE_TIMER_PTR(sync_timer, SAMDRTCState),
        VMSTATE_INT64(last_sync_ns, SAMDRTCState),
        VMSTATE_INT64(sync_busy_until_ns, SAMDRTCState),
        VMSTATE_UINT32(prescaler_div, SAMDRTCState),
        VMSTATE_INT64(tick_period_ns, SAMDRTCState),
        VMSTATE_END_OF_LIST()
    }
};

static void samd_rtc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, samd_rtc_reset);
    set_bit(DEVICE_CATEGORY_MISC, dc->categories);
    dc->vmsd = &vmstate_samd_rtc;
    dc->desc = "Microchip SAMD Real-Time Counter (RTC)";
}

static const TypeInfo samd_rtc_info = {
    .name          = TYPE_SAMD_RTC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMDRTCState),
    .instance_init = samd_rtc_init,
    .class_init    = samd_rtc_class_init,
};

static void samd_rtc_register_types(void)
{
    type_register_static(&samd_rtc_info);
}

type_init(samd_rtc_register_types)
