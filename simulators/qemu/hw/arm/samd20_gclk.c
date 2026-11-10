/*
 * Microchip SAMD20 Generic Clock Controller (GCLK v1) Model
 *
 * Implements:
 * - Indirect ID-indexed addressing for CLKCTRL, GENCTRL, GENDIV
 * - STATUS.SYNCBUSY handshake
 * - Byte, half-word and word access support
 * - Dynamic clock output propagation via Clock* API
 * - VMStateDescription migration serialization
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_gclk.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static void samd20_gclk_update_channels(SAMD20GCLKState *s, uint8_t gen_id)
{
    /* Determine generator source clock */
    uint8_t src = (s->genctrl[gen_id] >> 8) & 0x1F;
    uint32_t in_hz;

    if (src == 3 || src == 4 || src == 5) {
        /* OSCULP32K / OSC32K / XOSC32K (32.768 kHz) per DS60001504 §14.8.3 */
        in_hz = 32768;
    } else if (src == 6) {
        /* OSC8M (8 MHz) */
        in_hz = 8000000;
    } else {
        /* DFLL48M or default from gen_in (e.g. 48 MHz) */
        in_hz = clock_get_hz(s->gen_in);
        if (!in_hz) {
            in_hz = 48000000;
        }
    }

    uint32_t raw_div = (s->gendiv[gen_id] >> 8) & 0xFFFF;
    bool divsel = (s->genctrl[gen_id] & (1 << 20)) != 0;
    uint32_t div;

    if (divsel) {
        /*
         * DS60001504 §14.8.4 (GENCTRL.DIVSEL):
         * "1: The generator clock frequency equals the clock source frequency
         *  divided by 2^(GENDIV.DIV + 1)."
         */
        uint32_t exp = (raw_div < 31) ? (raw_div + 1) : 31;
        div = 1U << exp;
    } else {
        /*
         * "0: The generator clock frequency equals the clock source frequency
         *  divided by GENDIV.DIV. If GENDIV.DIV is 0, the clock is undivided."
         */
        div = (raw_div > 0) ? raw_div : 1;
    }

    uint32_t gen_hz = in_hz / div;
    bool gen_en = (s->genctrl[gen_id] & (1 << 16)) != 0;

    for (int ch = 0; ch < SAMD20_GCLK_CH_SLOTS; ch++) {
        uint16_t clkctrl = s->clkctrl[ch];
        uint8_t assigned_gen = (clkctrl >> 8) & 0x0F;
        bool clk_en = (clkctrl & (1 << 14)) != 0;

        if (assigned_gen == gen_id && s->channel_out[ch]) {
            if (gen_en && clk_en) {
                clock_update_hz(s->channel_out[ch], gen_hz);
            } else {
                clock_update(s->channel_out[ch], 0);
            }
        }
    }
}

static uint64_t samd20_gclk_read(void *opaque, hwaddr addr, unsigned size)
{
    SAMD20GCLKState *s = opaque;
    uint32_t val = 0;

    switch (addr) {
    case 0x00: /* CTRL */
        val = s->ctrl;
        /*
         * DS60001504 §14.8.1: CTRL.SWRST reads as 1 while reset synchronization
         * is ongoing, then hardware clears it when reset completes. In simulated
         * virtual time, clear SWRST bit upon readback.
         */
        s->ctrl &= ~0x01;
        break;
    case 0x01: /* STATUS */
        val = s->status;
        /* STATUS.SYNCBUSY clears upon readback in normal simulated operation */
        s->status &= ~(1 << 7);
        break;
    case 0x02: /* CLKCTRL (16-bit) */
        val = (s->clkctrl[s->clkctrl_id] & ~0x3F) | (s->clkctrl_id & 0x3F);
        break;
    case 0x04: /* GENCTRL (32-bit) */
        val = (s->genctrl[s->genctrl_id] & ~0x0F) | (s->genctrl_id & 0x0F);
        break;
    case 0x08: /* GENDIV (32-bit) */
        val = (s->gendiv[s->gendiv_id] & ~0x0F) | (s->gendiv_id & 0x0F);
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "samd20-gclk: unhandled read at 0x%" HWADDR_PRIx "\n", addr);
        break;
    }

    return val;
}

