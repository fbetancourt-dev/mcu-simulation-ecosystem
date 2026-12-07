/*
 * Microchip ATSAME70 True Random Number Generator (TRNG) &
 * Advanced Encryption Standard (AES) Hardware Accelerators
 *
 * Datasheet: SAM E70/S70/V70/V71 Family Data Sheet (DS60001527)
 * Chapter 42: Advanced Encryption Standard (AES)
 * Chapter 44: True Random Number Generator (TRNG)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/core/sysbus.h"
#include "hw/core/irq.h"
#include "hw/arm/sam_crypto.h"
#include "crypto/aes.h"
#include "qemu/timer.h"
#include "qom/object.h"

/* ========================================================================== */
/* Compact AES-128 Implementation for Silicon Accuracy                        */
/* ========================================================================== */


/* ========================================================================== */
/* True Random Number Generator (TRNG @ 0x40070000)                           */
/* ========================================================================== */

static uint64_t sam_trng_read(void *opaque, hwaddr offset, unsigned size)
{
    SamTRNGState *s = opaque;

    switch (offset) {
    case 0x00: /* TRNG_CR is Write-Only per DS60001527D §44.5.1 */
        return 0;
    case 0x18:
        return s->imr;
    case 0x1C: {
        /* Silicon Invariant DS60001527: Reading TRNG_ISR atomically clears DATRDY */
        uint32_t val = s->isr;
        s->isr &= ~0x01;
        qemu_set_irq(s->irq, (s->imr & s->isr) != 0);
        return val;
    }
    case 0x50: {
        /* Silicon Invariant: When TRNG is disabled (CR.ENABLE=0), ODATA returns 0 */
        if (!s->cr) {
            return 0;
        }
        /* Advance PRNG entropy and re-assert DATRDY */
        uint32_t val = s->odata;
        uint32_t x = s->rng_state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        if (x == 0) x = 0x5A5AA5A5;
        s->rng_state = x;
        s->odata = x;
        s->isr |= 0x01; /* Next random word ready */
        qemu_set_irq(s->irq, (s->imr & s->isr) ? 1 : 0);
        return val;
    }
    case 0xFC: /* TRNG_VERSION */
        return 0x00000101U;
    default:
        return 0;
    }
}

static void sam_trng_write(void *opaque, hwaddr offset, uint64_t val64, unsigned size)
{
    SamTRNGState *s = opaque;
    uint32_t val = (uint32_t)val64;

    switch (offset) {
    case 0x00: /* TRNG_CR */
        if ((val & 0xFFFFFF00) == 0x524E4700) { /* Key == "RNG" */
            if (val & 0x01) {
                s->cr = 1;
                s->rng_state = 0x9E3779B9 ^ (uint32_t)qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                s->odata = s->rng_state;
                s->isr |= 0x01; /* DATRDY = 1 */
                qemu_set_irq(s->irq, (s->imr & s->isr) != 0);
            } else {
                s->cr = 0;
                s->isr &= ~0x01;
                qemu_set_irq(s->irq, 0);
            }
        }
        break;
    case 0x10: /* TRNG_IER */
        s->imr |= (val & 0x01);
        qemu_set_irq(s->irq, (s->imr & s->isr) != 0);
        break;
    case 0x14: /* TRNG_IDR */
        s->imr &= ~(val & 0x01);
        qemu_set_irq(s->irq, (s->imr & s->isr) != 0);
        break;
    default:
        break;
    }
}

static const MemoryRegionOps sam_trng_ops = {
    .read = sam_trng_read,
    .write = sam_trng_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

static void sam_trng_reset(DeviceState *dev)
{
    SamTRNGState *s = SAM_TRNG(dev);
    s->cr = 0;
    s->imr = 0;
    s->isr = 0;
    s->odata = 0;
    s->rng_state = 0x12345678;
    qemu_set_irq(s->irq, 0);
}

static void sam_trng_init(Object *obj)
{
    SamTRNGState *s = SAM_TRNG(obj);
    memory_region_init_io(&s->iomem, obj, &sam_trng_ops, s, "sam-trng", 0x100);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->iomem);
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq);
}

static void sam_trng_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, sam_trng_reset);
}

static const TypeInfo sam_trng_info = {
    .name          = TYPE_SAM_TRNG,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamTRNGState),
    .instance_init = sam_trng_init,
    .class_init    = sam_trng_class_init,
};

