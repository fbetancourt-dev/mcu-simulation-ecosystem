/*
 * NXP Kinetis RNGA (Random Number Generator Accelerator) & CRC Engine
 *
 * Implements:
 *  - RNGA @ 0x40029000: Entropy accumulation, seed writing, pseudo-random FIFO generation,
 *    and output register with underflow/level status bits.
 *  - CRC Engine @ 0x40032000: Programmable 16/32-bit polynomial, seed injection (WAS),
 *    write/read bit transposition (TOT/TOTR), XOR inversion (FXOR), and byte/half/word updates.
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/arm/kinetis_crypto.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* ========================================================================= */
/* Kinetis RNGA Implementation                                              */
/* ========================================================================= */

static uint32_t kinetis_rnga_next_rand(KinetisRngaState *s)
{
    /* 32-bit Xorshift PRNG initialized with hardware seed */
    uint32_t x = s->seed;
    if (x == 0) {
        x = 0x5A5A3C3CU;
    }
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->seed = x;
    return x;
}

static void kinetis_rnga_refill_fifo(KinetisRngaState *s)
{
    while (s->fifo_count < 16) {
        uint32_t tail = (s->fifo_head + s->fifo_count) % 16;
        s->fifo[tail] = kinetis_rnga_next_rand(s);
        s->fifo_count++;
    }
    s->sr &= ~RNGA_SR_OREG_LVL_MASK;
    s->sr |= (s->fifo_count << RNGA_SR_OREG_LVL_SHIFT);
}

static uint64_t kinetis_rnga_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisRngaState *s = KINETIS_RNGA(opaque);

    if (s->clock_gated) {
        return 0; /* Peripheral clock unpowered/isolated: bus reads return 0 */
    }

    switch (offset) {
    case KINETIS_RNGA_CR:
        return s->cr;
    case KINETIS_RNGA_SR: {
        uint32_t sr_val = s->sr;
        /* Reading SR clears ORU (Output Register Underflow) per RM §34.3.2 */
        s->sr &= ~RNGA_SR_ORU;
        if (!(s->sr & RNGA_SR_ERRI)) {
            qemu_set_irq(s->irq, 0);
        }
        return sr_val;
    }
    case KINETIS_RNGA_ER:
        /* Write-only register in silicon: reading returns 0 */
        return 0;
    case KINETIS_RNGA_OR:
        if (s->fifo_count > 0) {
            uint32_t val = s->fifo[s->fifo_head];
            s->fifo_head = (s->fifo_head + 1) % 16;
            s->fifo_count--;
            s->sr &= ~RNGA_SR_OREG_LVL_MASK;
            s->sr |= (s->fifo_count << RNGA_SR_OREG_LVL_SHIFT);

            /* Auto-refill if generator active and not sleeping */
            if ((s->cr & RNGA_CR_GO) && !(s->cr & RNGA_CR_SLP)) {
                kinetis_rnga_refill_fifo(s);
            }
            return val;
        } else {
            /* Underflow error */
            s->sr |= RNGA_SR_ORU | RNGA_SR_ERRI;
            if (!(s->cr & RNGA_CR_INTM)) {
                qemu_set_irq(s->irq, 1);
            }
            return 0; /* Reading while empty returns invalid/0 data */
        }
    default:
        return 0;
    }
}

