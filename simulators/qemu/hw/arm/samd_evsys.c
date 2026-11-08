/*
 * Microchip SAMD Event System (EVSYS) Controller Model for QEMU
 *
 * Implements EVSYS v1 (ATSAMD20, 8 channels, indirect indexed registers)
 * and EVSYS v2 (ATSAMD51, 32 channels, flat arrays CHANNEL[32] at 0x20 & USER[67] at 0x120).
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_evsys.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static void samd_evsys_update_irq(SAMDEvsysState *s)
{
    if (!s->is_v2) {
        bool active = false;
        for (unsigned ch = 0; ch < 8; ch++) {
            if (s->ch[ch].intflag & s->ch[ch].inten) {
                active = true;
                break;
            }
        }
        qemu_set_irq(s->irq[0], active);
        return;
    }

    bool level[5] = { false };
    for (unsigned ch = 0; ch < SAMD_EVSYS_MAX_CHANNELS; ch++) {
        unsigned out = (ch < 4) ? ch : 4;
        if (s->ch[ch].intflag & s->ch[ch].inten) {
            level[out] = true;
        }
    }
    for (unsigned i = 0; i < 5; i++) {
        qemu_set_irq(s->irq[i], level[i]);
    }
}

static void samd_evsys_fire_channel(SAMDEvsysState *s, unsigned ch)
{
    if (ch >= (s->is_v2 ? SAMD_EVSYS_MAX_CHANNELS : 8)) {
        return;
    }

    s->ch[ch].intflag |= (1U << 1); /* EVD: Event Detected */
    samd_evsys_update_irq(s);

    /* Propagate event to mapped users */
    unsigned max_users = s->is_v2 ? SAMD_EVSYS_MAX_USERS : 32;
    for (unsigned u = 0; u < max_users; u++) {
        uint32_t map_val = s->user[u];
        uint32_t mapped_ch = map_val & 0x1F;
        if (mapped_ch == (ch + 1)) {
            qemu_irq_pulse(s->user_out[u]);
        }
    }
}

static void samd_evsys_reset(DeviceState *dev)
{
    SAMDEvsysState *s = SAMD_EVSYS(dev);

    s->ctrla = 0;
    s->swevt = 0;
    s->prictrl = 0;
    s->intpend = 0;
    s->intstatus = 0;
    s->busych = 0;
    s->readyusr = 0xFFFFFFFF;
    s->v1_channel_reg = 0;
    s->v1_user_reg = 0;

    memset(s->ch, 0, sizeof(s->ch));
    memset(s->user, 0, sizeof(s->user));

    samd_evsys_update_irq(s);
}

static uint64_t samd_evsys_read(void *opaque, hwaddr addr, unsigned size)
{
    SAMDEvsysState *s = opaque;

    if (!s->is_v2) {
        /* EVSYS v1 (SAMD20) */
        switch (addr) {
        case 0x00:
            return s->ctrla;
        case 0x04: {
            unsigned ch = s->v1_channel_reg & 0x0F;
            if (ch < 8) {
                return (s->v1_channel_reg & 0x0F) | (s->ch[ch].channel & ~0x0F);
            }
            return s->v1_channel_reg;
        }
        case 0x08: {
            unsigned u = s->v1_user_reg & 0x1F;
            if (u < SAMD_EVSYS_MAX_USERS) {
                return (s->v1_user_reg & 0x1F) | ((s->user[u] & 0x0F) << 8);
            }
            return s->v1_user_reg;
        }
        case 0x0C:
            return s->busych;
        case 0x14: {
            uint16_t flags = 0;
            for (unsigned ch = 0; ch < 8; ch++) {
                if (s->ch[ch].intflag) {
                    flags |= (1U << ch);
                }
            }
            return flags;
        }
        default:
            return 0;
        }
    }

    /* EVSYS v2 (SAMD51) */
    if (addr < 0x20) {
        switch (addr) {
        case 0x00:
            return s->ctrla;
        case 0x08:
            return s->prictrl;
        case 0x10:
            return s->intpend;
        case 0x14:
            return s->intstatus;
        case 0x18:
            return s->busych;
        case 0x1C:
            return s->readyusr;
        default:
            return 0;
        }
    }

    /* CHANNEL[0..31] Cluster at 0x20 with stride 8 */
    if (addr >= 0x20 && addr < 0x120) {
        unsigned ch = (addr - 0x20) / 8;
        unsigned offset = (addr - 0x20) % 8;
        if (ch >= SAMD_EVSYS_MAX_CHANNELS) {
            return 0;
        }
        switch (offset) {
        case 0x00:
            return s->ch[ch].channel;
        case 0x04:
        case 0x05:
            return s->ch[ch].inten;
        case 0x06:
            return s->ch[ch].intflag;
        case 0x07:
            return s->ch[ch].status;
        default:
            return 0;
        }
    }

    /* USER[0..66] Array at 0x120 with stride 4 */
    if (addr >= 0x120 && addr < 0x120 + (SAMD_EVSYS_MAX_USERS * 4)) {
        unsigned u = (addr - 0x120) / 4;
        if (u < SAMD_EVSYS_MAX_USERS) {
            return s->user[u];
        }
    }

    return 0;
}