/* ========================================================================== */
/* Advanced Encryption Standard (AES @ 0x4006C000)                            */
/* ========================================================================== */

static void sam_aes_perform_encryption(SamAESState *s)
{
    uint32_t keysize_code = (s->mr >> 10) & 0x03U;
    int key_bits = (keysize_code == 1) ? 192 : ((keysize_code == 2) ? 256 : 128);
    int key_words = key_bits / 32;
    bool encrypt = (s->mr & 0x01U) != 0;
    uint32_t opmod = (s->mr >> 12) & 0x07U;

    uint8_t key_bytes[32] = {0};
    uint8_t in_bytes[16];
    uint8_t iv_bytes[16];
    uint8_t out_bytes[16];
    AES_KEY aes_key;

    for (int i = 0; i < key_words; i++) {
        uint32_t k = s->key[i];
        key_bytes[i * 4 + 0] = (uint8_t)(k & 0xFF);
        key_bytes[i * 4 + 1] = (uint8_t)((k >> 8) & 0xFF);
        key_bytes[i * 4 + 2] = (uint8_t)((k >> 16) & 0xFF);
        key_bytes[i * 4 + 3] = (uint8_t)((k >> 24) & 0xFF);
    }
    for (int i = 0; i < 4; i++) {
        uint32_t d = s->idatar[i];
        in_bytes[i * 4 + 0] = (uint8_t)(d & 0xFF);
        in_bytes[i * 4 + 1] = (uint8_t)((d >> 8) & 0xFF);
        in_bytes[i * 4 + 2] = (uint8_t)((d >> 16) & 0xFF);
        in_bytes[i * 4 + 3] = (uint8_t)((d >> 24) & 0xFF);

        uint32_t iv = s->ivr[i];
        iv_bytes[i * 4 + 0] = (uint8_t)(iv & 0xFF);
        iv_bytes[i * 4 + 1] = (uint8_t)((iv >> 8) & 0xFF);
        iv_bytes[i * 4 + 2] = (uint8_t)((iv >> 16) & 0xFF);
        iv_bytes[i * 4 + 3] = (uint8_t)((iv >> 24) & 0xFF);
    }

    if (opmod == 2 || opmod == 3 || opmod == 4) { /* OFB (2), CFB (3), CTR (4) */
        uint8_t keystream[16];
        AES_set_encrypt_key(key_bytes, key_bits, &aes_key);
        AES_encrypt(iv_bytes, keystream, &aes_key);
        for (int i = 0; i < 16; i++) {
            out_bytes[i] = in_bytes[i] ^ keystream[i];
        }
        if (opmod == 2) { /* OFB chains keystream */
            memcpy(iv_bytes, keystream, 16);
        } else if (opmod == 3) { /* CFB-128 chains ciphertext */
            memcpy(iv_bytes, encrypt ? out_bytes : in_bytes, 16);
        } else { /* CTR increments 128-bit counter */
            for (int b = 15; b >= 0; b--) {
                if (++iv_bytes[b] != 0) {
                    break;
                }
            }
        }
        for (int i = 0; i < 4; i++) {
            s->ivr[i] = (uint32_t)iv_bytes[i * 4 + 0] |
                         ((uint32_t)iv_bytes[i * 4 + 1] << 8) |
                         ((uint32_t)iv_bytes[i * 4 + 2] << 16) |
                         ((uint32_t)iv_bytes[i * 4 + 3] << 24);
        }
    } else if (opmod == 1) { /* CBC */
        if (encrypt) {
            uint8_t xored[16];
            for (int i = 0; i < 16; i++) {
                xored[i] = in_bytes[i] ^ iv_bytes[i];
            }
            AES_set_encrypt_key(key_bytes, key_bits, &aes_key);
            AES_encrypt(xored, out_bytes, &aes_key);
            for (int i = 0; i < 4; i++) {
                s->ivr[i] = (uint32_t)out_bytes[i * 4 + 0] |
                            ((uint32_t)out_bytes[i * 4 + 1] << 8) |
                            ((uint32_t)out_bytes[i * 4 + 2] << 16) |
                            ((uint32_t)out_bytes[i * 4 + 3] << 24);
            }
        } else {
            AES_set_decrypt_key(key_bytes, key_bits, &aes_key);
            AES_decrypt(in_bytes, out_bytes, &aes_key);
            for (int i = 0; i < 16; i++) {
                out_bytes[i] ^= iv_bytes[i];
            }
            for (int i = 0; i < 4; i++) {
                s->ivr[i] = s->idatar[i];
            }
        }
    } else { /* ECB (0) */
        if (encrypt) {
            AES_set_encrypt_key(key_bytes, key_bits, &aes_key);
            AES_encrypt(in_bytes, out_bytes, &aes_key);
        } else {
            AES_set_decrypt_key(key_bytes, key_bits, &aes_key);
            AES_decrypt(in_bytes, out_bytes, &aes_key);
        }
    }

    for (int i = 0; i < 4; i++) {
        s->odatar[i] = (uint32_t)out_bytes[i * 4 + 0] |
                       ((uint32_t)out_bytes[i * 4 + 1] << 8) |
                       ((uint32_t)out_bytes[i * 4 + 2] << 16) |
                       ((uint32_t)out_bytes[i * 4 + 3] << 24);
    }

    s->output_valid = true;
    s->isr |= 0x01; /* DATRDY = 1 */
    qemu_set_irq(s->irq, (s->imr & s->isr) ? 1 : 0);
}

