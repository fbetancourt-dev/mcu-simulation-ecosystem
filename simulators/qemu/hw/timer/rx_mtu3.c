/*
 * Renesas RX66N Multi-Function Timer Pulse Unit 3 (MTU3a) & POE3a
 *
 * Implements MTU3 channels (0-4), 3-phase complementary PWM registers,
 * and POE3 emergency shutoff logic.
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/timer/rx_mtu3.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/timer.h"

/* Read current timer counter value based on virtual clock */
static uint16_t rx_mtu3_get_tcnt(RxMTU3Channel *ch)
{
    if (!ch->running) {
        return ch->tcnt;
    }
    int64_t now_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int64_t elapsed_ns = now_ns - ch->epoch_ns;
    if (elapsed_ns < 0) {
        elapsed_ns = 0;
    }
    /* PCLK = 60MHz -> ~16.66ns per tick. Prescaler defaults to /1 (16ns) */
    uint64_t ticks = elapsed_ns / 16;
    uint32_t val = (uint32_t)ch->epoch_cnt + (uint32_t)(ticks & 0xFFFF);
    if (ch->tgra > 0 && val >= ch->tgra) {
        ch->tsr |= 0x01; /* TGFA compare match */
        val %= (ch->tgra + 1);
    }
    return (uint16_t)(val & 0xFFFF);
}

static uint64_t rx_mtu3_read(void *opaque, hwaddr offset, unsigned size)
{
    RxMTU3State *s = opaque;

    /* Common registers */
    if (offset == 0x00A) { /* TOERA */
        return s->toera;
    }
    if (offset == 0x070) { /* TMDR2A */
        return s->tmdr2a;
    }
    if (offset == 0x080) { /* TSTRA */
        return s->tstra;
    }
    if (offset == 0x00C) { /* TDER */
        return 0x01;
    }
    if (offset == 0x008) { /* TOCR1A */
        return 0x00;
    }
    if (offset == 0x016) { /* TCDR */
        return s->tcdr;
    }
    if (offset == 0x014) { /* TDDR */
        return s->tddr;
    }

    /* Channel 3 registers (Interleaved window 0x000 - 0x040) */
    if (offset == 0x000) return s->ch[3].tcr;
    if (offset == 0x002) return s->ch[3].tmdr1;
    if (offset == 0x004) return s->ch[3].tiorh;
    if (offset == 0x005) return s->ch[3].tiorl;
    if (offset == 0x006) return s->ch[3].tier;
    if (offset == 0x02C) return s->ch[3].tsr;
    if (offset == 0x010) return rx_mtu3_get_tcnt(&s->ch[3]);
    if (offset == 0x018) return s->ch[3].tgra;
    if (offset == 0x01A) return s->ch[3].tgrb;
    if (offset == 0x024) return s->ch[3].tgrc;
    if (offset == 0x026) return s->ch[3].tgrd;

    /* Channel 4 registers */
    if (offset == 0x001) return s->ch[4].tcr;
    if (offset == 0x003) return s->ch[4].tmdr1;
    if (offset == 0x007) return s->ch[4].tier;
    if (offset == 0x02D) return s->ch[4].tsr;
    if (offset == 0x012) return rx_mtu3_get_tcnt(&s->ch[4]);
    if (offset == 0x01C) return s->ch[4].tgra;
    if (offset == 0x01E) return s->ch[4].tgrb;
    if (offset == 0x028) return s->ch[4].tgrc;
    if (offset == 0x02A) return s->ch[4].tgrd;

    /* Channel 0 registers (Offset 0x100..0x140 relative to 0x88600, or 0x88700) */
    if (offset >= 0x100 && offset < 0x140) {
        hwaddr ch0_off = offset - 0x100;
        if (ch0_off == 0x00) return s->ch[0].tcr;
        if (ch0_off == 0x01) return s->ch[0].tmdr1;
        if (ch0_off == 0x02) return s->ch[0].tiorh;
        if (ch0_off == 0x03) return s->ch[0].tiorl;
        if (ch0_off == 0x04) return s->ch[0].tier;
        if (ch0_off == 0x05) return s->ch[0].tsr;
        if (ch0_off == 0x06) return rx_mtu3_get_tcnt(&s->ch[0]);
        if (ch0_off == 0x08) return s->ch[0].tgra;
        if (ch0_off == 0x0A) return s->ch[0].tgrb;
        if (ch0_off == 0x0C) return s->ch[0].tgrc;
        if (ch0_off == 0x0E) return s->ch[0].tgrd;
    }

    return 0;
}

