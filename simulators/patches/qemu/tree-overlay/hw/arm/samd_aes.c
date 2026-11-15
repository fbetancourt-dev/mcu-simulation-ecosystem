/*
 * Microchip SAMD51 / PIC32CX Advanced Encryption Standard (AES) Controller
 *
 * Datasheet: Microchip SAMD51 Family Data Sheet DS60001507 §38
 * Datasheet: Microchip PIC32CX-SG41 Family Data Sheet DS60001715
 *
 * Copyright (c) 2026 Francisco Betancourt / Antigravity
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_aes.h"
#include "hw/core/irq.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "migration/vmstate.h"

/* Register Offsets */
#define REG_CTRLA       0x00
#define REG_CTRLB       0x04
#define REG_INTENCLR    0x05
#define REG_INTENSET    0x06
#define REG_INTFLAG     0x07
#define REG_DATABUFPTR  0x08
#define REG_DBGCTRL     0x09
#define REG_KEYWORD0    0x0C
#define REG_KEYWORD7    0x28
#define REG_INDATA      0x38
#define REG_INTVECTV0   0x3C
#define REG_INTVECTV3   0x48
#define REG_HASHKEY0    0x5C
#define REG_HASHKEY3    0x68
#define REG_GHASH0      0x6C
#define REG_GHASH3      0x78
#define REG_CIPLEN      0x80
#define REG_RANDSEED    0x84

/* CTRLA Bits */
#define CTRLA_SWRST         (1U << 0)
#define CTRLA_ENABLE        (1U << 1)
#define CTRLA_AESMODE_SHIFT 2
#define CTRLA_AESMODE_MASK  (0x7U << CTRLA_AESMODE_SHIFT)
#define CTRLA_KEYSIZE_SHIFT 8
#define CTRLA_KEYSIZE_MASK  (0x3U << CTRLA_KEYSIZE_SHIFT)
#define CTRLA_CIPHER        (1U << 10)
#define CTRLA_STARTMODE     (1U << 11)

/* CTRLB Bits */
#define CTRLB_START         (1U << 0)
#define CTRLB_NEWMSG        (1U << 1)
#define CTRLB_EOM           (1U << 2)
#define CTRLB_GFMUL         (1U << 3)

/* INT Bits */
#define INT_ENCCMP          (1U << 0)
#define INT_GFMCMP          (1U << 1)

static void samd_aes_update_irq(SamdAESState *s)
{
    bool level = (s->intflag & s->intenset) != 0;
    qemu_set_irq(s->irq, level ? 1 : 0);
}

/* Galois Field GF(2^128) Multiplication per NIST SP 800-38D */
static void gf128_mul(uint32_t *dst_ghash, const uint32_t *hkey)
{
    uint8_t X[16], Y[16], Z[16] = {0}, V[16];
    int i, j;

    /* Pack 32-bit big-endian words into bytes */
    for (i = 0; i < 4; i++) {
        uint32_t gx = dst_ghash[i];
        uint32_t hy = hkey[i];
        X[i * 4 + 0] = (gx >> 24) & 0xFF;
        X[i * 4 + 1] = (gx >> 16) & 0xFF;
        X[i * 4 + 2] = (gx >> 8) & 0xFF;
        X[i * 4 + 3] = gx & 0xFF;

        Y[i * 4 + 0] = (hy >> 24) & 0xFF;
        Y[i * 4 + 1] = (hy >> 16) & 0xFF;
        Y[i * 4 + 2] = (hy >> 8) & 0xFF;
        Y[i * 4 + 3] = hy & 0xFF;
    }

    memcpy(V, Y, 16);

    for (i = 0; i < 128; i++) {
        if ((X[i / 8] >> (7 - (i % 8))) & 1) {
            for (j = 0; j < 16; j++) {
                Z[j] ^= V[j];
            }
        }
        bool lsb = (V[15] & 1) != 0;
        /* Right shift V by 1 bit */
        for (j = 15; j > 0; j--) {
            V[j] = (V[j] >> 1) | ((V[j - 1] & 1) << 7);
        }
        V[0] >>= 1;
        if (lsb) {
            V[0] ^= 0xE1; /* NIST GCM reduction polynomial byte */
        }
    }

    /* Unpack back to 32-bit words */
    for (i = 0; i < 4; i++) {
        dst_ghash[i] = ((uint32_t)Z[i * 4 + 0] << 24) |
                       ((uint32_t)Z[i * 4 + 1] << 16) |
                       ((uint32_t)Z[i * 4 + 2] << 8)  |
                       ((uint32_t)Z[i * 4 + 3]);
    }
}

