/*
 * Renesas RX66N Direct Memory Access Controller Activation (DMACA)
 *
 * Implements 8 Channels with autonomous memory-to-memory and peripheral transfers.
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/rx/rx_dmaca.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "system/memory.h"
#include "system/address-spaces.h"

#define DMACA_CH_BASE   0x0000
#define DMACA_CH_SIZE   0x0040
#define DMACA_DMAST     0x0200

/* Channel Register Offsets (Renesas RX Family DMACA) */
#define DMAC_DMSAR      0x00
#define DMAC_DMDAR      0x04
#define DMAC_DMCRA      0x08
#define DMAC_DMCRB      0x0C
#define DMAC_DMTMD      0x10
#define DMAC_DMINT      0x13
#define DMAC_DMAMD      0x14
#define DMAC_DMOFR      0x18
#define DMAC_DMCNT      0x1C
#define DMAC_DMREQ      0x1D
#define DMAC_DMSTS      0x1E

/* DMSTS Bits */
#define DMSTS_ACT       (1U << 0)
#define DMSTS_DTIF      (1U << 4)

static void rx_dmaca_update_irq(RxDMACAState *s, int ch_idx)
{
    RxDMACAChannel *c = &s->ch[ch_idx];
    bool level = (c->dmsts & DMSTS_DTIF) && (c->dmint & (1U << 4));
    qemu_set_irq(s->irq[ch_idx], level ? 1 : 0);
}

static void rx_dmaca_execute_transfer(RxDMACAState *s, int ch_idx)
{
    RxDMACAChannel *c = &s->ch[ch_idx];

    /* Must be enabled in DMAST (module) and DMCNT (channel) */
    if (!(s->dmast & 0x01) || !(c->dmcnt & 0x01)) {
        return;
    }

    uint32_t count = c->dmcra & 0xFFFF;
    if (count == 0) {
        count = 0x10000; /* 65536 transfers */
    }

    /* Data size: DMTMD bits 9:8 (SZ), fallback to bits 1:0 */
    uint32_t sz = (c->dmtmd >> 8) & 0x03;
    if (sz == 0 && (c->dmtmd & 0x03) != 0) {
        sz = c->dmtmd & 0x03;
    }
    uint32_t unit_size = (sz == 0) ? 1 : (sz == 1 ? 2 : 4);

    uint32_t sm = (c->dmamd >> 6) & 0x03;
    uint32_t dm = (c->dmamd >> 14) & 0x03;

    int32_t src_step = (sm == 2) ? unit_size : ((sm == 3) ? -unit_size : 0);
    int32_t dst_step = (dm == 2) ? unit_size : ((dm == 3) ? -unit_size : 0);

    c->dmsts |= DMSTS_ACT;

    uint32_t src = c->dmsar;
    uint32_t dst = c->dmdar;

    bool bus_error = false;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t data = 0;
        MemTxResult r_read = address_space_read(&address_space_memory, src, MEMTXATTRS_UNSPECIFIED,
                                                &data, unit_size);
        if (r_read != MEMTX_OK) {
            bus_error = true;
            break;
        }
        /* Silicon Truth check: Direct DMA write into Read-Only Code ROM (0xFFE00000+)
         * or Data Flash (0x00100000-0x00107FFF) violates bus mastering rules.
         * Programming requires the FACI sequencers. Direct writes must trigger DTERR. */
        if (dst >= 0xFFE00000 || (dst >= 0x00100000 && dst < 0x00108000)) {
            bus_error = true;
            break;
        }

        MemTxResult r_write = address_space_write(&address_space_memory, dst, MEMTXATTRS_UNSPECIFIED,
                                                 &data, unit_size);
        if (r_write != MEMTX_OK) {
            bus_error = true;
            break;
        }
        src += src_step;
        dst += dst_step;
    }

    c->dmsar = src;
    c->dmdar = dst;
    c->dmsts &= ~DMSTS_ACT;

    if (bus_error) {
        /* Abort transfer on physical bus error, do not assert DTIF */
        c->dmcnt &= ~0x01;
        c->dmreq &= ~0x01;
        c->dmsts |= (1U << 5); /* DTERR: Transfer Error */
        return;
    }

    c->dmcra &= ~0xFFFF; /* Decremented to 0 */

    c->dmcnt &= ~0x01;    /* Auto-clear DTE on normal mode completion */
    c->dmreq &= ~0x01;    /* Clear SWREQ */
    c->dmsts |= DMSTS_DTIF; /* Assert Transfer End Flag */

    rx_dmaca_update_irq(s, ch_idx);
}

static uint64_t rx_dmaca_read(void *opaque, hwaddr offset, unsigned size)
{
    RxDMACAState *s = opaque;

    if (offset == DMACA_DMAST) {
        return s->dmast;
    }

    if (offset < DMACA_CH_BASE + RX_DMACA_NUM_CHANNELS * DMACA_CH_SIZE) {
        int ch = offset / DMACA_CH_SIZE;
        hwaddr reg = offset % DMACA_CH_SIZE;
        RxDMACAChannel *c = &s->ch[ch];

        switch (reg) {
        case DMAC_DMSAR: return c->dmsar;
        case DMAC_DMDAR: return c->dmdar;
        case DMAC_DMCRA: return c->dmcra;
        case DMAC_DMCRB: return c->dmcrb;
        case DMAC_DMTMD: return c->dmtmd;
        case DMAC_DMINT: return c->dmint;
        case DMAC_DMAMD: return c->dmamd;
        case DMAC_DMOFR: return c->dmofr;
        case DMAC_DMCNT: return c->dmcnt;
        case DMAC_DMREQ: return c->dmreq;
        case DMAC_DMSTS: return c->dmsts;
        default:         return 0;
        }
    }

    return 0;
}