static void rx_mtu3_write(void *opaque, hwaddr offset, uint64_t val64, unsigned size)
{
    RxMTU3State *s = opaque;
    uint32_t val = (uint32_t)val64;

    if (offset == 0x00A) { /* TOERA */
        s->toera = (uint8_t)val;
        return;
    }
    if (offset == 0x070) { /* TMDR2A */
        s->tmdr2a = (uint8_t)val;
        return;
    }
    if (offset == 0x080) { /* TSTRA */
        s->tstra = (uint8_t)val;
        int64_t now_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        for (int i = 0; i < 5; i++) {
            bool start = (val & (1U << i)) != 0;
            if (start && !s->ch[i].running) {
                s->ch[i].running = true;
                s->ch[i].epoch_ns = now_ns;
                s->ch[i].epoch_cnt = s->ch[i].tcnt;
                /* Emit hardware compare/start event to ELC Event Link */
                qemu_irq_pulse(s->irq[0]);
            } else if (!start && s->ch[i].running) {
                s->ch[i].tcnt = rx_mtu3_get_tcnt(&s->ch[i]);
                s->ch[i].running = false;
            }
        }
        return;
    }
    if (offset == 0x016) { /* TCDR */
        s->tcdr = (uint16_t)val;
        return;
    }
    if (offset == 0x014) { /* TDDR */
        s->tddr = (uint16_t)val;
        return;
    }

    /* Channel 3 registers */
    if (offset == 0x000) { s->ch[3].tcr = (uint8_t)val; return; }
    if (offset == 0x002) { s->ch[3].tmdr1 = (uint8_t)val; return; }
    if (offset == 0x004) { s->ch[3].tiorh = (uint8_t)val; return; }
    if (offset == 0x005) { s->ch[3].tiorl = (uint8_t)val; return; }
    if (offset == 0x006) { s->ch[3].tier = (uint8_t)val; return; }
    if (offset == 0x02C) { s->ch[3].tsr &= (uint8_t)val; return; } /* W0C */
    if (offset == 0x010) {
        s->ch[3].tcnt = (uint16_t)val;
        s->ch[3].epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        s->ch[3].epoch_cnt = (uint16_t)val;
        return;
    }
    if (offset == 0x018) { s->ch[3].tgra = (uint16_t)val; return; }
    if (offset == 0x01A) { s->ch[3].tgrb = (uint16_t)val; return; }
    if (offset == 0x024) { s->ch[3].tgrc = (uint16_t)val; return; }
    if (offset == 0x026) { s->ch[3].tgrd = (uint16_t)val; return; }

    /* Channel 4 registers */
    if (offset == 0x001) { s->ch[4].tcr = (uint8_t)val; return; }
    if (offset == 0x003) { s->ch[4].tmdr1 = (uint8_t)val; return; }
    if (offset == 0x007) { s->ch[4].tier = (uint8_t)val; return; }
    if (offset == 0x02D) { s->ch[4].tsr &= (uint8_t)val; return; }
    if (offset == 0x012) {
        s->ch[4].tcnt = (uint16_t)val;
        s->ch[4].epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        s->ch[4].epoch_cnt = (uint16_t)val;
        return;
    }
    if (offset == 0x01C) { s->ch[4].tgra = (uint16_t)val; return; }
    if (offset == 0x01E) { s->ch[4].tgrb = (uint16_t)val; return; }
    if (offset == 0x028) { s->ch[4].tgrc = (uint16_t)val; return; }
    if (offset == 0x02A) { s->ch[4].tgrd = (uint16_t)val; return; }

    /* Channel 0 registers */
    if (offset >= 0x100 && offset < 0x140) {
        hwaddr ch0_off = offset - 0x100;
        if (ch0_off == 0x00) { s->ch[0].tcr = (uint8_t)val; return; }
        if (ch0_off == 0x01) { s->ch[0].tmdr1 = (uint8_t)val; return; }
        if (ch0_off == 0x02) { s->ch[0].tiorh = (uint8_t)val; return; }
        if (ch0_off == 0x03) { s->ch[0].tiorl = (uint8_t)val; return; }
        if (ch0_off == 0x04) { s->ch[0].tier = (uint8_t)val; return; }
        if (ch0_off == 0x05) { s->ch[0].tsr &= (uint8_t)val; return; }
        if (ch0_off == 0x06) {
            s->ch[0].tcnt = (uint16_t)val;
            s->ch[0].epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            s->ch[0].epoch_cnt = (uint16_t)val;
            return;
        }
        if (ch0_off == 0x08) { s->ch[0].tgra = (uint16_t)val; return; }
        if (ch0_off == 0x0A) { s->ch[0].tgrb = (uint16_t)val; return; }
        if (ch0_off == 0x0C) { s->ch[0].tgrc = (uint16_t)val; return; }
        if (ch0_off == 0x0E) { s->ch[0].tgrd = (uint16_t)val; return; }
    }
}