static void kinetis_rnga_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisRngaState *s = KINETIS_RNGA(opaque);
    uint32_t val32 = value;

    if (s->clock_gated) {
        return; /* Gated: MMIO writes ignored without clock */
    }

    switch (offset) {
    case KINETIS_RNGA_CR:
        /* CR[GO] is sticky once set in silicon until hardware reset */
        if (s->cr & RNGA_CR_GO) {
            val32 |= RNGA_CR_GO;
        }
        if (val32 & RNGA_CR_CLRI) {
            /* Clear Error Interrupt */
            s->sr &= ~RNGA_SR_ERRI;
            if (!(s->sr & RNGA_SR_ORU)) {
                qemu_set_irq(s->irq, 0);
            }
        }
        if (val32 & RNGA_CR_SLP) {
            s->sr |= RNGA_SR_SLP;
        } else {
            s->sr &= ~RNGA_SR_SLP;
        }
        if ((val32 & RNGA_CR_GO) && !(val32 & RNGA_CR_SLP)) {
            kinetis_rnga_refill_fifo(s);
        }
        /* CR[CLRI] self-clears */
        s->cr = (val32 & ~RNGA_CR_CLRI);
        break;
    case KINETIS_RNGA_SR:
        /* Most bits read-only */
        break;
    case KINETIS_RNGA_ER:
        /* Entropy inject: write-only */
        s->seed ^= val32;
        if ((s->cr & RNGA_CR_GO) && !(s->cr & RNGA_CR_SLP)) {
            kinetis_rnga_refill_fifo(s);
        }
        break;
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_rnga_ops = {
    .read = kinetis_rnga_read,
    .write = kinetis_rnga_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void kinetis_rnga_reset(DeviceState *dev)
{
    KinetisRngaState *s = KINETIS_RNGA(dev);

    s->cr = 0;
    s->sr = (1U << 16); /* OREG_SIZE = 1, OREG_LVL = 0 */
    s->seed = 0xA83F10E2;
    s->fifo_head = 0;
    s->fifo_count = 0;
    s->clock_gated = false;
    /* FIFO starts empty at reset; only fills when CR[GO]=1 */
    qemu_set_irq(s->irq, 0);
}

static void kinetis_rnga_init(Object *obj)
{
    KinetisRngaState *s = KINETIS_RNGA(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->mmio, obj, &kinetis_rnga_ops, s,
                          TYPE_KINETIS_RNGA, 0x1000);
    sysbus_init_mmio(sbd, &s->mmio);
    sysbus_init_irq(sbd, &s->irq);
}

static const VMStateDescription vmstate_kinetis_rnga = {
    .name = "kinetis-rnga",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (VMStateField[]) {
        VMSTATE_UINT32(cr, KinetisRngaState),
        VMSTATE_UINT32(sr, KinetisRngaState),
        VMSTATE_UINT32(seed, KinetisRngaState),
        VMSTATE_UINT32_ARRAY(fifo, KinetisRngaState, 16),
        VMSTATE_UINT32(fifo_head, KinetisRngaState),
        VMSTATE_UINT32(fifo_count, KinetisRngaState),
        VMSTATE_BOOL(clock_gated, KinetisRngaState),
        VMSTATE_END_OF_LIST()
    }
};

static void kinetis_rnga_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, kinetis_rnga_reset);
    dc->vmsd = &vmstate_kinetis_rnga;
    dc->desc = "NXP Kinetis Random Number Generator Accelerator";
}

static const TypeInfo kinetis_rnga_info = {
    .name          = TYPE_KINETIS_RNGA,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisRngaState),
    .instance_init = kinetis_rnga_init,
    .class_init    = kinetis_rnga_class_init,
};

/* ========================================================================= */
/* Kinetis CRC Implementation                                                */
/* ========================================================================= */

static uint8_t transpose_bits_8(uint8_t b)
{
    b = ((b & 0xF0) >> 4) | ((b & 0x0F) << 4);
    b = ((b & 0xCC) >> 2) | ((b & 0x33) << 2);
    b = ((b & 0xAA) >> 1) | ((b & 0x55) << 1);
    return b;
}

static uint32_t transpose_32(uint32_t val, uint32_t tot)
{
    switch (tot) {
    case 1: /* Bits in each byte transposed */
        return ((uint32_t)transpose_bits_8((val >>  0) & 0xFF) <<  0) |
               ((uint32_t)transpose_bits_8((val >>  8) & 0xFF) <<  8) |
               ((uint32_t)transpose_bits_8((val >> 16) & 0xFF) << 16) |
               ((uint32_t)transpose_bits_8((val >> 24) & 0xFF) << 24);
    case 2: /* Both bits in bytes and bytes are transposed */
        return ((uint32_t)transpose_bits_8((val >>  0) & 0xFF) << 24) |
               ((uint32_t)transpose_bits_8((val >>  8) & 0xFF) << 16) |
               ((uint32_t)transpose_bits_8((val >> 16) & 0xFF) <<  8) |
               ((uint32_t)transpose_bits_8((val >> 24) & 0xFF) <<  0);
    case 3: /* Only bytes are transposed */
        return ((val & 0x000000FF) << 24) |
               ((val & 0x0000FF00) <<  8) |
               ((val & 0x00FF0000) >>  8) |
               ((val & 0xFF000000) >> 24);
    case 0:
    default:
        return val;
    }
}

static void kinetis_crc_update_byte(KinetisCrcState *s, uint8_t byte)
{
    bool is_32bit = (s->ctrl & CRC_CTRL_TCRC) != 0;

    if (is_32bit) {
        s->data ^= ((uint32_t)byte << 24);
        for (int i = 0; i < 8; i++) {
            if (s->data & 0x80000000U) {
                s->data = (s->data << 1) ^ s->gpoly;
            } else {
                s->data <<= 1;
            }
        }
    } else {
        uint16_t d16 = (uint16_t)s->data;
        uint16_t poly16 = (uint16_t)s->gpoly;
        d16 ^= ((uint16_t)byte << 8);
        for (int i = 0; i < 8; i++) {
            if (d16 & 0x8000U) {
                d16 = (d16 << 1) ^ poly16;
            } else {
                d16 <<= 1;
            }
        }
        s->data = (s->data & 0xFFFF0000U) | d16;
    }
}

