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

static const uint8_t sbox[256] = {
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76,
    0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0,
    0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
    0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75,
    0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84,
    0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
    0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8,
    0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5, 0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2,
    0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
    0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb,
    0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79,
    0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
    0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a,
    0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e,
    0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16
};

static const uint8_t rcon[11] = {
    0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1b, 0x36
};

static uint8_t gmul(uint8_t a, uint8_t b)
{
    uint8_t p = 0;
    for (int i = 0; i < 8; i++) {
        if (b & 1) p ^= a;
        uint8_t hi_bit = (a & 0x80);
        a <<= 1;
        if (hi_bit) a ^= 0x1b;
        b >>= 1;
    }
    return p;
}

static void aes128_key_expansion(const uint8_t *key, uint8_t round_keys[176])
{
    memcpy(round_keys, key, 16);
    int bytes_generated = 16;
    int rcon_idx = 1;
    uint8_t temp[4];

    while (bytes_generated < 176) {
        for (int i = 0; i < 4; i++) {
            temp[i] = round_keys[bytes_generated - 4 + i];
        }
        if (bytes_generated % 16 == 0) {
            uint8_t k = temp[0];
            temp[0] = sbox[temp[1]] ^ rcon[rcon_idx++];
            temp[1] = sbox[temp[2]];
            temp[2] = sbox[temp[3]];
            temp[3] = sbox[k];
        }
        for (int i = 0; i < 4; i++) {
            round_keys[bytes_generated] = round_keys[bytes_generated - 16] ^ temp[i];
            bytes_generated++;
        }
    }
}

static void aes128_encrypt_block(const uint8_t round_keys[176], const uint8_t in[16], uint8_t out[16])
{
    uint8_t state[16];
    memcpy(state, in, 16);

    /* Round 0: AddRoundKey */
    for (int i = 0; i < 16; i++) state[i] ^= round_keys[i];

    /* Rounds 1 to 9 */
    for (int r = 1; r < 10; r++) {
        /* SubBytes */
        for (int i = 0; i < 16; i++) state[i] = sbox[state[i]];

        /* ShiftRows */
        uint8_t t;
        t = state[1]; state[1] = state[5]; state[5] = state[9]; state[9] = state[13]; state[13] = t;
        t = state[2]; state[2] = state[10]; state[10] = t;
        t = state[6]; state[6] = state[14]; state[14] = t;
        t = state[15]; state[15] = state[11]; state[11] = state[7]; state[7] = state[3]; state[3] = t;

        /* MixColumns */
        for (int c = 0; c < 4; c++) {
            int idx = c * 4;
            uint8_t a = state[idx];
            uint8_t b = state[idx + 1];
            uint8_t d = state[idx + 2];
            uint8_t e = state[idx + 3];
            state[idx]     = gmul(a, 2) ^ gmul(b, 3) ^ d ^ e;
            state[idx + 1] = a ^ gmul(b, 2) ^ gmul(d, 3) ^ e;
            state[idx + 2] = a ^ b ^ gmul(d, 2) ^ gmul(e, 3);
            state[idx + 3] = gmul(a, 3) ^ b ^ d ^ gmul(e, 2);
        }

        /* AddRoundKey */
        for (int i = 0; i < 16; i++) state[i] ^= round_keys[r * 16 + i];
    }

    /* Round 10 */
    for (int i = 0; i < 16; i++) state[i] = sbox[state[i]];
    uint8_t t;
    t = state[1]; state[1] = state[5]; state[5] = state[9]; state[9] = state[13]; state[13] = t;
    t = state[2]; state[2] = state[10]; state[10] = t;
    t = state[6]; state[6] = state[14]; state[14] = t;
    t = state[15]; state[15] = state[11]; state[11] = state[7]; state[7] = state[3]; state[3] = t;
    for (int i = 0; i < 16; i++) state[i] ^= round_keys[160 + i];

    memcpy(out, state, 16);
}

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

    if (opmod == 4) { /* CTR: forward encrypt counter block & XOR */
        uint8_t keystream[16];
        AES_set_encrypt_key(key_bytes, key_bits, &aes_key);
        AES_encrypt(iv_bytes, keystream, &aes_key);
        for (int i = 0; i < 16; i++) {
            out_bytes[i] = in_bytes[i] ^ keystream[i];
        }
        for (int b = 15; b >= 0; b--) {
            if (++iv_bytes[b] != 0) {
                break;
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

    switch (offset) {
    case 0x04:
        return s->mr;
    case 0x18:
        return s->imr;
    case 0x1C:
        return s->isr;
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

    switch (offset) {
    case 0x00: /* AES_CR */
        if (val & (1U << 8)) { /* SWRST (Bit 8 per DS60001527 §42.7.1) */
            s->isr = 0;
            s->smod2_idx = 0;
            s->output_valid = false;
            s->imr = 0;
            s->mr = 0;
            memset(s->idatar, 0, sizeof(s->idatar));
            memset(s->odatar, 0, sizeof(s->odatar));
            memset(s->key, 0, sizeof(s->key));
            memset(s->ivr, 0, sizeof(s->ivr));
            qemu_set_irq(s->irq, 0);
        }
        if (val & 0x01) { /* START (Bit 0 per DS60001527 §42.7.1) */
            sam_aes_perform_encryption(s);
        }
        break;
    case 0x04: /* AES_MR */
        s->mr = val;
        break;
    case 0x10: /* AES_IER */
        s->imr |= (val & 0x0101); /* DATRDY (bit 0) and URAD (bit 8) */
        qemu_set_irq(s->irq, (s->imr & s->isr) ? 1 : 0);
        break;
    case 0x14: /* AES_IDR */
        s->imr &= ~(val & 0x0101);
        qemu_set_irq(s->irq, (s->imr & s->isr) ? 1 : 0);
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
    s->imr = 0;
    s->isr = 0;
    s->smod2_idx = 0;
    s->output_valid = false;
    memset(s->key, 0, sizeof(s->key));
    memset(s->idatar, 0, sizeof(s->idatar));
    memset(s->odatar, 0, sizeof(s->odatar));
    memset(s->ivr, 0, sizeof(s->ivr));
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
