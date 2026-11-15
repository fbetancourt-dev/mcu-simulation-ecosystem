/*
 * NXP Kinetis Secured Digital Host Controller (SDHC) Peripheral Implementation
 *
 * Datasheet: K64 Sub-Family Reference Manual (K64P144M120SF5RM) Chapter 49
 *
 * Copyright (c) 2026 Francisco Betancourt & Antigravity
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/arm/kinetis_sdhc.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

#define SDHC_DSADDR     0x00
#define SDHC_BLKATTR    0x04
#define SDHC_CMDARG     0x08
#define SDHC_XFERTYP    0x0C
#define SDHC_CMDRSP0    0x10
#define SDHC_CMDRSP1    0x14
#define SDHC_CMDRSP2    0x18
#define SDHC_CMDRSP3    0x1C
#define SDHC_DATPORT    0x20
#define SDHC_PRSSTAT    0x24
#define SDHC_PROCTL     0x28
#define SDHC_SYSCTL     0x2C
#define SDHC_IRQSTAT    0x30
#define SDHC_IRQSTATEN  0x34
#define SDHC_IRQSIGEN   0x38
#define SDHC_AC12ERR    0x3C
#define SDHC_HTCAPBLT   0x40
#define SDHC_WML        0x44
#define SDHC_HOSTVER    0xFC

/* PRSSTAT Bits */
#define PRSSTAT_CIHB    (1U << 0)
#define PRSSTAT_CDIHB   (1U << 1)
#define PRSSTAT_SDSTB   (1U << 3)
#define PRSSTAT_BWEN    (1U << 10)
#define PRSSTAT_BREN    (1U << 11)
#define PRSSTAT_CINS    (1U << 16)
#define PRSSTAT_CLSL    (1U << 17)

/* SYSCTL Bits */
#define SYSCTL_SDCLKEN  (1U << 3)
#define SYSCTL_RSTA     (1U << 24)

/* IRQSTAT Bits */
#define IRQSTAT_CC      (1U << 0)
#define IRQSTAT_TC      (1U << 1)
#define IRQSTAT_BWR     (1U << 4)
#define IRQSTAT_BRR     (1U << 5)
#define IRQSTAT_CINS    (1U << 6)

static void kinetis_sdhc_update_irq(KinetisSDHCState *s)
{
    bool level = (s->irqstat & s->irqsigen) != 0;
    qemu_set_irq(s->irq, level ? 1 : 0);
}

static uint64_t kinetis_sdhc_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisSDHCState *s = opaque;

    switch (offset) {
    case SDHC_DSADDR:
        return s->dsaddr;
    case SDHC_BLKATTR:
        return s->blkattr;
    case SDHC_CMDARG:
        return s->cmdarg;
    case SDHC_XFERTYP:
        return s->xfertyp;
    case SDHC_CMDRSP0:
        return s->cmdrsp[0];
    case SDHC_CMDRSP1:
        return s->cmdrsp[1];
    case SDHC_CMDRSP2:
        return s->cmdrsp[2];
    case SDHC_CMDRSP3:
        return s->cmdrsp[3];
    case SDHC_DATPORT: {
        uint32_t val = 0;
        if (s->fifo_count > 0) {
            val = s->datport_fifo[s->fifo_tail];
            s->fifo_tail = (s->fifo_tail + 1) % 128;
            s->fifo_count--;
            if (s->fifo_count == 0) {
                s->prsstat &= ~PRSSTAT_BREN;
            }
        }
        return val;
    }
    case SDHC_PRSSTAT: {
        uint32_t val = s->prsstat;
        if (s->sysctl & SYSCTL_SDCLKEN) {
            val |= PRSSTAT_SDSTB;
        } else {
            val &= ~PRSSTAT_SDSTB;
        }
        val |= PRSSTAT_CINS | PRSSTAT_CLSL | PRSSTAT_BWEN;
        return val;
    }
    case SDHC_PROCTL:
        return s->proctl;
    case SDHC_SYSCTL:
        return s->sysctl;
    case SDHC_IRQSTAT:
        return s->irqstat;
    case SDHC_IRQSTATEN:
        return s->irqstaten;
    case SDHC_IRQSIGEN:
        return s->irqsigen;
    case SDHC_AC12ERR:
        return s->ac12err;
    case SDHC_HTCAPBLT:
        /* Host Controller Capabilities: 3.3V, High-Speed, 512B FIFO, ADMA2 */
        return 0x07F30000;
    case SDHC_WML:
        return s->wml;
    case SDHC_HOSTVER:
        /* K64 SDHC Version: Spec v2.00, Vendor Rev 1.2 */
        return 0x1201;
    default:
        return 0;
    }
}

