/*
 * Microchip ATSAME70 Integrity Check Monitor (ICM)
 *
 * Datasheet: SAM E70/S70/V70/V71 Family Data Sheet (DS60001527)
 * Chapter 43: Integrity Check Monitor (ICM)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/core/sysbus.h"
#include "hw/core/irq.h"
#include "hw/arm/sam_icm.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "system/address-spaces.h"
#include "qom/object.h"
#include <glib.h>

#define MAX_REGIONS 4

/* Descriptor layout in system memory (16 bytes per region) */
typedef struct {
    uint32_t raddr; /* Region Start Address */
    uint32_t rcfg;  /* Region Configuration */
    uint32_t rctrl; /* Region Control (TRSIZE[15:0]) */
    uint32_t rnext; /* Next Descriptor Address */
} QEMU_PACKED SamICMDescriptor;

static void sam_icm_update_irq(SamICMState *s)
{
    bool level = (s->isr & s->imr) != 0;
    qemu_set_irq(s->irq, level ? 1 : 0);
}

static const uint32_t sha256_k[64] = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
    0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
    0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
    0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
    0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
    0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
};

static inline uint32_t icm_rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
static inline uint32_t icm_rotl(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }

static void sam_icm_raw_sha1(const uint8_t *data, uint32_t len, uint8_t out[20])
{
    uint32_t h[5] = {
        0x67452301U, 0xEFCDAB89U, 0x98BADCFEU, 0x10325476U, 0xC3D2E1F0U
    };
    uint32_t w[80];
    for (uint32_t off = 0; off + 64 <= len; off += 64) {
        const uint8_t *b = data + off;
        for (int i = 0; i < 16; i++) {
            w[i] = ((uint32_t)b[i * 4] << 24) | ((uint32_t)b[i * 4 + 1] << 16) |
                   ((uint32_t)b[i * 4 + 2] << 8) | (uint32_t)b[i * 4 + 3];
        }
        for (int i = 16; i < 80; i++) {
            w[i] = icm_rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }
        uint32_t a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            uint32_t f, k;
            if (i < 20) {
                f = (bb & c) | ((~bb) & d);
                k = 0x5A827999U;
            } else if (i < 40) {
                f = bb ^ c ^ d;
                k = 0x6ED9EBA1U;
            } else if (i < 60) {
                f = (bb & c) | (bb & d) | (c & d);
                k = 0x8F1BBCDCU;
            } else {
                f = bb ^ c ^ d;
                k = 0xCA62C1D6U;
            }
            uint32_t temp = icm_rotl(a, 5) + f + e + k + w[i];
            e = d; d = c; c = icm_rotl(bb, 30); bb = a; a = temp;
        }
        h[0] += a; h[1] += bb; h[2] += c; h[3] += d; h[4] += e;
    }
    for (int i = 0; i < 5; i++) {
        out[i * 4]     = (uint8_t)(h[i] >> 24);
        out[i * 4 + 1] = (uint8_t)(h[i] >> 16);
        out[i * 4 + 2] = (uint8_t)(h[i] >> 8);
        out[i * 4 + 3] = (uint8_t)h[i];
    }
}

