/*
 * NXP Kinetis FlexTimer Module (FTM) Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/kinetis_ftm.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

#define FTM_SC        0x00
#define FTM_CNT       0x04
#define FTM_MOD       0x08
#define FTM_CNTIN     0x4C
#define FTM_STATUS    0x50
#define FTM_MODE      0x54
#define FTM_SYNC      0x58
#define FTM_OUTINIT   0x5C
#define FTM_OUTMASK   0x60
#define FTM_COMBINE   0x64
#define FTM_DEADTIME  0x68
#define FTM_EXTTRIG   0x6C
#define FTM_POL       0x70
#define FTM_FMS       0x74
#define FTM_FILTER    0x78
#define FTM_FLTCTRL   0x7C
#define FTM_CONF      0x84
#define FTM_PWMLOAD   0x98

#define SC_CLKS_MASK  (0x3 << 3)
#define SC_TOIE       (1U << 6)
#define SC_TOF        (1U << 7)

static void kinetis_ftm_timer_cb(void *opaque)
{
    KinetisFtmState *s = opaque;

    /* Advance counter */
    if (s->sc & SC_CLKS_MASK) {
        s->cnt++;
        if (s->mod > 0 && s->cnt >= s->mod) {
            s->cnt = s->cntin;
            s->sc |= SC_TOF;
            if (s->sc & SC_TOIE) {
                qemu_set_irq(s->irq, 1);
            }
        }

        /* Periodic PWM duty cycle telemetry for Channel 0 */
        if (s->mod > 0 && s->channels[0].cv > 0) {
            uint32_t duty = (s->channels[0].cv * 100ULL) / s->mod;
            if (duty > 100) {
                duty = 100;
            }
            if (duty != s->last_reported_duty) {
                s->last_reported_duty = duty;
                printf("\n>>> [QEMU FTM0] Channel 0 PWM Duty Cycle -> %u%% (CV=%u, MOD=%u)\n",
                       duty, s->channels[0].cv, s->mod);
                fflush(stdout);
            }
        }

        /* Reschedule every 1ms for emulation */
        timer_mod(s->timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + 1000000ULL);
    }
}

static uint64_t kinetis_ftm_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisFtmState *s = opaque;
    uint32_t val = 0;

    if (offset >= 0x0C && offset < 0x4C) {
        int ch = (offset - 0x0C) / 8;
        int reg = ((offset - 0x0C) % 8) / 4;
        if (ch < KINETIS_FTM_MAX_CHANNELS) {
            return reg == 0 ? s->channels[ch].csc : s->channels[ch].cv;
        }
    }

    switch (offset) {
    case FTM_SC:
        val = s->sc;
        break;
    case FTM_CNT:
        val = s->cnt;
        break;
    case FTM_MOD:
        val = s->mod;
        break;
    case FTM_CNTIN:
        val = s->cntin;
        break;
    case FTM_STATUS:
        val = s->status;
        break;
    case FTM_MODE:
        val = s->mode;
        break;
    case FTM_SYNC:
        val = s->sync;
        break;
    case FTM_OUTINIT:
        val = s->outinit;
        break;
    case FTM_OUTMASK:
        val = s->outmask;
        break;
    case FTM_CONF:
        val = s->conf;
        break;
    default:
        break;
    }
    return val;
}

static void kinetis_ftm_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisFtmState *s = opaque;
    uint32_t val32 = value;

    if (offset >= 0x0C && offset < 0x4C) {
        int ch = (offset - 0x0C) / 8;
        int reg = ((offset - 0x0C) % 8) / 4;
        if (ch < KINETIS_FTM_MAX_CHANNELS) {
            if (reg == 0) {
                s->channels[ch].csc = val32;
            } else {
                s->channels[ch].cv = val32;
            }
        }
        return;
    }

    switch (offset) {
    case FTM_SC:
        /* Writing 0 to TOF clears it */
        if (!(val32 & SC_TOF)) {
            s->sc &= ~SC_TOF;
            qemu_set_irq(s->irq, 0);
        }
        s->sc = (s->sc & SC_TOF) | (val32 & ~SC_TOF);
        if (s->sc & SC_CLKS_MASK) {
            timer_mod(s->timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + 1000000ULL);
        } else {
            timer_del(s->timer);
        }
        break;
    case FTM_CNT:
        /* Any write to CNT resets it to CNTIN */
        s->cnt = s->cntin;
        break;
    case FTM_MOD:
        s->mod = val32;
        break;
    case FTM_CNTIN:
        s->cntin = val32;
        break;
    case FTM_STATUS:
        s->status = val32;
        break;
    case FTM_MODE:
        s->mode = val32;
        break;
    case FTM_SYNC:
        s->sync = val32;
        break;
    case FTM_OUTINIT:
        s->outinit = val32;
        break;
    case FTM_OUTMASK:
        s->outmask = val32;
        break;
    case FTM_CONF:
        s->conf = val32;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_ftm_ops = {
    .read = kinetis_ftm_read,
    .write = kinetis_ftm_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void kinetis_ftm_init(Object *obj)
{
    KinetisFtmState *s = KINETIS_FTM(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &kinetis_ftm_ops, s,
                          "kinetis.ftm", 0x1000);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);

    s->timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, kinetis_ftm_timer_cb, s);
    s->last_reported_duty = 0xFFFFFFFF;
}

static void kinetis_ftm_reset(DeviceState *dev)
{
    KinetisFtmState *s = KINETIS_FTM(dev);
    timer_del(s->timer);
    s->sc = 0;
    s->cnt = 0;
    s->mod = 0;
    s->cntin = 0;
    s->status = 0;
    s->mode = 0;
    s->sync = 0;
    s->outinit = 0;
    s->outmask = 0;
    s->conf = 0;
    s->last_reported_duty = 0xFFFFFFFF;
    memset(s->channels, 0, sizeof(s->channels));
}

static void kinetis_ftm_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, kinetis_ftm_reset);
}

static const TypeInfo kinetis_ftm_info = {
    .name          = TYPE_KINETIS_FTM,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisFtmState),
    .instance_init = kinetis_ftm_init,
    .class_init    = kinetis_ftm_class_init,
};

static void kinetis_ftm_register_types(void)
{
    type_register_static(&kinetis_ftm_info);
}

type_init(kinetis_ftm_register_types)