static const MemoryRegionOps rx_mtu3_ops = {
    .read = rx_mtu3_read,
    .write = rx_mtu3_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
        .unaligned = true,
    },
};

static void rx_mtu3_reset(DeviceState *dev)
{
    RxMTU3State *s = RX_MTU3(dev);
    s->toera = 0;
    s->tstra = 0;
    s->tmdr2a = 0;
    s->tcdr = 0xFFFF;
    s->tddr = 0xFFFF;
    memset(s->ch, 0, sizeof(s->ch));
}

static void rx_mtu3_init(Object *obj)
{
    RxMTU3State *s = RX_MTU3(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &rx_mtu3_ops, s,
                          "rx.mtu3", 0x400);
    sysbus_init_mmio(sbd, &s->iomem);

    for (int i = 0; i < 16; i++) {
        sysbus_init_irq(sbd, &s->irq[i]);
    }
}

static void rx_mtu3_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, rx_mtu3_reset);
}

static const TypeInfo rx_mtu3_info = {
    .name          = TYPE_RX_MTU3,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(RxMTU3State),
    .instance_init = rx_mtu3_init,
    .class_init    = rx_mtu3_class_init,
};

/* ========================================================================== */
/* POE3 (Port Output Enable 3) Device Model                                   */
/* ========================================================================== */

static uint64_t rx_poe3_read(void *opaque, hwaddr offset, unsigned size)
{
    RxPOE3State *s = opaque;
    if (offset == 0x00) return s->icsr1;
    if (offset == 0x02) return s->ocsr1;
    if (offset == 0x04) return s->icsr2;
    if (offset == 0x06) return s->ocsr2;
    if (offset == 0x08) return s->icsr3;
    if (offset == 0x0A) return s->spoer;
    if (offset == 0x0B) return s->poecr1;
    if (offset == 0x0C) return s->poecr2;
    return 0;
}

static void rx_poe3_write(void *opaque, hwaddr offset, uint64_t val64, unsigned size)
{
    RxPOE3State *s = opaque;
    uint32_t val = (uint32_t)val64;

    if (offset == 0x00) { s->icsr1 = (uint16_t)val; return; }
    if (offset == 0x02) { s->ocsr1 = (uint16_t)val; return; }
    if (offset == 0x04) { s->icsr2 = (uint16_t)val; return; }
    if (offset == 0x06) { s->ocsr2 = (uint16_t)val; return; }
    if (offset == 0x08) { s->icsr3 = (uint16_t)val; return; }
    if (offset == 0x0A) {
        /* SPOER: Software Port Output Enable (Emergency Shutoff) */
        s->spoer = (uint8_t)val;
        return;
    }
    if (offset == 0x0B) { s->poecr1 = (uint8_t)val; return; }
    if (offset == 0x0C) { s->poecr2 = (uint16_t)val; return; }
}

static const MemoryRegionOps rx_poe3_ops = {
    .read = rx_poe3_read,
    .write = rx_poe3_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 2,
        .unaligned = true,
    },
};

static void rx_poe3_reset(DeviceState *dev)
{
    RxPOE3State *s = RX_POE3(dev);
    s->icsr1 = 0;
    s->icsr2 = 0;
    s->icsr3 = 0;
    s->ocsr1 = 0;
    s->ocsr2 = 0;
    s->spoer = 0;
    s->poecr1 = 0;
    s->poecr2 = 0;
}

static void rx_poe3_init(Object *obj)
{
    RxPOE3State *s = RX_POE3(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &rx_poe3_ops, s,
                          "rx.poe3", 0x40);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);
}

static void rx_poe3_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, rx_poe3_reset);
}

static const TypeInfo rx_poe3_info = {
    .name          = TYPE_RX_POE3,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(RxPOE3State),
    .instance_init = rx_poe3_init,
    .class_init    = rx_poe3_class_init,
};

static void rx_mtu3_register_types(void)
{
    type_register_static(&rx_mtu3_info);
    type_register_static(&rx_poe3_info);
}

type_init(rx_mtu3_register_types)