static void samd20_gclk_write(void *opaque, hwaddr addr, uint64_t val, unsigned size)
{
    SAMD20GCLKState *s = opaque;

    switch (addr) {
    case 0x00: /* CTRL */
        if (val & 0x01) { /* SWRST */
            s->ctrl = 0x01; /* Reads as 1 during sync handshake */
            s->status |= (1 << 7); /* SYNCBUSY pulse */
            /*
             * Silicon Truth (DS60001504 §15.6.3.4):
             * "The software reset (CTRL.SWRST) cannot unlock the registers.
             *  WRTLOCK can only be unlocked by a Power Reset."
             * Channels with wrtlock_mask active are preserved across SWRST.
             */
            for (int i = 0; i < SAMD20_GCLK_CH_SLOTS; i++) {
                if (!(s->wrtlock_mask & (1U << i))) {
                    s->clkctrl[i] = 0;
                }
            }
            memset(s->genctrl, 0, sizeof(s->genctrl));
            memset(s->gendiv, 0, sizeof(s->gendiv));
            s->clkctrl_id = 0;
            s->genctrl_id = 0;
            s->gendiv_id = 0;
            s->lockout_violation = false;
            for (int i = 0; i < SAMD20_GCLK_GEN_SLOTS; i++) {
                samd20_gclk_update_channels(s, i);
            }
        } else {
            s->ctrl = val & 0xFF;
        }
        break;

    case 0x01: /* STATUS is read-only */
        break;

    case 0x02: /* CLKCTRL */
        if (size == 1) {
            /* 8-bit write to offset 0x02 latches ID */
            s->clkctrl_id = val & 0x1F;
        } else {
            uint8_t id = val & 0x1F;
            s->clkctrl_id = id;
            if (id < SAMD20_GCLK_CH_SLOTS) {
                if (s->wrtlock_mask & (1U << id)) {
                    /*
                     * Silicon Truth (DS60001504 §14.8.3):
                     * "WRTLOCK: Writing a '1' to this bit locks the generic clock selected
                     *  by the ID bitfield. It cannot be unlocked until a Power Reset or
                     *  Software Reset (CTRL.SWRST) occurs."
                     */
                    s->lockout_violation = true;
                    return;
                }
                s->clkctrl[id] = (uint16_t)val;
                if (val & (1 << 15)) {
                    s->wrtlock_mask |= (1U << id);
                }
                uint8_t gen = (val >> 8) & 0x0F;
                if (gen < SAMD20_GCLK_GEN_SLOTS) {
                    samd20_gclk_update_channels(s, gen);
                }
            }
        }
        break;

    case 0x03: /* CLKCTRL upper byte */
        if (s->clkctrl_id < SAMD20_GCLK_CH_SLOTS) {
            uint8_t id = s->clkctrl_id;
            if (s->wrtlock_mask & (1U << id)) {
                s->lockout_violation = true;
                return;
            }
            s->clkctrl[id] = (s->clkctrl[id] & 0x00FF) | ((val & 0xFF) << 8);
            if (val & 0x80) {
                s->wrtlock_mask |= (1U << id);
            }
            uint8_t gen = (s->clkctrl[id] >> 8) & 0x0F;
            if (gen < SAMD20_GCLK_GEN_SLOTS) {
                samd20_gclk_update_channels(s, gen);
            }
        }
        break;

    case 0x04: /* GENCTRL */
        {
            uint8_t id = val & 0x0F;
            s->genctrl_id = id;
            if (id < SAMD20_GCLK_GEN_SLOTS) {
                s->genctrl[id] = (uint32_t)val;
                s->status |= (1 << 7); /* SYNCBUSY pulse */
                samd20_gclk_update_channels(s, id);
            }
        }
        break;

    case 0x08: /* GENDIV */
        {
            uint8_t id = val & 0x0F;
            s->gendiv_id = id;
            if (id < SAMD20_GCLK_GEN_SLOTS) {
                s->gendiv[id] = (uint32_t)val;
                s->status |= (1 << 7); /* SYNCBUSY pulse */
                samd20_gclk_update_channels(s, id);
            }
        }
        break;

    default:
        qemu_log_mask(LOG_UNIMP, "samd20-gclk: unhandled write at 0x%" HWADDR_PRIx "\n", addr);
        break;
    }
}