static void sam_icm_raw_sha256(const uint8_t *data, uint32_t len, bool sha224, uint8_t out[32])
{
    uint32_t h[8] = {
        sha224 ? 0xc1059ed8U : 0x6a09e667U, sha224 ? 0x367cd507U : 0xbb67ae85U,
        sha224 ? 0x3070dd17U : 0x3c6ef372U, sha224 ? 0xf70e5939U : 0xa54ff53aU,
        sha224 ? 0xffc00b31U : 0x510e527fU, sha224 ? 0x68581511U : 0x9b05688cU,
        sha224 ? 0x64f98fa7U : 0x1f83d9abU, sha224 ? 0xbefa4fa4U : 0x5be0cd19U
    };
    uint32_t w[64];
    for (uint32_t off = 0; off + 64 <= len; off += 64) {
        for (int i = 0; i < 16; i++) {
            uint32_t b = off + i * 4;
            w[i] = ((uint32_t)data[b] << 24) | ((uint32_t)data[b + 1] << 16) |
                   ((uint32_t)data[b + 2] << 8) | data[b + 3];
        }
        for (int i = 16; i < 64; i++) {
            uint32_t s0 = icm_rotr(w[i - 15], 7) ^ icm_rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = icm_rotr(w[i - 2], 17) ^ icm_rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b0 = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; i++) {
            uint32_t S1 = icm_rotr(e, 6) ^ icm_rotr(e, 11) ^ icm_rotr(e, 25);
            uint32_t ch = (e & f) ^ (~e & g);
            uint32_t temp1 = hh + S1 + ch + sha256_k[i] + w[i];
            uint32_t S0 = icm_rotr(a, 2) ^ icm_rotr(a, 13) ^ icm_rotr(a, 22);
            uint32_t maj = (a & b0) ^ (a & c) ^ (b0 & c);
            uint32_t temp2 = S0 + maj;
            hh = g; g = f; f = e; e = d + temp1;
            d = c; c = b0; b0 = a; a = temp1 + temp2;
        }
        h[0] += a; h[1] += b0; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    for (int i = 0; i < 8; i++) {
        out[i * 4 + 0] = (uint8_t)(h[i] >> 24);
        out[i * 4 + 1] = (uint8_t)(h[i] >> 16);
        out[i * 4 + 2] = (uint8_t)(h[i] >> 8);
        out[i * 4 + 3] = (uint8_t)h[i];
    }
}

static void sam_icm_process_regions(SamICMState *s)
{
    if (s->dscr == 0) {
        return;
    }

    hwaddr desc_addr = s->dscr;
    int region_idx = 0;

    while (region_idx < MAX_REGIONS) {
        SamICMDescriptor desc;
        MemTxResult res = address_space_read(&address_space_memory, desc_addr,
                                             MEMTXATTRS_UNSPECIFIED,
                                             &desc, sizeof(desc));
        if (res != MEMTX_OK) {
            s->isr |= (1U << (8 + region_idx)); /* Region Bus Error */
            break;
        }

        uint32_t raddr = le32_to_cpu(desc.raddr);
        uint32_t rcfg  = le32_to_cpu(desc.rcfg);
        uint32_t rctrl = le32_to_cpu(desc.rctrl);
        uint32_t rnext = le32_to_cpu(desc.rnext);

        uint32_t trsize = rctrl & 0xFFFF;
        uint32_t byte_len = (trsize + 1) * 64; /* 64-byte blocks */

        /* Allocate buffer for region data */
        uint8_t *buffer = g_try_malloc(byte_len);
        if (!buffer) {
            s->isr |= (1U << (8 + region_idx));
            break;
        }

        res = address_space_read(&address_space_memory, raddr,
                                 MEMTXATTRS_UNSPECIFIED,
                                 buffer, byte_len);
        if (res != MEMTX_OK) {
            g_free(buffer);
            s->isr |= (1U << (8 + region_idx));
            break;
        }

        /* Determine hash algorithm (ICM performs raw SHA block compression per DS §55.5.4.1) */
        uint32_t algo = (rcfg >> 12) & 0x07;
        uint8_t computed_digest[32];
        memset(computed_digest, 0, sizeof(computed_digest));
        gsize digest_size = 32;

        if (algo == 0) {
            digest_size = 20;
            sam_icm_raw_sha1(buffer, byte_len, computed_digest);
        } else {
            digest_size = (algo == 4) ? 28 : 32;
            sam_icm_raw_sha256(buffer, byte_len, algo == 4, computed_digest);
        }
        g_free(buffer);

        hwaddr hash_slot = s->hash + (region_idx * 32);

        bool compare_mode = (rcfg & 0x01) != 0; /* CDWBN bit: 1 = Compare, 0 = WriteBack */
        if (!compare_mode) {
            /* Write-back mode: store digest into memory */
            if (s->hash != 0) {
                address_space_write(&address_space_memory, hash_slot,
                                    MEMTXATTRS_UNSPECIFIED,
                                    computed_digest, 32);
            }
            s->isr |= (1U << region_idx); /* RHC: Region Hash Completed */
        } else {
            /* Compare mode: compare against memory reference digest */
            uint8_t reference_digest[32];
            res = address_space_read(&address_space_memory, hash_slot,
                                     MEMTXATTRS_UNSPECIFIED,
                                     reference_digest, 32);
            if (res == MEMTX_OK && memcmp(computed_digest, reference_digest, digest_size) == 0) {
                s->isr |= (1U << region_idx); /* RHC: Region Hash Completed (Match) */
            } else {
                s->isr |= (1U << (4 + region_idx)); /* RDM: Region Digest Mismatch */
            }
        }

        /* End of Monitoring (EOM) check */
        bool eom = (rcfg & 0x04) != 0;
        bool wrap = (rcfg & 0x02) != 0;
        if (eom) {
            s->isr |= (1U << (16 + region_idx)); /* REC: Region End of Monitoring */
            if (!wrap) {
                s->sr &= ~SAM_ICM_CTRL_ENABLE; /* Monitoring completed, disable */
                break;
            }
        }

        if (wrap && !eom) {
            desc_addr = s->dscr;
        } else if (rnext != 0) {
            desc_addr = rnext;
        } else {
            desc_addr += sizeof(SamICMDescriptor);
        }

        region_idx++;
        if (eom) {
            break;
        }
    }

    sam_icm_update_irq(s);
}

static uint64_t sam_icm_read(void *opaque, hwaddr offset, unsigned size)
{
    SamICMState *s = opaque;
    uint32_t val = 0;

    switch (offset) {
    case SAM_ICM_CFG:
        val = s->cfg;
        break;
    case SAM_ICM_CTRL:
        /* Silicon Truth: ICM_CTRL is Write-Only. Reading it is an Undefined Access (URAT=4) */
        s->isr |= SAM_ICM_ISR_URAD;
        if (!s->uasr) {
            s->uasr = 4; /* 4 = READ_ACCESS (read of write-only register) */
        }
        sam_icm_update_irq(s);
        val = 0;
        break;
    case SAM_ICM_SR:
        val = s->sr;
        break;
    case SAM_ICM_CDBCR:
        val = s->cdbcr;
        break;
    case SAM_ICM_IMR:
        val = s->imr;
        break;
    case SAM_ICM_ISR:
        val = s->isr;
        /* Silicon Truth: Reading ISR clears region flags but preserves URAD (cleared only by SWRST) */
        s->isr &= SAM_ICM_ISR_URAD;
        sam_icm_update_irq(s);
        break;
    case SAM_ICM_UASR:
        val = s->uasr;
        break;
    case SAM_ICM_DSCR:
        val = s->dscr;
        break;
    case SAM_ICM_HASH:
        val = s->hash;
        break;
    case SAM_ICM_UIHVAL0 ... SAM_ICM_UIHVAL7: {
        int idx = (offset - SAM_ICM_UIHVAL0) / 4;
        val = s->uihval[idx];
        break;
    }
    case 0xFC: /* ICM_VERSION */
        val = 0x00000105U;
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "sam_icm_read: bad offset 0x%" HWADDR_PRIx "\n", offset);
        break;
    }

    return val;
}