static void kinetis_sdhc_execute_command(KinetisSDHCState *s, uint32_t xfer)
{
    uint8_t cmdinx = (xfer >> 24) & 0x3F;

    /* Execute command and craft authentic SD response */
    switch (cmdinx) {
    case 0: /* CMD0: GO_IDLE_STATE */
        s->cmdrsp[0] = 0x00000000;
        break;
    case 8: /* CMD8: SEND_IF_COND */
        /* Echo voltage and check pattern from CMDARG */
        s->cmdrsp[0] = s->cmdarg;
        break;
    case 55: /* CMD55: APP_CMD */
        /* R1 response: Ready in idle, APP_CMD=1 (bit 5) */
        s->cmdrsp[0] = 0x00000120;
        break;
    case 41: /* ACMD41: SD_SEND_OP_COND */
        /* High Capacity Ready, 3.3V supported (OCR = 0xC0FF8000) */
        s->cmdrsp[0] = 0xC0FF8000;
        break;
    case 2: /* CMD2: ALL_SEND_CID */
        /* 128-bit CID register (SanDisk 4GB SDHC emulation) */
        s->cmdrsp[0] = 0x03534453;
        s->cmdrsp[1] = 0x53303447;
        s->cmdrsp[2] = 0x80543210;
        s->cmdrsp[3] = 0x01234500;
        break;
    case 3: /* CMD3: SEND_RELATIVE_ADDR */
        /* RCA = 0xAAAA, status = 0x0500 */
        s->cmdrsp[0] = 0xAAAA0500;
        break;
    case 9: /* CMD9: SEND_CSD */
        /* 128-bit CSD register (SDHC Version 2.0 block-addressed) */
        s->cmdrsp[0] = 0x400E0032;
        s->cmdrsp[1] = 0x5B590000;
        s->cmdrsp[2] = 0x3E7F7F80;
        s->cmdrsp[3] = 0x0A400000;
        break;
    case 17: /* CMD17: READ_SINGLE_BLOCK */
    case 18: /* CMD18: READ_MULTIPLE_BLOCK */
        s->cmdrsp[0] = 0x00000900;
        /* Populate data buffer FIFO with block signature data */
        s->fifo_head = 0;
        s->fifo_tail = 0;
        s->fifo_count = 128; /* 128 words = 512 bytes */
        for (int i = 0; i < 128; i++) {
            s->datport_fifo[i] = 0x55AA0000 | (uint32_t)i;
        }
        s->prsstat |= PRSSTAT_BREN;
        s->irqstat |= IRQSTAT_BRR | IRQSTAT_TC;
        break;
    case 24: /* CMD24: WRITE_SINGLE_BLOCK */
        s->cmdrsp[0] = 0x00000900;
        s->prsstat |= PRSSTAT_BWEN;
        s->irqstat |= IRQSTAT_BWR | IRQSTAT_TC;
        break;
    default:
        s->cmdrsp[0] = 0x00000900;
        break;
    }

    /* Command Complete */
    s->irqstat |= IRQSTAT_CC;
    kinetis_sdhc_update_irq(s);
}