static uint64_t sam_aes_read(void *opaque, hwaddr offset, unsigned size)
{
    SamAESState *s = opaque;

    if (offset >= 0x50 && offset <= 0x5C) {
        int idx = (offset - 0x50) >> 2;
        if (idx >= 0 && idx < 4) {
            /*
             * DS60001527 §57.4.3.1.1 & §57.5.6: Reading ODATAR before any
             * completed output (during processing / before start) sets URAD.
             * With LOD=0, reading any ODATARx clears DATRDY while keeping all
             * 4 output words readable.
             */
            if (!s->output_valid) {
                s->isr |= (1U << 8) | (1U << 12); /* URAD=1, URAT=1 */
                qemu_set_irq(s->irq, (s->imr & s->isr) ? 1 : 0);
                return 0;
            }
            uint32_t val = s->odatar[idx];
            if (!(s->mr & (1U << 15))) { /* LOD == 0 */
                s->isr &= ~0x01; /* Clear DATRDY on output read */
                qemu_set_irq(s->irq, (s->imr & s->isr) ? 1 : 0);
            }
            return val;
        }
    }

    if (offset == 0x00 || (offset >= 0x20 && offset <= 0x3C) ||
        (offset >= 0x40 && offset <= 0x4C) || (offset >= 0x60 && offset <= 0x6C)) {
        s->isr |= (1U << 8); /* URAD=1, URAT=0 (WO read) */
        qemu_set_irq(s->irq, (s->imr & s->isr) ? 1 : 0);
        return 0;
    }
    if (offset >= 0x78 && offset <= 0x84) {
        return s->ghashr[(offset - 0x78) >> 2];
    }
    if (offset >= 0x88 && offset <= 0x94) {
        return s->tagr[(offset - 0x88) >> 2];
    }
    if (offset >= 0x9C && offset <= 0xA8) {
        return s->gcmhr[(offset - 0x9C) >> 2];
    }

    switch (offset) {
    case 0x04:
        return s->mr;
    case 0x18:
        return s->imr;
    case 0x1C:
        return s->isr;
    case 0x70:
        return s->aadlenr;
    case 0x74:
        return s->clenr;
    case 0x98:
        return s->ctrr;
    case 0xB0: /* AES_EMR */
        return s->emr;
    case 0xFC: /* AES_VERSION */
        return 0x00000210U;
    default:
        return 0;
    }
}

