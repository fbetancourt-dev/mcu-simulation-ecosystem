/*
 * Microchip SAMD Watchdog Timer (WDT) Model for QEMU
 *
 * Implements WDT for ATSAMD20 / ATSAMD21:
 * - Base address: 0x40001000, Size: 0x10, IRQ 2
 * - Enable-protected registers: CONFIG, EWCTRL, CTRL.WEN (per DS60001504 sec 17.8)
 * - ALWAYSON bit lock: Once set, ALWAYSON and ENABLE cannot be cleared
 * - Window mode (WEN=1): Early refresh before WINDOW threshold triggers immediate system reset
 * - Normal mode (WEN=0): Valid refresh with key 0xA5 recharges timeout
 * - Invalid CLEAR key (!= 0xA5) triggers immediate system reset
 * - Early Warning (EW) interrupt triggered at EWOFFSET clock cycles
 * - Discriminating 8/16/32-bit MMIO access decoding
 * - Atomic INTENSET/INTENCLR and W1C INTFLAG semantics
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_wdt.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "system/runstate.h"

#define WDT_CTRL     0x00
#define WDT_CONFIG   0x01
#define WDT_EWCTRL   0x02
#define WDT_INTENCLR 0x04
#define WDT_INTENSET 0x05
#define WDT_INTFLAG  0x06
#define WDT_STATUS   0x07
#define WDT_CLEAR    0x08

#define WDT_CLEAR_KEY 0xA5

static int64_t wdt_cycles_to_ns(uint8_t code)
{
    if (code > 0x0B) {
        code = 0x0B;
    }
    uint64_t cycles = 1ULL << (code + 3); /* 0: 8, 1: 16, ..., 11: 16384 */
    /* 1.024 kHz base: 1 cycle = ~976562.5 ns */
    return (int64_t)((cycles * 1000000000ULL) / 1024ULL);
}

static void samd_wdt_update_irq(SAMDWDTState *s)
{
    bool level = (s->intflag & s->inten & 0x01) != 0;
    qemu_set_irq(s->irq, level ? 1 : 0);
}

static void samd_wdt_arm_timer(SAMDWDTState *s)
{
    if (!(s->ctrl & SAMD_WDT_CTRL_ENABLE)) {
        timer_del(s->timer);
        return;
    }

    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    s->last_refresh_ns = now;

    uint8_t per = s->config & 0x0F;
    uint8_t win = (s->config >> 4) & 0x0F;
    uint8_t ewoff = s->ewctrl & 0x0F;

    s->timeout_period_ns = wdt_cycles_to_ns(per);
    s->window_period_ns = wdt_cycles_to_ns(win);

    if (s->ctrl & SAMD_WDT_CTRL_WEN) {
        /*
         * Silicon Truth (OBJ-1 / DeepSeek & Claude):
         * In Window Mode, the counter counts WINDOW (closed window) and then
         * PER (open window). The total timeout period is WINDOW + PER.
         * The Early Warning interrupt is generated at the start of the open window
         * (i.e. at elapsed == window_period_ns).
         */
        s->total_timeout_period_ns = s->window_period_ns + s->timeout_period_ns;
        s->early_warning_period_ns = s->window_period_ns;
    } else {
        /* Normal Mode: timeout period is PER, Early Warning is EWOFFSET */
        s->total_timeout_period_ns = s->timeout_period_ns;
        s->early_warning_period_ns = wdt_cycles_to_ns(ewoff);
    }

    s->ew_triggered = false;

    /*
     * Silicon Truth (OBJ-3):
     * INTFLAG.EW is latched when the counter reaches early_warning_period_ns
     * regardless of whether INTEN is active (INTEN only masks the physical IRQ line).
     * Therefore, timer must ALWAYS schedule early warning first if EW occurs before timeout!
     */
    int64_t next_event = now + s->total_timeout_period_ns;
    if (s->early_warning_period_ns < s->total_timeout_period_ns) {
        next_event = now + s->early_warning_period_ns;
    }

    timer_mod(s->timer, next_event);
}

static void samd_wdt_timer_expired(void *opaque)
{
    SAMDWDTState *s = opaque;

    if (!(s->ctrl & SAMD_WDT_CTRL_ENABLE)) {
        return;
    }

    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int64_t elapsed = now - s->last_refresh_ns;

    /* Check Early Warning threshold (always latches INTFLAG.EW, INTEN masks IRQ) */
    if (!s->ew_triggered && elapsed >= s->early_warning_period_ns) {
        s->ew_triggered = true;
        s->intflag |= 0x01;
        samd_wdt_update_irq(s);

        /* Schedule final timeout event */
        int64_t timeout_time = s->last_refresh_ns + s->total_timeout_period_ns;
        if (timeout_time > now) {
            timer_mod(s->timer, timeout_time);
            return;
        }
    }

    /* Watchdog Timeout Expiration -> System Reset */
    if (elapsed >= s->total_timeout_period_ns) {
        s->reset_triggered = true;
        qemu_log_mask(LOG_GUEST_ERROR, "SAMD WDT: Watchdog timeout expired! Resetting guest...\n");
        qemu_system_reset_request(SHUTDOWN_CAUSE_GUEST_RESET);
    }
}