static void kinetis_sdhc_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisSDHCState *s = opaque;
    uint32_t val32 = (uint32_t)value;

    switch (offset) {
    case SDHC_DSADDR:
        s->dsaddr = val32;
        break;
    case SDHC_BLKATTR:
        s->blkattr = val32;
        break;
    case SDHC_CMDARG:
        s->cmdarg = val32;
        break;
    case SDHC_XFERTYP: {
        /*
         * Silicon Truth & NC-75 Invariant:
         * Issuing command without enabled SD clock (SYSCTL.SDCLKEN=0) is strictly rejected.
         * Hardware discards the command without latching CIHB or generating response/IRQ.
         */
        if (!(s->sysctl & SYSCTL_SDCLKEN)) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "[QEMU SDHC] Command write to XFERTYP rejected: SD clock disabled (SYSCTL.SDCLKEN=0)\n");
            return;
        }

        s->xfertyp = val32;
        kinetis_sdhc_execute_command(s, val32);
        break;
    }
    case SDHC_DATPORT:
        if (s->fifo_count < 128) {
            s->datport_fifo[s->fifo_head] = val32;
            s->fifo_head = (s->fifo_head + 1) % 128;
            s->fifo_count++;
        }
        break;
    case SDHC_PROCTL:
        s->proctl = val32;
        break;
    case SDHC_SYSCTL:
        s->sysctl = val32;
        if (val32 & SYSCTL_RSTA) {
            /* Software Reset All */
            s->dsaddr = 0;
            s->blkattr = 0x00010200;
            s->cmdarg = 0;
            s->xfertyp = 0;
            s->prsstat = PRSSTAT_CINS | PRSSTAT_CLSL | PRSSTAT_BWEN;
            s->irqstat = 0;
            s->fifo_count = 0;
            s->fifo_head = 0;
            s->fifo_tail = 0;
        }
        break;
    case SDHC_IRQSTAT:
        /* W1C */
        s->irqstat &= ~val32;
        kinetis_sdhc_update_irq(s);
        break;
    case SDHC_IRQSTATEN:
        s->irqstaten = val32;
        break;
    case SDHC_IRQSIGEN:
        s->irqsigen = val32;
        kinetis_sdhc_update_irq(s);
        break;
    case SDHC_WML:
        s->wml = val32;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_sdhc_ops = {
    .read = kinetis_sdhc_read,
    .write = kinetis_sdhc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

static void kinetis_sdhc_reset(DeviceState *dev)
{
    KinetisSDHCState *s = KINETIS_SDHC(dev);

    s->dsaddr = 0;
    s->blkattr = 0x00010200; /* 512 bytes, 1 block */
    s->cmdarg = 0;
    s->xfertyp = 0;
    memset(s->cmdrsp, 0, sizeof(s->cmdrsp));
    s->prsstat = PRSSTAT_CINS | PRSSTAT_CLSL | PRSSTAT_BWEN;
    s->proctl = 0x00000020; /* 1-bit mode, little-endian */
    s->sysctl = 0x00000000; /* Clocks disabled at reset */
    s->irqstat = 0;
    s->irqstaten = 0;
    s->irqsigen = 0;
    s->ac12err = 0;
    s->htcapblt = 0x07F30000;
    s->wml = 0x00100010;
    s->fifo_head = 0;
    s->fifo_tail = 0;
    s->fifo_count = 0;
    memset(s->datport_fifo, 0, sizeof(s->datport_fifo));
    qemu_set_irq(s->irq, 0);
}

static void kinetis_sdhc_init(Object *obj)
{
    KinetisSDHCState *s = KINETIS_SDHC(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &kinetis_sdhc_ops, s,
                          "kinetis-sdhc", 0x1000);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);
}

static const Property kinetis_sdhc_properties[] = {
    DEFINE_PROP_STRING("name", KinetisSDHCState, name),
};

static void kinetis_sdhc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, kinetis_sdhc_reset);
    device_class_set_props(dc, kinetis_sdhc_properties);
}

static const TypeInfo kinetis_sdhc_info = {
    .name          = TYPE_KINETIS_SDHC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisSDHCState),
    .instance_init = kinetis_sdhc_init,
    .class_init    = kinetis_sdhc_class_init,
};

static void kinetis_sdhc_register_types(void)
{
    type_register_static(&kinetis_sdhc_info);
}

type_init(kinetis_sdhc_register_types)