static void samd_evsys_write(void *opaque, hwaddr addr, uint64_t val64, unsigned size)
{
    SAMDEvsysState *s = opaque;
    uint32_t val = (uint32_t)val64;

    if (!s->is_v2) {
        /* EVSYS v1 (SAMD20) */
        switch (addr) {
        case 0x00:
            if (val & 0x01) {
                device_cold_reset(DEVICE(s));
                return;
            }
            s->ctrla = (uint8_t)val;
            break;
        case 0x04: {
            s->v1_channel_reg = val;
            unsigned ch = val & 0x0F;
            if (ch < 8) {
                s->ch[ch].channel = val;
                if (val & (1U << 8)) { /* SWEVT in v1 */
                    samd_evsys_fire_channel(s, ch);
                }
            }
            break;
        }
        case 0x08: {
            s->v1_user_reg = (uint16_t)val;
            unsigned u = val & 0x1F;
            unsigned mapped_ch = (val >> 8) & 0x0F;
            if (u < SAMD_EVSYS_MAX_USERS) {
                s->user[u] = mapped_ch;
            }
            break;
        }
        case 0x14: {
            /* W1C */
            for (unsigned ch = 0; ch < 8; ch++) {
                if (val & (1U << ch)) {
                    s->ch[ch].intflag = 0;
                }
            }
            samd_evsys_update_irq(s);
            break;
        }
        default:
            break;
        }
        return;
    }

    /* EVSYS v2 (SAMD51) */
    if (addr < 0x20) {
        switch (addr) {
        case 0x00:
            if (val & 0x01) {
                device_cold_reset(DEVICE(s));
                return;
            }
            s->ctrla = (uint8_t)val;
            break;
        case 0x04:
            /* SWEVT: bits 0..31 trigger corresponding channel */
            for (unsigned ch = 0; ch < SAMD_EVSYS_MAX_CHANNELS; ch++) {
                if (val & (1U << ch)) {
                    samd_evsys_fire_channel(s, ch);
                }
            }
            break;
        case 0x08:
            s->prictrl = (uint8_t)val;
            break;
        default:
            break;
        }
        return;
    }

    /* CHANNEL[0..31] Cluster at 0x20 with stride 8 */
    if (addr >= 0x20 && addr < 0x120) {
        unsigned ch = (addr - 0x20) / 8;
        unsigned offset = (addr - 0x20) % 8;
        if (ch >= SAMD_EVSYS_MAX_CHANNELS) {
            return;
        }
        switch (offset) {
        case 0x00:
            s->ch[ch].channel = val;
            break;
        case 0x04:
            s->ch[ch].inten &= ~(uint8_t)val; /* CHINTENCLR */
            samd_evsys_update_irq(s);
            break;
        case 0x05:
            s->ch[ch].inten |= (uint8_t)val;  /* CHINTENSET */
            samd_evsys_update_irq(s);
            break;
        case 0x06:
            s->ch[ch].intflag &= ~(uint8_t)val; /* CHINTFLAG W1C */
            samd_evsys_update_irq(s);
            break;
        default:
            break;
        }
        return;
    }

    /* USER[0..66] Array at 0x120 with stride 4 */
    if (addr >= 0x120 && addr < 0x120 + (SAMD_EVSYS_MAX_USERS * 4)) {
        unsigned u = (addr - 0x120) / 4;
        if (u < SAMD_EVSYS_MAX_USERS) {
            s->user[u] = val & 0x1F; /* Channel selection + 1 */
        }
    }
}

static const MemoryRegionOps samd_evsys_ops = {
    .read = samd_evsys_read,
    .write = samd_evsys_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void samd_evsys_realize(DeviceState *dev, Error **errp)
{
    SAMDEvsysState *s = SAMD_EVSYS(dev);

    memory_region_init_io(&s->iomem, OBJECT(s), &samd_evsys_ops, s,
                          "samd-evsys", s->is_v2 ? 0x240 : 0x100);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->iomem);

    for (int i = 0; i < 5; i++) {
        sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->irq[i]);
    }

    qdev_init_gpio_out_named(dev, s->user_out, "user-out", SAMD_EVSYS_MAX_USERS);
}

static const Property samd_evsys_properties[] = {
    DEFINE_PROP_BOOL("is-v2", SAMDEvsysState, is_v2, false),
};

static const VMStateDescription vmstate_samd_evsys_channel = {
    .name = "samd_evsys_channel",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(channel, EvsysChannel),
        VMSTATE_UINT8(inten, EvsysChannel),
        VMSTATE_UINT8(intflag, EvsysChannel),
        VMSTATE_UINT8(status, EvsysChannel),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_samd_evsys = {
    .name = "samd_evsys",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8(ctrla, SAMDEvsysState),
        VMSTATE_UINT32(swevt, SAMDEvsysState),
        VMSTATE_UINT8(prictrl, SAMDEvsysState),
        VMSTATE_UINT16(intpend, SAMDEvsysState),
        VMSTATE_UINT32(intstatus, SAMDEvsysState),
        VMSTATE_UINT32(busych, SAMDEvsysState),
        VMSTATE_UINT32(readyusr, SAMDEvsysState),
        VMSTATE_STRUCT_ARRAY(ch, SAMDEvsysState, SAMD_EVSYS_MAX_CHANNELS, 1,
                             vmstate_samd_evsys_channel, EvsysChannel),
        VMSTATE_UINT32_ARRAY(user, SAMDEvsysState, SAMD_EVSYS_MAX_USERS),
        VMSTATE_UINT32(v1_channel_reg, SAMDEvsysState),
        VMSTATE_UINT16(v1_user_reg, SAMDEvsysState),
        VMSTATE_END_OF_LIST()
    }
};

static void samd_evsys_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = samd_evsys_realize;
    device_class_set_legacy_reset(dc, samd_evsys_reset);
    device_class_set_props(dc, samd_evsys_properties);
    dc->vmsd = &vmstate_samd_evsys;
}

static const TypeInfo samd_evsys_info = {
    .name          = TYPE_SAMD_EVSYS,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMDEvsysState),
    .class_init    = samd_evsys_class_init,
};

static void samd_evsys_register_types(void)
{
    type_register_static(&samd_evsys_info);
}

type_init(samd_evsys_register_types)