static void sam_aes_write(void *opaque, hwaddr offset, uint64_t val64, unsigned size)
{
    SamAESState *s = opaque;
    uint32_t val = (uint32_t)val64;

    if (offset >= 0x20 && offset <= 0x3C) {
        int idx = (offset - 0x20) >> 2;
        if (idx >= 0 && idx < 8) {
            s->key[idx] = val;
        }
        return;
    }

    if (offset >= 0x40 && offset <= 0x4C) {
        int idx = (offset - 0x40) >> 2;
        if (idx >= 0 && idx < 4) {
            uint32_t smod = (s->mr >> 8) & 0x03U;
            if (smod == 2U && idx == 0) {
                s->idatar[s->smod2_idx++] = val;
                if (s->smod2_idx >= 4U) {
                    s->smod2_idx = 0;
                    sam_aes_perform_encryption(s);
                }
                return;
            }
            s->idatar[idx] = val;
            if (smod == 1U && idx == 3) {
                sam_aes_perform_encryption(s);
            }
        }
        return;
    }

    if (offset >= 0x60 && offset <= 0x6C) {
        int idx = (offset - 0x60) >> 2;
        if (idx >= 0 && idx < 4) {
            s->ivr[idx] = val;
        }
        return;
    }

    if (offset >= 0x78 && offset <= 0x84) {
        s->ghashr[(offset - 0x78) >> 2] = val;
        return;
    }
    if (offset >= 0x9C && offset <= 0xA8) {
        s->gcmhr[(offset - 0x9C) >> 2] = val;
        return;
    }

    switch (offset) {
    case 0x00: /* AES_CR */
        if (val & (1U << 8)) { /* SWRST (Bit 8 per DS60001527 §42.7.1) */
            s->isr = 0;
            s->smod2_idx = 0;
            s->output_valid = false;
            s->imr = 0;
            s->mr = 0;
            s->emr = 0;
            s->aadlenr = 0;
            s->clenr = 0;
            s->ctrr = 0;
            memset(s->idatar, 0, sizeof(s->idatar));
            memset(s->odatar, 0, sizeof(s->odatar));
            memset(s->key, 0, sizeof(s->key));
            memset(s->ivr, 0, sizeof(s->ivr));
            memset(s->ghashr, 0, sizeof(s->ghashr));
            memset(s->tagr, 0, sizeof(s->tagr));
            memset(s->gcmhr, 0, sizeof(s->gcmhr));
            qemu_set_irq(s->irq, 0);
        }
        if (val & 0x01) { /* START (Bit 0 per DS60001527 §42.7.1) */
            sam_aes_perform_encryption(s);
        }
        break;
    case 0x04: /* AES_MR */
        s->mr = val & 0x0007FFFBU;
        break;
    case 0x10: /* AES_IER */
        s->imr |= (val & 0x00010101U); /* DATRDY (0), URAD (8), TAGRDY (16) */
        qemu_set_irq(s->irq, (s->imr & s->isr) ? 1 : 0);
        break;
    case 0x14: /* AES_IDR */
        s->imr &= ~(val & 0x00010101U);
        qemu_set_irq(s->irq, (s->imr & s->isr) ? 1 : 0);
        break;
    case 0x70: /* AES_AADLENR */
        s->aadlenr = val;
        break;
    case 0x74: /* AES_CLENR */
        s->clenr = val;
        break;
    case 0xB0: /* AES_EMR */
        s->emr = val & 0x00FFFFB3U;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps sam_aes_ops = {
    .read = sam_aes_read,
    .write = sam_aes_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

static void sam_aes_reset(DeviceState *dev)
{
    SamAESState *s = SAM_AES(dev);
    s->cr = 0;
    s->mr = 0;
    s->emr = 0;
    s->imr = 0;
    s->isr = 0;
    s->smod2_idx = 0;
    s->output_valid = false;
    s->aadlenr = 0;
    s->clenr = 0;
    s->ctrr = 0;
    memset(s->key, 0, sizeof(s->key));
    memset(s->idatar, 0, sizeof(s->idatar));
    memset(s->odatar, 0, sizeof(s->odatar));
    memset(s->ivr, 0, sizeof(s->ivr));
    memset(s->ghashr, 0, sizeof(s->ghashr));
    memset(s->tagr, 0, sizeof(s->tagr));
    memset(s->gcmhr, 0, sizeof(s->gcmhr));
    qemu_set_irq(s->irq, 0);
}

static void sam_aes_init(Object *obj)
{
    SamAESState *s = SAM_AES(obj);
    memory_region_init_io(&s->iomem, obj, &sam_aes_ops, s, "sam-aes", 0x100);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->iomem);
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq);
}

static void sam_aes_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, sam_aes_reset);
}

static const TypeInfo sam_aes_info = {
    .name          = TYPE_SAM_AES,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamAESState),
    .instance_init = sam_aes_init,
    .class_init    = sam_aes_class_init,
};

static void sam_crypto_register_types(void)
{
    type_register_static(&sam_trng_info);
    type_register_static(&sam_aes_info);
}

type_init(sam_crypto_register_types)
