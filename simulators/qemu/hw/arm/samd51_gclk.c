/*
 * Microchip SAMD51 Generic Clock Controller (GCLK v2) Model
 *
 * Implements:
 * - Direct flat array addressing for GENCTRL[0..11] and PCHCTRL[0..47]
 * - SYNCBUSY bitmap per generator
 * - WRTLOCK persistent channel protection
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

static void samd51_gclk_update_channels(SAMD51GCLKState *s, uint8_t gen_id)
{
    uint64_t in_period = clock_get(s->gen_in);
    if (!in_period) {
        in_period = 8333; /* Default ~120MHz root clock (in 2^-32 ns units) */
    }

    uint32_t genctrl = s->genctrl[gen_id];
    bool gen_en = (genctrl & (1 << 8)) != 0;
    uint32_t div = (genctrl >> 16) & 0xFFFF;
    if (div == 0) {
        div = 1;
    }

    uint64_t gen_period = in_period * div;

    for (int ch = 0; ch < SAMD51_GCLK_NUM_CH; ch++) {
        uint32_t pchctrl = s->pchctrl[ch];
        uint8_t assigned_gen = pchctrl & 0x0F;
        bool ch_en = (pchctrl & (1 << 6)) != 0;

        if (assigned_gen == gen_id && s->channel_out[ch]) {
            if (gen_en && ch_en) {
                clock_update(s->channel_out[ch], gen_period);
            } else {
                clock_update(s->channel_out[ch], 0);
            }
        }
    }
}

static uint64_t samd51_gclk_read(void *opaque, hwaddr addr, unsigned size)
{
    SAMD51GCLKState *s = opaque;
    uint32_t val = 0;

    if (addr == 0x00) {
        val = s->ctrla;
    } else if (addr == 0x04) {
        val = s->syncbusy;
        /* Transient syncbusy clears on read */
        s->syncbusy = 0;
    } else if (addr >= 0x20 && addr < 0x20 + (SAMD51_GCLK_NUM_GEN * 4)) {
        uint8_t gen = (addr - 0x20) >> 2;
        val = s->genctrl[gen];
    } else if (addr >= 0x80 && addr < 0x80 + (SAMD51_GCLK_NUM_CH * 4)) {
        uint8_t ch = (addr - 0x80) >> 2;
        val = s->pchctrl[ch];
    } else {
        qemu_log_mask(LOG_UNIMP, "samd51-gclk: unhandled read at 0x%" HWADDR_PRIx "\n", addr);
    }

    return val;
}

static void samd51_gclk_write(void *opaque, hwaddr addr, uint64_t val, unsigned size)
{
    SAMD51GCLKState *s = opaque;

    if (addr == 0x00) {
        s->ctrla = val & 0xFF;
        if (val & 0x01) { /* SWRST */
            for (int i = 0; i < SAMD51_GCLK_NUM_GEN; i++) {
                s->genctrl[i] = (i == 0) ? 0x00000100 : 0; /* GEN0 enabled on reset */
            }
            memset(s->pchctrl, 0, sizeof(s->pchctrl));
            s->syncbusy = 0;
            for (int i = 0; i < SAMD51_GCLK_NUM_GEN; i++) {
                samd51_gclk_update_channels(s, i);
            }
        }
    } else if (addr == 0x04) {
        /* SYNCBUSY is read-only */
    } else if (addr >= 0x20 && addr < 0x20 + (SAMD51_GCLK_NUM_GEN * 4)) {
        uint8_t gen = (addr - 0x20) >> 2;
        s->genctrl[gen] = (uint32_t)val;
        s->syncbusy |= (1 << (gen + 2)); /* Trigger SYNCBUSY bit for this generator */
        samd51_gclk_update_channels(s, gen);
    } else if (addr >= 0x80 && addr < 0x80 + (SAMD51_GCLK_NUM_CH * 4)) {
        uint8_t ch = (addr - 0x80) >> 2;
        /* Enforce WRTLOCK: if bit 7 was set, writes are locked out until SWRST */
        if (!(s->pchctrl[ch] & (1 << 7))) {
            s->pchctrl[ch] = (uint32_t)val;
            uint8_t gen = val & 0x0F;
            if (gen < SAMD51_GCLK_NUM_GEN) {
                samd51_gclk_update_channels(s, gen);
            }
        }
    } else {
        qemu_log_mask(LOG_UNIMP, "samd51-gclk: unhandled write at 0x%" HWADDR_PRIx "\n", addr);
    }
}

static const MemoryRegionOps samd51_gclk_ops = {
    .read = samd51_gclk_read,
    .write = samd51_gclk_write,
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

static void samd51_gclk_init(Object *obj)
{
    SAMD51GCLKState *s = SAMD51_GCLK(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &samd51_gclk_ops, s, TYPE_SAMD51_GCLK, 0x400);
    sysbus_init_mmio(sbd, &s->iomem);

    s->pclk = qdev_init_clock_in(DEVICE(obj), "pclk", NULL, NULL, 0);
    s->gen_in = qdev_init_clock_in(DEVICE(obj), "gen_in", NULL, NULL, 0);

    for (int i = 0; i < SAMD51_GCLK_NUM_CH; i++) {
        char name[32];
        snprintf(name, sizeof(name), "channel_out[%d]", i);
        s->channel_out[i] = qdev_init_clock_out(DEVICE(obj), name);
    }

    /* Initialize GEN0 default: 120MHz, enabled */
    s->genctrl[0] = 0x00000100;
}

static const VMStateDescription vmstate_samd51_gclk = {
    .name = "samd51-gclk",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8(ctrla, SAMD51GCLKState),
        VMSTATE_UINT32(syncbusy, SAMD51GCLKState),
        VMSTATE_UINT32_ARRAY(genctrl, SAMD51GCLKState, SAMD51_GCLK_NUM_GEN),
        VMSTATE_UINT32_ARRAY(pchctrl, SAMD51GCLKState, SAMD51_GCLK_NUM_CH),
        VMSTATE_CLOCK(pclk, SAMD51GCLKState),
        VMSTATE_CLOCK(gen_in, SAMD51GCLKState),
        VMSTATE_END_OF_LIST()
    }
};

static void samd51_gclk_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->vmsd = &vmstate_samd51_gclk;
    dc->desc = "Microchip SAMD51 Generic Clock Controller (GCLK v2)";
}

static const TypeInfo samd51_gclk_info = {
    .name = TYPE_SAMD51_GCLK,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMD51GCLKState),
    .instance_init = samd51_gclk_init,
    .class_init = samd51_gclk_class_init,
};

static void samd51_gclk_register_types(void)
{
    type_register_static(&samd51_gclk_info);
}

type_init(samd51_gclk_register_types)
