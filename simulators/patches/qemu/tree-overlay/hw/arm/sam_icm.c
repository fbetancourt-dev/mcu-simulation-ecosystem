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

        /* Determine hash algorithm */
        uint32_t algo = (rcfg >> 12) & 0x07;
        GChecksumType ctype;
        gsize digest_size = 32;

        switch (algo) {
        case 0: /* SHA-1 */
            ctype = G_CHECKSUM_SHA1;
            digest_size = 20;
            break;
        case 4: /* SHA-224 (truncated SHA-256 in GLib) */
            ctype = G_CHECKSUM_SHA256;
            digest_size = 28;
            break;
        case 1: /* SHA-256 */
        default:
            ctype = G_CHECKSUM_SHA256;
            digest_size = 32;
            break;
        }

        GChecksum *cs = g_checksum_new(ctype);
        g_checksum_update(cs, buffer, byte_len);
        uint8_t computed_digest[32];
        memset(computed_digest, 0, sizeof(computed_digest));
        gsize dlen = digest_size;
        g_checksum_get_digest(cs, computed_digest, &dlen);
        g_checksum_free(cs);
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
        if (eom) {
            s->isr |= (1U << (16 + region_idx)); /* REC: Region End of Monitoring */
            bool wrap = (rcfg & 0x02) != 0;
            if (!wrap) {
                s->sr &= ~SAM_ICM_CTRL_ENABLE; /* Monitoring completed, disable */
                break;
            }
        }

        if (rnext != 0) {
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
        s->cfg = val32;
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
        /* REHASH bits [7:4] */
        if (val32 & (0x0F << 4)) {
            sam_icm_process_regions(s);
        }
        break;
    case SAM_ICM_CDBCR:
        s->cdbcr = val32;
        break;
    case SAM_ICM_IER:
        s->imr |= val32;
        sam_icm_update_irq(s);
        break;
    case SAM_ICM_IDR:
        s->imr &= ~val32;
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
        s->dscr = val32;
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
        s->hash = val32;
        break;
    case SAM_ICM_UIHVAL0 ... SAM_ICM_UIHVAL7: {
        int idx = (offset - SAM_ICM_UIHVAL0) / 4;
        s->uihval[idx] = val32;
        break;
    }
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