static void rx_dmaca_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    RxDMACAState *s = opaque;
    uint32_t val32 = (uint32_t)value;

    if (offset == DMACA_DMAST) {
        s->dmast = (uint8_t)val32;
        return;
    }

    if (offset < DMACA_CH_BASE + RX_DMACA_NUM_CHANNELS * DMACA_CH_SIZE) {
        int ch = offset / DMACA_CH_SIZE;
        hwaddr reg = offset % DMACA_CH_SIZE;
        RxDMACAChannel *c = &s->ch[ch];

        switch (reg) {
        case DMAC_DMSAR:
            c->dmsar = val32;
            break;
        case DMAC_DMDAR:
            c->dmdar = val32;
            break;
        case DMAC_DMCRA:
            c->dmcra = val32;
            break;
        case DMAC_DMCRB:
            c->dmcrb = val32;
            break;
        case DMAC_DMTMD:
            c->dmtmd = (uint16_t)val32;
            break;
        case DMAC_DMINT:
            c->dmint = (uint8_t)val32;
            rx_dmaca_update_irq(s, ch);
            break;
        case DMAC_DMAMD:
            c->dmamd = (uint16_t)val32;
            break;
        case DMAC_DMOFR:
            c->dmofr = val32;
            break;
        case DMAC_DMCNT:
            c->dmcnt = (uint8_t)val32;
            break;
        case DMAC_DMREQ:
            c->dmreq = (uint8_t)val32;
            if (val32 & 0x01) { /* SWREQ */
                rx_dmaca_execute_transfer(s, ch);
            }
            if (val32 & 0x10) { /* CLRS */
                c->dmreq &= ~0x01;
            }
            break;
        case DMAC_DMSTS:
            /* DTIF is cleared by writing 0 */
            if (!(val32 & DMSTS_DTIF)) {
                c->dmsts &= ~DMSTS_DTIF;
                rx_dmaca_update_irq(s, ch);
            }
            break;
        default:
            break;
        }
    }
}

static const MemoryRegionOps rx_dmaca_ops = {
    .read = rx_dmaca_read,
    .write = rx_dmaca_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
        .unaligned = true,
    },
};

static void rx_dmaca_reset(DeviceState *dev)
{
    RxDMACAState *s = RX_DMACA(dev);

    s->dmast = 0;
    memset(s->ch, 0, sizeof(s->ch));
    for (int i = 0; i < RX_DMACA_NUM_CHANNELS; i++) {
        qemu_set_irq(s->irq[i], 0);
    }
}

static void rx_dmaca_init(Object *obj)
{
    RxDMACAState *s = RX_DMACA(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &rx_dmaca_ops, s,
                          "rx.dmaca", 0x400);
    sysbus_init_mmio(sbd, &s->iomem);

    for (int i = 0; i < RX_DMACA_NUM_CHANNELS; i++) {
        sysbus_init_irq(sbd, &s->irq[i]);
    }
}

static const VMStateDescription vmstate_rx_dmaca_channel = {
    .name = "rx_dmaca_channel",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(dmsar, RxDMACAChannel),
        VMSTATE_UINT32(dmdar, RxDMACAChannel),
        VMSTATE_UINT32(dmcra, RxDMACAChannel),
        VMSTATE_UINT32(dmcrb, RxDMACAChannel),
        VMSTATE_UINT16(dmtmd, RxDMACAChannel),
        VMSTATE_UINT8(dmint, RxDMACAChannel),
        VMSTATE_UINT16(dmamd, RxDMACAChannel),
        VMSTATE_UINT32(dmofr, RxDMACAChannel),
        VMSTATE_UINT8(dmcnt, RxDMACAChannel),
        VMSTATE_UINT8(dmreq, RxDMACAChannel),
        VMSTATE_UINT8(dmsts, RxDMACAChannel),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_rx_dmaca = {
    .name = "rx_dmaca",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8(dmast, RxDMACAState),
        VMSTATE_STRUCT_ARRAY(ch, RxDMACAState, RX_DMACA_NUM_CHANNELS, 1,
                             vmstate_rx_dmaca_channel, RxDMACAChannel),
        VMSTATE_END_OF_LIST()
    }
};

static void rx_dmaca_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, rx_dmaca_reset);
    dc->vmsd = &vmstate_rx_dmaca;
}

static const TypeInfo rx_dmaca_info = {
    .name          = TYPE_RX_DMACA,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(RxDMACAState),
    .instance_init = rx_dmaca_init,
    .class_init    = rx_dmaca_class_init,
};

static void rx_dmaca_register_types(void)
{
    type_register_static(&rx_dmaca_info);
}

type_init(rx_dmaca_register_types)