static uint64_t kinetis_crc_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisCrcState *s = KINETIS_CRC(opaque);

    switch (offset) {
    case KINETIS_CRC_DATA:
    case 0x01:
    case 0x02:
    case 0x03: {
        uint32_t out = s->data;
        uint32_t totr = (s->ctrl & CRC_CTRL_TOTR_MASK) >> CRC_CTRL_TOTR_SHIFT;

        out = transpose_32(out, totr);
        if (s->ctrl & CRC_CTRL_FXOR) {
            out ^= 0xFFFFFFFFU;
        }

        if (size == 1) {
            return (out >> (8 * (offset & 3))) & 0xFF;
        } else if (size == 2) {
            return (out >> (8 * (offset & 2))) & 0xFFFF;
        }
        return out;
    }
    case KINETIS_CRC_GPOLY:
        return s->gpoly;
    case KINETIS_CRC_CTRL:
        return s->ctrl;
    default:
        return 0;
    }
}

static void kinetis_crc_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisCrcState *s = KINETIS_CRC(opaque);
    uint32_t val32 = value;

    switch (offset) {
    case KINETIS_CRC_DATA:
    case 0x01:
    case 0x02:
    case 0x03:
        if (s->ctrl & CRC_CTRL_WAS) {
            /* Seed Mode: Directly write into data register */
            uint32_t tot = (s->ctrl & CRC_CTRL_TOT_MASK) >> CRC_CTRL_TOT_SHIFT;
            uint32_t transposed = transpose_32(val32, tot);

            if (size == 4) {
                s->data = transposed;
            } else if (size == 2) {
                int shift = (offset & 2) * 8;
                s->data = (s->data & ~(0xFFFFU << shift)) | ((transposed & 0xFFFFU) << shift);
            } else {
                int shift = (offset & 3) * 8;
                s->data = (s->data & ~(0xFFU << shift)) | ((transposed & 0xFFU) << shift);
            }
        } else {
            /* Data Mode: Calculate CRC */
            uint32_t tot = (s->ctrl & CRC_CTRL_TOT_MASK) >> CRC_CTRL_TOT_SHIFT;
            uint32_t transposed = transpose_32(val32, tot);

            if (size == 4) {
                kinetis_crc_update_byte(s, (transposed >> 24) & 0xFF);
                kinetis_crc_update_byte(s, (transposed >> 16) & 0xFF);
                kinetis_crc_update_byte(s, (transposed >>  8) & 0xFF);
                kinetis_crc_update_byte(s, (transposed >>  0) & 0xFF);
            } else if (size == 2) {
                kinetis_crc_update_byte(s, (transposed >>  8) & 0xFF);
                kinetis_crc_update_byte(s, (transposed >>  0) & 0xFF);
            } else {
                kinetis_crc_update_byte(s, transposed & 0xFF);
            }
        }
        break;
    case KINETIS_CRC_GPOLY:
        s->gpoly = val32;
        break;
    case KINETIS_CRC_CTRL:
        s->ctrl = val32;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_crc_ops = {
    .read = kinetis_crc_read,
    .write = kinetis_crc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void kinetis_crc_reset(DeviceState *dev)
{
    KinetisCrcState *s = KINETIS_CRC(dev);

    s->data = 0xFFFFFFFFU;
    s->gpoly = 0x1021U; /* Default 16-bit CCITT poly */
    s->ctrl = 0;
}

static void kinetis_crc_init(Object *obj)
{
    KinetisCrcState *s = KINETIS_CRC(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->mmio, obj, &kinetis_crc_ops, s,
                          TYPE_KINETIS_CRC, 0x1000);
    sysbus_init_mmio(sbd, &s->mmio);
}

static const VMStateDescription vmstate_kinetis_crc = {
    .name = "kinetis-crc",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (VMStateField[]) {
        VMSTATE_UINT32(data, KinetisCrcState),
        VMSTATE_UINT32(gpoly, KinetisCrcState),
        VMSTATE_UINT32(ctrl, KinetisCrcState),
        VMSTATE_END_OF_LIST()
    }
};

static void kinetis_crc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, kinetis_crc_reset);
    dc->vmsd = &vmstate_kinetis_crc;
    dc->desc = "NXP Kinetis Hardware CRC Engine";
}

static const TypeInfo kinetis_crc_info = {
    .name          = TYPE_KINETIS_CRC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisCrcState),
    .instance_init = kinetis_crc_init,
    .class_init    = kinetis_crc_class_init,
};

static void kinetis_crypto_register_types(void)
{
    type_register_static(&kinetis_rnga_info);
    type_register_static(&kinetis_crc_info);
}

type_init(kinetis_crypto_register_types)