static const MemoryRegionOps samd20_gclk_ops = {
    .read = samd20_gclk_read,
    .write = samd20_gclk_write,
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

static void samd20_gclk_init(Object *obj)
{
    SAMD20GCLKState *s = SAMD20_GCLK(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &samd20_gclk_ops, s, TYPE_SAMD20_GCLK, 0x20);
    sysbus_init_mmio(sbd, &s->iomem);

    s->pclk = qdev_init_clock_in(DEVICE(obj), "pclk", NULL, NULL, 0);
    s->gen_in = qdev_init_clock_in(DEVICE(obj), "gen_in", NULL, NULL, 0);

    for (int i = 0; i < SAMD20_GCLK_CH_SLOTS; i++) {
        char name[32];
        snprintf(name, sizeof(name), "channel_out[%d]", i);
        s->channel_out[i] = qdev_init_clock_out(DEVICE(obj), name);
    }
}

static void samd20_gclk_reset(DeviceState *dev)
{
    SAMD20GCLKState *s = SAMD20_GCLK(dev);
    s->ctrl = 0;
    s->status = 0;
    memset(s->clkctrl, 0, sizeof(s->clkctrl));
    memset(s->genctrl, 0, sizeof(s->genctrl));
    memset(s->gendiv, 0, sizeof(s->gendiv));
    s->clkctrl_id = 0;
    s->genctrl_id = 0;
    s->gendiv_id = 0;
    s->wrtlock_mask = 0;
    s->lockout_violation = false;
    for (int i = 0; i < SAMD20_GCLK_GEN_SLOTS; i++) {
        samd20_gclk_update_channels(s, i);
    }
}

static const VMStateDescription vmstate_samd20_gclk = {
    .name = "samd20-gclk",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8(ctrl, SAMD20GCLKState),
        VMSTATE_UINT8(status, SAMD20GCLKState),
        VMSTATE_UINT16_ARRAY(clkctrl, SAMD20GCLKState, SAMD20_GCLK_CH_SLOTS),
        VMSTATE_UINT32_ARRAY(genctrl, SAMD20GCLKState, SAMD20_GCLK_GEN_SLOTS),
        VMSTATE_UINT32_ARRAY(gendiv, SAMD20GCLKState, SAMD20_GCLK_GEN_SLOTS),
        VMSTATE_UINT8(clkctrl_id, SAMD20GCLKState),
        VMSTATE_UINT8(genctrl_id, SAMD20GCLKState),
        VMSTATE_UINT8(gendiv_id, SAMD20GCLKState),
        VMSTATE_UINT32(wrtlock_mask, SAMD20GCLKState),
        VMSTATE_BOOL(lockout_violation, SAMD20GCLKState),
        VMSTATE_CLOCK(pclk, SAMD20GCLKState),
        VMSTATE_CLOCK(gen_in, SAMD20GCLKState),
        VMSTATE_END_OF_LIST()
    }
};

static void samd20_gclk_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, samd20_gclk_reset);
    dc->vmsd = &vmstate_samd20_gclk;
    dc->desc = "Microchip SAMD20 Generic Clock Controller (GCLK v1)";
}

static const TypeInfo samd20_gclk_info = {
    .name = TYPE_SAMD20_GCLK,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMD20GCLKState),
    .instance_init = samd20_gclk_init,
    .class_init = samd20_gclk_class_init,
};

static void samd20_gclk_register_types(void)
{
    type_register_static(&samd20_gclk_info);
}

type_init(samd20_gclk_register_types)