static uint64_t samd_wdt_read(void *opaque, hwaddr offset, unsigned size)
{
    SAMDWDTState *s = opaque;
    uint32_t val = 0;

    for (unsigned b = 0; b < size; b++) {
        hwaddr addr = offset + b;
        uint8_t bval = 0;
        switch (addr) {
        case WDT_CTRL:
            bval = s->ctrl;
            break;
        case WDT_CONFIG:
            bval = s->config;
            break;
        case WDT_EWCTRL:
            bval = s->ewctrl;
            break;
        case WDT_INTENCLR:
        case WDT_INTENSET:
            bval = s->inten;
            break;
        case WDT_INTFLAG:
            bval = s->intflag;
            break;
        case WDT_STATUS:
            bval = s->is_v2 ? 0 : s->status;
            break;
        case 0x08:
        case 0x09:
        case 0x0A:
        case 0x0B:
            bval = s->is_v2 ? ((s->syncbusy >> ((addr - 0x08) * 8)) & 0xFF) : 0;
            break;
        case 0x0C:
            bval = 0;
            break;
        default:
            bval = 0;
            break;
        }
        val |= ((uint32_t)bval) << (b * 8);
    }

    return val;
}

static void samd_wdt_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    SAMDWDTState *s = opaque;
    uint32_t val = (uint32_t)value;

    for (unsigned b = 0; b < size; b++) {
        hwaddr addr = offset + b;
        uint8_t bval = (val >> (b * 8)) & 0xFF;

        /* Re-evaluate protection flags per-byte for multibyte writes (OBJ-7) */
        bool enabled = (s->ctrl & SAMD_WDT_CTRL_ENABLE) != 0;
        bool always_on = (s->ctrl & SAMD_WDT_CTRL_ALWAYSON) != 0;

        switch (addr) {
        case WDT_CTRL:
            if (always_on) {
                /* When ALWAYSON is 1, ALWAYSON and ENABLE cannot be modified */
                break;
            }
            if (bval & SAMD_WDT_CTRL_ALWAYSON) {
                bool prev_enabled = (s->ctrl & SAMD_WDT_CTRL_ENABLE) != 0;
                s->ctrl |= SAMD_WDT_CTRL_ALWAYSON | SAMD_WDT_CTRL_ENABLE;
                if (!prev_enabled) {
                    samd_wdt_arm_timer(s);
                }
            } else {
                bool prev_enabled = (s->ctrl & SAMD_WDT_CTRL_ENABLE) != 0;
                bool new_enabled = (bval & SAMD_WDT_CTRL_ENABLE) != 0;

                /* WEN is enable-protected: can only change when ENABLE=0 */
                if (prev_enabled) {
                    /* Only modify ENABLE bit, preserve WEN */
                    s->ctrl = (s->ctrl & SAMD_WDT_CTRL_WEN) | (bval & SAMD_WDT_CTRL_ENABLE);
                } else {
                    s->ctrl = bval & (SAMD_WDT_CTRL_ENABLE | SAMD_WDT_CTRL_WEN);
                }

                /*
                 * Silicon Truth (OBJ-2):
                 * Arm timer ONLY on transition from ENABLE 0 -> 1.
                 * Writing CTRL with ENABLE=1 when already enabled does NOT refresh or recharge.
                 */
                if (!prev_enabled && new_enabled) {
                    samd_wdt_arm_timer(s);
                } else if (prev_enabled && !new_enabled) {
                    timer_del(s->timer);
                }
            }
            break;

        case WDT_CONFIG:
            /* Enable-Protected: only writable when ENABLE == 0 and ALWAYSON == 0 */
            if (!enabled && !always_on) {
                s->config = bval;
            }
            break;

        case WDT_EWCTRL:
            /* Enable-Protected: only writable when ENABLE == 0 and ALWAYSON == 0 */
            if (!enabled && !always_on) {
                s->ewctrl = bval & 0x0F;
            }
            break;

        case WDT_INTENCLR:
            s->inten &= ~(bval & 0x01);
            samd_wdt_update_irq(s);
            break;

        case WDT_INTENSET:
            s->inten |= (bval & 0x01);
            samd_wdt_update_irq(s);
            break;

        case WDT_INTFLAG:
            /* W1C: writing 1 clears EW flag */
            s->intflag &= ~(bval & 0x01);
            samd_wdt_update_irq(s);
            break;

        case WDT_STATUS:
            /* Read-only register */
            break;

        case WDT_CLEAR: /* 0x08 */
        case 0x0C:
            /*
             * In v1 (SAMD20), CLEAR is at offset 0x08.
             * In v2 (SAMD51), CLEAR is at offset 0x0C, and 0x08 is SYNCBUSY (RO).
             */
            if ((s->is_v2 && addr != 0x0C) || (!s->is_v2 && addr != WDT_CLEAR)) {
                break;
            }

            /*
             * Silicon Truth (O8):
             * CLEAR is strictly an 8-bit register. Wide accesses (size > 1, e.g. 16 or 32-bit)
             * touching CLEAR are unsupported by SAMD silicon specification and are ignored
             * without triggering spurious resets or affecting counter state.
             */
            if (size > 1) {
                break;
            }

            if (bval != WDT_CLEAR_KEY) {
                /* Invalid key written -> Immediate System Reset */
                qemu_log_mask(LOG_GUEST_ERROR, "SAMD WDT: Invalid CLEAR key (0x%02X != 0xA5)! Resetting...\n", bval);
                s->reset_triggered = true;
                qemu_system_reset_request(SHUTDOWN_CAUSE_GUEST_RESET);
                return;
            }

            if (s->ctrl & SAMD_WDT_CTRL_ENABLE) {
                int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                int64_t elapsed = now - s->last_refresh_ns;

                if (s->ctrl & SAMD_WDT_CTRL_WEN) {
                    /* Window Mode: Early refresh before WINDOW threshold -> Immediate Reset! */
                    if (elapsed < s->window_period_ns) {
                        qemu_log_mask(LOG_GUEST_ERROR, "SAMD WDT: Window violation! Refresh before window opened! Resetting...\n");
                        s->reset_triggered = true;
                        qemu_system_reset_request(SHUTDOWN_CAUSE_GUEST_RESET);
                        return;
                    }
                }

                /* Valid refresh */
                samd_wdt_arm_timer(s);
            }
            break;

        default:
            break;
        }
    }
}