static void sam_icm_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    SamICMState *s = opaque;
    uint32_t val32 = (uint32_t)val;

    switch (offset) {
    case SAM_ICM_CFG:
        /* Silicon Truth: Modifying ICM_CFG while enabled triggers URAD with URAT=1 */
        if (s->sr & SAM_ICM_CTRL_ENABLE) {
            s->isr |= SAM_ICM_ISR_URAD;
            if (!s->uasr) {
                s->uasr = 1; /* 1 = ICM_CFG_MODIFIED */
            }
            sam_icm_update_irq(s);
            qemu_log_mask(LOG_GUEST_ERROR, "ICM: Modification of ICM_CFG while active! URAD asserted\n");
            break;
        }
        s->cfg = val32 & 0xFF3FF3F7U;
        break;
    case SAM_ICM_CTRL:
        s->ctrl = val32;
        if (val32 & SAM_ICM_CTRL_SWRST) {
            s->cfg = 0;
            s->sr = 0;
            s->cdbcr = 0;
            s->imr = 0;
            s->isr = 0;
            s->uasr = 0;
            sam_icm_update_irq(s);
            break;
        }
        if (val32 & SAM_ICM_CTRL_DISABLE) {
            s->sr &= ~SAM_ICM_CTRL_ENABLE;
        }
        if (val32 & SAM_ICM_CTRL_ENABLE) {
            s->sr |= SAM_ICM_CTRL_ENABLE;
            sam_icm_process_regions(s);
        }
        /* RMEN bits [11:8] clear SR.RMDIS[11:8]; RMDIS bits [15:12] set SR.RMDIS[11:8] */
        if (val32 & (0x0FU << 8)) {
            s->sr &= ~((val32 & (0x0FU << 8)));
        }
        if (val32 & (0x0FU << 12)) {
            s->sr |= ((val32 >> 4) & (0x0FU << 8));
        }
        /* REHASH bits [7:4] only trigger when ICM is enabled */
        if ((val32 & (0x0FU << 4)) && (s->sr & SAM_ICM_CTRL_ENABLE)) {
            sam_icm_process_regions(s);
        }
        break;
    case SAM_ICM_CDBCR:
        s->cdbcr = val32;
        break;
    case SAM_ICM_IER:
        s->imr = (s->imr | val32) & 0x01FFFFFFU;
        sam_icm_update_irq(s);
        break;
    case SAM_ICM_IDR:
        s->imr = (s->imr & ~val32) & 0x01FFFFFFU;
        sam_icm_update_irq(s);
        break;
    case SAM_ICM_DSCR:
        /* Silicon Truth: Modifying ICM_DSCR while enabled triggers URAD with URAT=2 */
        if (s->sr & SAM_ICM_CTRL_ENABLE) {
            s->isr |= SAM_ICM_ISR_URAD;
            if (!s->uasr) {
                s->uasr = 2; /* 2 = ICM_DSCR_MODIFIED */
            }
            sam_icm_update_irq(s);
            qemu_log_mask(LOG_GUEST_ERROR, "ICM: Modification of ICM_DSCR while active! URAD asserted\n");
            break;
        }
        s->dscr = val32 & 0xFFFFFFC0U;
        break;
    case SAM_ICM_HASH:
        /* Silicon Truth: Modifying ICM_HASH while enabled triggers URAD with URAT=3 */
        if (s->sr & SAM_ICM_CTRL_ENABLE) {
            s->isr |= SAM_ICM_ISR_URAD;
            if (!s->uasr) {
                s->uasr = 3; /* 3 = ICM_HASH_MODIFIED */
            }
            sam_icm_update_irq(s);
            qemu_log_mask(LOG_GUEST_ERROR, "ICM: Modification of ICM_HASH while active! URAD asserted\n");
            break;
        }
        s->hash = val32 & 0xFFFFFF80U;
        break;
    case SAM_ICM_UIHVAL0 ... SAM_ICM_UIHVAL7: {
        int idx = (offset - SAM_ICM_UIHVAL0) / 4;
        s->uihval[idx] = val32;
        break;
    }
    case 0xFC: /* ICM_VERSION */
        val = 0x00000105U;
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "sam_icm_write: bad offset 0x%" HWADDR_PRIx "\n", offset);
        break;
    }
}

static const MemoryRegionOps sam_icm_ops = {
    .read = sam_icm_read,
    .write = sam_icm_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

static void sam_icm_reset(DeviceState *dev)
{
    SamICMState *s = SAM_ICM(dev);
    s->cfg = 0;
    s->ctrl = 0;
    s->sr = 0;
    s->cdbcr = 0;
    s->imr = 0;
    s->isr = 0;
    s->uasr = 0;
    s->dscr = 0;
    s->hash = 0;
    memset(s->uihval, 0, sizeof(s->uihval));
    sam_icm_update_irq(s);
}

static void sam_icm_init(Object *obj)
{
    SamICMState *s = SAM_ICM(obj);
    memory_region_init_io(&s->iomem, obj, &sam_icm_ops, s, "sam-icm", 0x100);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->iomem);
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq);
}

static void sam_icm_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, sam_icm_reset);
}

static const TypeInfo sam_icm_info = {
    .name          = TYPE_SAM_ICM,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamICMState),
    .instance_init = sam_icm_init,
    .class_init    = sam_icm_class_init,
};

static void sam_icm_register_types(void)
{
    type_register_static(&sam_icm_info);
}

type_init(sam_icm_register_types)