static void samd_aes_process_block(SamdAESState *s)
{
    AES_KEY key;
    uint8_t key_bytes[32];
    uint8_t block_in[16];
    uint8_t block_out[16];
    int key_bits = 128;
    int aes_mode = (s->ctrla & CTRLA_AESMODE_MASK) >> CTRLA_AESMODE_SHIFT;
    int key_size_sel = (s->ctrla & CTRLA_KEYSIZE_MASK) >> CTRLA_KEYSIZE_SHIFT;
    bool is_encrypt = (s->ctrla & CTRLA_CIPHER) != 0;
    int i;

    switch (key_size_sel) {
    case 0: key_bits = 128; break;
    case 1: key_bits = 192; break;
    case 2: key_bits = 256; break;
    default: key_bits = 128; break;
    }

    /* Serialize key words (Host endian to byte array) */
    for (i = 0; i < key_bits / 32; i++) {
        uint32_t kw = s->keyword[i];
        key_bytes[i * 4 + 0] = (kw >> 24) & 0xFF;
        key_bytes[i * 4 + 1] = (kw >> 16) & 0xFF;
        key_bytes[i * 4 + 2] = (kw >> 8) & 0xFF;
        key_bytes[i * 4 + 3] = kw & 0xFF;
    }

    /* Serialize input data block */
    for (i = 0; i < 4; i++) {
        uint32_t iw = s->in_data[i];
        block_in[i * 4 + 0] = (iw >> 24) & 0xFF;
        block_in[i * 4 + 1] = (iw >> 16) & 0xFF;
        block_in[i * 4 + 2] = (iw >> 8) & 0xFF;
        block_in[i * 4 + 3] = iw & 0xFF;
    }

    /* CBC Input Mode Vector XOR */
    if (aes_mode == 1 && is_encrypt) {
        for (i = 0; i < 4; i++) {
            uint32_t iv = s->intvectv[i];
            block_in[i * 4 + 0] ^= (iv >> 24) & 0xFF;
            block_in[i * 4 + 1] ^= (iv >> 16) & 0xFF;
            block_in[i * 4 + 2] ^= (iv >> 8) & 0xFF;
            block_in[i * 4 + 3] ^= iv & 0xFF;
        }
    }

    /* CTR Mode: encrypt counter block */
    if (aes_mode == 4) {
        uint8_t ctr_blk[16];
        for (i = 0; i < 4; i++) {
            uint32_t iv = s->intvectv[i];
            ctr_blk[i * 4 + 0] = (iv >> 24) & 0xFF;
            ctr_blk[i * 4 + 1] = (iv >> 16) & 0xFF;
            ctr_blk[i * 4 + 2] = (iv >> 8) & 0xFF;
            ctr_blk[i * 4 + 3] = iv & 0xFF;
        }
        AES_set_encrypt_key(key_bytes, key_bits, &key);
        AES_encrypt(ctr_blk, block_out, &key);
        for (i = 0; i < 16; i++) {
            block_out[i] ^= block_in[i];
        }
        /* Increment 128-bit counter */
        s->intvectv[3]++;
        if (s->intvectv[3] == 0) {
            s->intvectv[2]++;
        }
    } else if (is_encrypt) {
        AES_set_encrypt_key(key_bytes, key_bits, &key);
        AES_encrypt(block_in, block_out, &key);
        if (aes_mode == 1) {
            /* Update IV with ciphertext for next CBC block */
            for (i = 0; i < 4; i++) {
                s->intvectv[i] = ((uint32_t)block_out[i * 4 + 0] << 24) |
                                 ((uint32_t)block_out[i * 4 + 1] << 16) |
                                 ((uint32_t)block_out[i * 4 + 2] << 8)  |
                                 ((uint32_t)block_out[i * 4 + 3]);
            }
        }
    } else {
        AES_set_decrypt_key(key_bytes, key_bits, &key);
        AES_decrypt(block_in, block_out, &key);
        if (aes_mode == 1) {
            /* CBC Decrypt: XOR with previous IV, then update IV */
            for (i = 0; i < 4; i++) {
                uint32_t iv = s->intvectv[i];
                block_out[i * 4 + 0] ^= (iv >> 24) & 0xFF;
                block_out[i * 4 + 1] ^= (iv >> 16) & 0xFF;
                block_out[i * 4 + 2] ^= (iv >> 8) & 0xFF;
                block_out[i * 4 + 3] ^= iv & 0xFF;

                s->intvectv[i] = s->in_data[i];
            }
        }
    }

    /* Store to output buffer */
    for (i = 0; i < 4; i++) {
        s->out_data[i] = ((uint32_t)block_out[i * 4 + 0] << 24) |
                         ((uint32_t)block_out[i * 4 + 1] << 16) |
                         ((uint32_t)block_out[i * 4 + 2] << 8)  |
                         ((uint32_t)block_out[i * 4 + 3]);
    }

    /* Assert Encryption Complete flag */
    s->intflag |= INT_ENCCMP;
    samd_aes_update_irq(s);
}