static const MemoryRegionOps samd_wdt_ops = {
    .read = samd_wdt_read,
    .write = samd_wdt_write,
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

static void samd_wdt_reset(DeviceState *dev)
{
    SAMDWDTState *s = SAMD_WDT(dev);

    timer_del(s->timer);
    s->ctrl = 0x00;
    s->config = 0xBB;
    s->ewctrl = 0x0B;
    s->inten = 0x00;
    s->intflag = 0x00;
    s->status = 0x00;
    s->last_refresh_ns = 0;
    s->ew_triggered = false;
    s->reset_triggered = false;
    samd_wdt_update_irq(s);
}

static void samd_wdt_init(Object *obj)
{
    SAMDWDTState *s = SAMD_WDT(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &samd_wdt_ops, s,
                          TYPE_SAMD_WDT, 0x10);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);

    s->timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, samd_wdt_timer_expired, s);
}

static int samd_wdt_post_load(void *opaque, int version_id)
{
    SAMDWDTState *s = opaque;

    if (s->ctrl & SAMD_WDT_CTRL_ENABLE) {
        uint8_t per = s->config & 0x0F;
        uint8_t win = (s->config >> 4) & 0x0F;
        uint8_t ewoff = s->ewctrl & 0x0F;

        s->timeout_period_ns = wdt_cycles_to_ns(per);
        s->window_period_ns = wdt_cycles_to_ns(win);

        if (s->ctrl & SAMD_WDT_CTRL_WEN) {
            s->total_timeout_period_ns = s->window_period_ns + s->timeout_period_ns;
            s->early_warning_period_ns = s->window_period_ns;
        } else {
            s->total_timeout_period_ns = s->timeout_period_ns;
            s->early_warning_period_ns = wdt_cycles_to_ns(ewoff);
        }
    }
    return 0;
}

static const VMStateDescription vmstate_samd_wdt = {
    .name = "samd_wdt",
    .version_id = 1,
    .minimum_version_id = 1,
    .post_load = samd_wdt_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(is_v2, SAMDWDTState),
        VMSTATE_UINT8(ctrl, SAMDWDTState),
        VMSTATE_UINT8(config, SAMDWDTState),
        VMSTATE_UINT8(ewctrl, SAMDWDTState),
        VMSTATE_UINT8(inten, SAMDWDTState),
        VMSTATE_UINT8(intflag, SAMDWDTState),
        VMSTATE_UINT8(status, SAMDWDTState),
        VMSTATE_UINT32(syncbusy, SAMDWDTState),
        VMSTATE_INT64(last_refresh_ns, SAMDWDTState),
        VMSTATE_BOOL(ew_triggered, SAMDWDTState),
        VMSTATE_BOOL(reset_triggered, SAMDWDTState),
        VMSTATE_TIMER_PTR(timer, SAMDWDTState),
        VMSTATE_END_OF_LIST()
    }
};

static const Property samd_wdt_properties[] = {
    DEFINE_PROP_BOOL("is-v2", SAMDWDTState, is_v2, false),
};

static void samd_wdt_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, samd_wdt_reset);
    device_class_set_props(dc, samd_wdt_properties);
    set_bit(DEVICE_CATEGORY_MISC, dc->categories);
    dc->vmsd = &vmstate_samd_wdt;
}

static const TypeInfo samd_wdt_info = {
    .name          = TYPE_SAMD_WDT,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMDWDTState),
    .instance_init = samd_wdt_init,
    .class_init    = samd_wdt_class_init,
};

static void samd_wdt_register_types(void)
{
    type_register_static(&samd_wdt_info);
}

type_init(samd_wdt_register_types)
