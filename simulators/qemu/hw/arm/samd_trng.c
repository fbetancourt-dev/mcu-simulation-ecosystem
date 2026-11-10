/*
 * Microchip SAM D51 True Random Number Generator (TRNG) Model for QEMU
 *
 * Implements hardware random entropy generation, DATARDY interrupt
 * and event routing per ATSAMD51 DS60001507.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "qemu/timer.h"
#include "hw/arm/samd_trng.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static void samd_trng_update_irq(SAMDTrngState *s)
{
    bool level = (s->intflag & s->inten & SAMD_TRNG_INT_DATARDY) != 0;
    qemu_set_irq(s->irq, level);
}

static void samd_trng_generate_sample(SAMDTrngState *s);

static void samd_trng_timer_cb(void *opaque)
{
    SAMDTrngState *s = opaque;
    samd_trng_generate_sample(s);
}

static void samd_trng_generate_sample(SAMDTrngState *s)
{
    if (!(s->ctrla & SAMD_TRNG_CTRLA_ENABLE)) {
        return;
    }

    /* Fast robust 32-bit xorshift generator seeded with virtual time and state */
    uint32_t x = s->rng_state;
    if (x == 0) {
        x = 0x87654321U ^ (uint32_t)qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        if (x == 0) {
            x = 0xDEADBEEFU;
        }
    }
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->rng_state = x;

    s->data = s->rng_state ^ 0x5A5AA5A5U;
    if (s->data == 0) {
        s->data = 0xA5A55A5AU;
    }

    s->intflag |= SAMD_TRNG_INT_DATARDY;
    if (s->evctrl & 0x01) {
        qemu_set_irq(s->datardyeo, 1);
        qemu_set_irq(s->datardyeo, 0);
    }
    samd_trng_update_irq(s);
}

static uint64_t samd_trng_read(void *opaque, hwaddr offset, unsigned size)
{
    SAMDTrngState *s = SAMD_TRNG(opaque);

    switch (offset) {
    case SAMD_TRNG_CTRLA:
        return s->ctrla;
    case SAMD_TRNG_EVCTRL:
        return s->evctrl;
    case SAMD_TRNG_INTENCLR:
    case SAMD_TRNG_INTENSET:
        return s->inten;
    case SAMD_TRNG_INTFLAG:
        return s->intflag;
    case SAMD_TRNG_DATA:
        if (s->ctrla & SAMD_TRNG_CTRLA_ENABLE) {
            uint32_t val = s->data;
            /* Reading DATA auto-clears DATARDY flag and initiates fresh sample */
            s->intflag &= ~SAMD_TRNG_INT_DATARDY;
            samd_trng_update_irq(s);
            timer_mod(s->timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + 10000000ULL);
            return val;
        }
        return 0;
    default:
        qemu_log_mask(LOG_UNIMP, "samd_trng: unhandled read at 0x%" HWADDR_PRIx "\n", offset);
        return 0;
    }
}

static void samd_trng_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    SAMDTrngState *s = SAMD_TRNG(opaque);

    switch (offset) {
    case SAMD_TRNG_CTRLA:
        if (val & SAMD_TRNG_CTRLA_ENABLE) {
            bool prev = (s->ctrla & SAMD_TRNG_CTRLA_ENABLE) != 0;
            s->ctrla |= SAMD_TRNG_CTRLA_ENABLE;
            if (!prev) {
                samd_trng_generate_sample(s);
            }
        } else {
            s->ctrla &= ~SAMD_TRNG_CTRLA_ENABLE;
            s->intflag &= ~SAMD_TRNG_INT_DATARDY;
            samd_trng_update_irq(s);
            if (s->timer) {
                timer_del(s->timer);
            }
        }
        break;

    case SAMD_TRNG_EVCTRL:
        s->evctrl = val & 0x01;
        break;

    case SAMD_TRNG_INTENCLR:
        s->inten &= ~val;
        samd_trng_update_irq(s);
        break;

    case SAMD_TRNG_INTENSET:
        s->inten |= val;
        samd_trng_update_irq(s);
        break;

    case SAMD_TRNG_INTFLAG:
        /* W1C */
        s->intflag &= ~val;
        samd_trng_update_irq(s);
        break;

    default:
        qemu_log_mask(LOG_UNIMP, "samd_trng: unhandled write at 0x%" HWADDR_PRIx "\n", offset);
        break;
    }
}

static const MemoryRegionOps samd_trng_ops = {
    .read = samd_trng_read,
    .write = samd_trng_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void samd_trng_reset(DeviceState *dev)
{
    SAMDTrngState *s = SAMD_TRNG(dev);

    s->ctrla = 0;
    s->evctrl = 0;
    s->inten = 0;
    s->intflag = 0;
    s->data = 0;
    s->rng_state = 0x87654321U;

    if (s->timer) {
        timer_del(s->timer);
    }
    samd_trng_update_irq(s);
}

static void samd_trng_realize(DeviceState *dev, Error **errp)
{
    SAMDTrngState *s = SAMD_TRNG(dev);

    s->timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, samd_trng_timer_cb, s);
    memory_region_init_io(&s->iomem, OBJECT(s), &samd_trng_ops, s,
                          "samd-trng", 0x30);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->iomem);
    sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->irq);
    sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->datardyeo);
}

static const VMStateDescription vmstate_samd_trng = {
    .name = "samd_trng",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8(ctrla, SAMDTrngState),
        VMSTATE_UINT8(evctrl, SAMDTrngState),
        VMSTATE_UINT8(inten, SAMDTrngState),
        VMSTATE_UINT8(intflag, SAMDTrngState),
        VMSTATE_UINT32(data, SAMDTrngState),
        VMSTATE_UINT32(rng_state, SAMDTrngState),
        VMSTATE_TIMER_PTR(timer, SAMDTrngState),
        VMSTATE_END_OF_LIST()
    }
};

static void samd_trng_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = samd_trng_realize;
    device_class_set_legacy_reset(dc, samd_trng_reset);
    dc->vmsd = &vmstate_samd_trng;
}

static const TypeInfo samd_trng_info = {
    .name          = TYPE_SAMD_TRNG,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMDTrngState),
    .class_init    = samd_trng_class_init,
};

static void samd_trng_register_types(void)
{
    type_register_static(&samd_trng_info);
}

type_init(samd_trng_register_types)