static uint64_t samd_aes_read(void *opaque, hwaddr offset, unsigned size)
{
    SamdAESState *s = opaque;

    switch (offset) {
    case REG_CTRLA:
        return s->ctrla;
    case REG_CTRLB:
        return s->ctrlb;
    case REG_INTENCLR:
    case REG_INTENSET:
        return s->intenset;
    case REG_INTFLAG:
        return s->intflag;
    case REG_DATABUFPTR:
        return s->indataptr;
    case REG_DBGCTRL:
        return s->dbgctrl;
    case REG_INDATA: {
        uint32_t val = s->out_data[s->indataptr];
        s->indataptr = (s->indataptr + 1) & 3;
        return val;
    }
    case REG_HASHKEY0 ... REG_HASHKEY3: {
        int idx = (offset - REG_HASHKEY0) / 4;
        return s->hashkey[idx];
    }
    case REG_GHASH0 ... REG_GHASH3: {
        int idx = (offset - REG_GHASH0) / 4;
        return s->ghash[idx];
    }
    case REG_CIPLEN:
        return s->ciplen;
    case REG_RANDSEED:
        return s->randseed;

    /*
     * Key Leakage Prevention (Microchip Silicon Contract):
     * KEYWORD[0..7] and INTVECTV[0..3] are strictly Write-Only.
     * Direct software reads return 0x00000000.
     */
    case REG_KEYWORD0 ... REG_KEYWORD7:
    case REG_INTVECTV0 ... REG_INTVECTV3:
        return 0;

    default:
        return 0;
    }
}

static void samd_aes_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    SamdAESState *s = opaque;
    uint32_t val32 = (uint32_t)val;

    switch (offset) {
    case REG_CTRLA:
        if (val32 & CTRLA_SWRST) {
            /* Software Reset */
            s->ctrla = 0;
            s->ctrlb = 0;
            s->intenset = 0;
            s->intflag = 0;
            s->indataptr = 0;
            s->dbgctrl = 0;
            memset(s->keyword, 0, sizeof(s->keyword));
            memset(s->intvectv, 0, sizeof(s->intvectv));
            memset(s->hashkey, 0, sizeof(s->hashkey));
            memset(s->ghash, 0, sizeof(s->ghash));
            memset(s->in_data, 0, sizeof(s->in_data));
            memset(s->out_data, 0, sizeof(s->out_data));
            samd_aes_update_irq(s);
            return;
        }

        /*
         * Enable-Protection (Microchip Silicon Contract DS60001507 §38.6.2):
         * When ENABLE=1, all configuration bits (AESMODE, KEYSIZE, CIPHER, STARTMODE)
         * are write-locked and rejected by hardware.
         */
        if (s->ctrla & CTRLA_ENABLE) {
            if (!(val32 & CTRLA_ENABLE)) {
                /* Disabling module */
                s->ctrla &= ~CTRLA_ENABLE;
                s->indataptr = 0;
            }
            return;
        }

        /* Module is disabled: accept configuration */
        s->ctrla = val32 & 0x000FFFFF;
        break;

    case REG_CTRLB:
        if (!(s->ctrla & CTRLA_ENABLE)) {
            /* Discard writes if disabled */
            return;
        }
        s->ctrlb = (uint8_t)val32;
        if (s->ctrlb & CTRLB_GFMUL) {
            gf128_mul(s->ghash, s->hashkey);
            s->intflag |= INT_GFMCMP;
            s->ctrlb &= ~CTRLB_GFMUL;
            samd_aes_update_irq(s);
        }
        if (s->ctrlb & CTRLB_START) {
            samd_aes_process_block(s);
            s->ctrlb &= ~CTRLB_START;
        }
        break;

    case REG_INTENCLR:
        s->intenset &= ~(uint8_t)val32;
        samd_aes_update_irq(s);
        break;

    case REG_INTENSET:
        s->intenset |= (uint8_t)val32;
        samd_aes_update_irq(s);
        break;

    case REG_INTFLAG:
        /* Write-1-to-Clear (W1C) */
        s->intflag &= ~(uint8_t)val32;
        samd_aes_update_irq(s);
        break;

    case REG_DATABUFPTR:
        s->indataptr = (uint8_t)(val32 & 0x03);
        break;

    case REG_DBGCTRL:
        s->dbgctrl = (uint8_t)(val32 & 0x01);
        break;

    case REG_KEYWORD0 ... REG_KEYWORD7: {
        int idx = (offset - REG_KEYWORD0) / 4;
        s->keyword[idx] = val32;
        break;
    }

    case REG_INDATA:
        if (!(s->ctrla & CTRLA_ENABLE)) {
            /* Discard writes if disabled (NC-77 Invariant) */
            return;
        }
        s->in_data[s->indataptr] = val32;
        s->indataptr = (s->indataptr + 1) & 3;

        /* Auto-start mode: triggers after 4th word write */
        if (s->indataptr == 0 && (s->ctrla & CTRLA_STARTMODE)) {
            samd_aes_process_block(s);
        }
        break;

    case REG_INTVECTV0 ... REG_INTVECTV3: {
        int idx = (offset - REG_INTVECTV0) / 4;
        s->intvectv[idx] = val32;
        break;
    }

    case REG_HASHKEY0 ... REG_HASHKEY3: {
        int idx = (offset - REG_HASHKEY0) / 4;
        s->hashkey[idx] = val32;
        break;
    }

    case REG_GHASH0 ... REG_GHASH3: {
        int idx = (offset - REG_GHASH0) / 4;
        s->ghash[idx] = val32;
        break;
    }

    case REG_CIPLEN:
        s->ciplen = val32;
        break;

    case REG_RANDSEED:
        s->randseed = val32;
        break;

    default:
        break;
    }
}

static const MemoryRegionOps samd_aes_ops = {
    .read = samd_aes_read,
    .write = samd_aes_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void samd_aes_reset(DeviceState *dev)
{
    SamdAESState *s = SAMD_AES(dev);

    s->ctrla = 0;
    s->ctrlb = 0;
    s->intenset = 0;
    s->intflag = 0;
    s->indataptr = 0;
    s->dbgctrl = 0;
    memset(s->keyword, 0, sizeof(s->keyword));
    memset(s->intvectv, 0, sizeof(s->intvectv));
    memset(s->hashkey, 0, sizeof(s->hashkey));
    memset(s->ghash, 0, sizeof(s->ghash));
    memset(s->in_data, 0, sizeof(s->in_data));
    memset(s->out_data, 0, sizeof(s->out_data));
    qemu_set_irq(s->irq, 0);
}

static void samd_aes_init(Object *obj)
{
    SamdAESState *s = SAMD_AES(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &samd_aes_ops, s,
                          TYPE_SAMD_AES, SAMD_AES_REG_SIZE);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);
}

static const VMStateDescription vmstate_samd_aes = {
    .name = "samd-aes",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(ctrla, SamdAESState),
        VMSTATE_UINT8(ctrlb, SamdAESState),
        VMSTATE_UINT8(intenset, SamdAESState),
        VMSTATE_UINT8(intflag, SamdAESState),
        VMSTATE_UINT8(indataptr, SamdAESState),
        VMSTATE_UINT8(dbgctrl, SamdAESState),
        VMSTATE_UINT32_ARRAY(keyword, SamdAESState, 8),
        VMSTATE_UINT32_ARRAY(intvectv, SamdAESState, 4),
        VMSTATE_UINT32_ARRAY(hashkey, SamdAESState, 4),
        VMSTATE_UINT32_ARRAY(ghash, SamdAESState, 4),
        VMSTATE_UINT32(ciplen, SamdAESState),
        VMSTATE_UINT32(randseed, SamdAESState),
        VMSTATE_UINT32_ARRAY(in_data, SamdAESState, 4),
        VMSTATE_UINT32_ARRAY(out_data, SamdAESState, 4),
        VMSTATE_END_OF_LIST()
    }
};

static void samd_aes_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, samd_aes_reset);
    dc->vmsd = &vmstate_samd_aes;
    dc->desc = "Microchip SAMD51 / PIC32CX AES Controller";
}

static const TypeInfo samd_aes_info = {
    .name          = TYPE_SAMD_AES,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamdAESState),
    .instance_init = samd_aes_init,
    .class_init    = samd_aes_class_init,
};

static void samd_aes_register_types(void)
{
    type_register_static(&samd_aes_info);
}

type_init(samd_aes_register_types)
