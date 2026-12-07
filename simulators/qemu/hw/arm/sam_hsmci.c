/*
 * Microchip / Atmel SAM E70 High Speed MultiMedia Card Interface (HSMCI) Model
 *
 * Copyright (c) 2026 Francisco Betancourt
 *
 * Reference: Microchip SAM E70/S70/V70/V71 Family Data Sheet (DS60001527) Chapter 44
 */

#include "qemu/osdep.h"
#include "hw/arm/sam_hsmci.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/qdev-properties-system.h"
#include "system/block-backend.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static void sam_hsmci_update_irq(SamHsmciState *s)
{
    bool level = false;
    if (s->sr & s->imr) {
        level = true;
    }
    qemu_set_irq(s->irq, level ? 1 : 0);
}

static uint64_t sam_hsmci_read(void *opaque, hwaddr offset, unsigned size)
{
    SamHsmciState *s = opaque;
    uint32_t val = 0;

    if (offset >= SAM_HSMCI_FIFO && offset < (SAM_HSMCI_FIFO + 0x400)) {
        offset = SAM_HSMCI_RDR;
    }

    switch (offset) {
    case SAM_HSMCI_CR:
        val = 0;
        break;
    case SAM_HSMCI_MR:
        val = s->mr;
        break;
    case SAM_HSMCI_DTOR:
        val = s->dtor;
        break;
    case SAM_HSMCI_SDCR:
        val = s->sdcr;
        break;
    case SAM_HSMCI_ARGR:
        val = s->argr;
        break;
    case SAM_HSMCI_BLKR:
        val = s->blkr;
        break;
    case SAM_HSMCI_CSTOR:
        val = s->cstor;
        break;
    case SAM_HSMCI_RSPR0:
        val = s->rspr[0];
        break;
    case SAM_HSMCI_RSPR1:
        val = s->rspr[1];
        break;
    case SAM_HSMCI_RSPR2:
        val = s->rspr[2];
        break;
    case SAM_HSMCI_RSPR3:
        val = s->rspr[3];
        break;
    case SAM_HSMCI_RDR:
        if (s->rx_idx < SAM_HSMCI_SECTOR_SIZE) {
            val = ldl_le_p(&s->sector_data[s->rx_idx]);
            s->rx_idx += 4;
            if (s->rx_idx >= SAM_HSMCI_SECTOR_SIZE) {
                s->sr &= ~(HSMCI_SR_RXRDY | HSMCI_SR_DTIP);
                s->sr |= HSMCI_SR_BLKE | HSMCI_SR_XFRDONE | HSMCI_SR_FIFOEMPTY;
                sam_hsmci_update_irq(s);
            }
        } else {
            val = 0;
            s->sr |= HSMCI_SR_FIFOEMPTY;
        }
        break;
    case SAM_HSMCI_SR:
        val = s->sr;
        s->sr &= ~HSMCI_SR_BLKE;
        sam_hsmci_update_irq(s);
        break;
    case SAM_HSMCI_IMR:
        val = s->imr;
        break;
    case SAM_HSMCI_DMA:
        val = s->dma;
        break;
    case SAM_HSMCI_CFG:
        val = s->cfg;
        break;
    case SAM_HSMCI_WPMR:
        val = s->wpmr;
        break;
    case SAM_HSMCI_WPSR:
        val = s->wpsr;
        s->wpsr = 0; /* Read-to-Clear */
        break;
    case 0xFC: /* HSMCI_VERSION */
        val = 0x00000310U;
        break;
    default:
        val = 0;
        break;
    }
    return val;
}

static void sam_hsmci_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    SamHsmciState *s = opaque;
    uint32_t val32 = (uint32_t)value;

    if (offset >= SAM_HSMCI_FIFO && offset < (SAM_HSMCI_FIFO + 0x400)) {
        offset = SAM_HSMCI_TDR;
    }

    switch (offset) {
    case SAM_HSMCI_CR:
        if (val32 & HSMCI_CR_SWRST) {
            s->enabled = false;
            s->mr = 0;
            s->dtor = 0;
            s->sdcr = 0;
            s->argr = 0;
            s->cmdr = 0;
            s->blkr = 0; /* Reset value 0x00000000 per DS60001527D §40.14.7 */
            s->cstor = 0;
            memset(s->rspr, 0, sizeof(s->rspr));
            s->sr = 0x0000C0E5U;
            s->imr = 0;
            s->dma = 0;
            s->cfg = 0;
            s->rx_idx = SAM_HSMCI_SECTOR_SIZE;
            s->tx_idx = 0;
            s->write_pending = false;
            s->card_app_cmd = false;
            sam_hsmci_update_irq(s);
        }
        if (val32 & HSMCI_CR_MCIEN) {
            s->enabled = true;
        }
        if (val32 & HSMCI_CR_MCIDIS) {
            s->enabled = false;
        }
        break;
    case SAM_HSMCI_MR:
        if (s->wpmr & 1U) {
            s->wpsr = 1U | ((uint32_t)offset << 8);
            break;
        }
        s->mr = val32 & 0x0001FFFFU;
        break;
    case SAM_HSMCI_DTOR:
        if (s->wpmr & 1U) {
            s->wpsr = 1U | ((uint32_t)offset << 8);
            break;
        }
        s->dtor = val32 & 0x0000007FU;
        break;
    case SAM_HSMCI_SDCR:
        if (s->wpmr & 1U) {
            s->wpsr = 1U | ((uint32_t)offset << 8);
            break;
        }
        s->sdcr = val32 & 0x000000C3U;
        break;
    case SAM_HSMCI_ARGR:
        s->argr = val32;
        break;
    case SAM_HSMCI_CMDR:
        /* Clock/Enable Gating: Commands are strictly rejected if MCIEN=0 */
        if (!s->enabled) {
            s->sr &= ~HSMCI_SR_CMDRDY;
            s->sr |= HSMCI_SR_RTOE;
            qemu_log_mask(LOG_GUEST_ERROR,
                          "%s: Command write rejected while HSMCI disabled (MCIEN=0)!\n",
                          __func__);
            return;
        }
        s->cmdr = val32;
        {
            uint8_t cmd = val32 & 0x3F;
            if (cmd == 0) {
                /* CMD0: GO_IDLE_STATE */
                s->rspr[0] = 0;
                s->card_app_cmd = false;
            } else if (cmd == 8) {
                /* CMD8: SEND_IF_COND */
                if ((s->argr & 0xFF) == 0xAA) {
                    s->rspr[0] = s->argr; /* Echo pattern and voltage check */
                } else {
                    s->rspr[0] = 0;
                }
            } else if (cmd == 55) {
                /* CMD55: APP_CMD */
                s->card_app_cmd = true;
                s->rspr[0] = 0x00000120; /* Card status with APP_CMD bit set */
            } else if (cmd == 41) {
                /* ACMD41: SD_SEND_OP_COND */
                if (s->card_app_cmd) {
                    /* Return OCR: Ready bit 31 set, High-Capacity CCS bit 30 set */
                    s->rspr[0] = 0xC0FF8000;
                    s->card_app_cmd = false;
                } else {
                    s->rspr[0] = 0;
                }
            } else if (cmd == 2) {
                /* CMD2: ALL_SEND_CID */
                s->rspr[0] = 0x03534453;
                s->rspr[1] = 0x33324780;
                s->rspr[2] = 0x12345678;
                s->rspr[3] = 0x00A52101;
            } else if (cmd == 3) {
                /* CMD3: SEND_RELATIVE_ADDR */
                s->rspr[0] = 0x12340000; /* RCA 0x1234 */
            } else if (cmd == 7) {
                /* CMD7: SELECT_CARD */
                s->rspr[0] = 0x00000900; /* Card in TRAN (Transfer) state */
            } else if (cmd == 9) {
                /* CMD9: SEND_CSD */
                uint32_t c_size = 0x00007530; /* Default ~16GB if no backend */
                if (s->blk) {
                    int64_t len = blk_getlength(s->blk);
                    if (len > 0) {
                        c_size = (len / (512 * 1024)) - 1;
                    }
                }
                /* CSD v2.0 (High Capacity): C_SIZE in bits [69:48] */
                s->rspr[0] = 0x400E0032;
                s->rspr[1] = 0x5B590000 | ((c_size >> 16) & 0x3F);
                s->rspr[2] = (c_size & 0xFFFF) << 16 | 0x7F80;
                s->rspr[3] = 0x0A400001;
            } else if (cmd == 17 || cmd == 18) {
                /* CMD17: READ_SINGLE_BLOCK / CMD18: READ_MULTIPLE_BLOCK */
                s->rspr[0] = 0x00000900;
                if (s->blk) {
                    int64_t blk_offset = (int64_t)s->argr * SAM_HSMCI_SECTOR_SIZE;
                    int ret = blk_pread(s->blk, blk_offset, SAM_HSMCI_SECTOR_SIZE, s->sector_data, 0);
                    if (ret < 0) {
                        qemu_log_mask(LOG_GUEST_ERROR,
                                      "%s: Failed reading sector %u from block backend (ret=%d)\n",
                                      __func__, s->argr, ret);
                        s->sr |= HSMCI_SR_RTOE;
                    }
                }
                s->rx_idx = 0; /* Reset stream to beginning of sector data */
                s->sr |= HSMCI_SR_RXRDY | HSMCI_SR_DTIP;
                s->sr &= ~(HSMCI_SR_FIFOEMPTY | HSMCI_SR_BLKE | HSMCI_SR_XFRDONE);
            } else if (cmd == 24) {
                /* CMD24: WRITE_SINGLE_BLOCK */
                s->rspr[0] = 0x00000900;
                s->write_pending = true;
                s->write_lba = s->argr;
                s->tx_idx = 0;
                s->sr |= HSMCI_SR_TXRDY | HSMCI_SR_DTIP;
                s->sr &= ~(HSMCI_SR_FIFOEMPTY | HSMCI_SR_BLKE | HSMCI_SR_XFRDONE);
            } else {
                s->rspr[0] = 0x00000900;
            }
            s->sr |= HSMCI_SR_CMDRDY | HSMCI_SR_NOTBUSY;
            sam_hsmci_update_irq(s);
        }
        break;
    case SAM_HSMCI_TDR:
        if (s->write_pending && s->tx_idx < SAM_HSMCI_SECTOR_SIZE) {
            stl_le_p(&s->sector_data[s->tx_idx], val32);
            s->tx_idx += 4;
            if (s->tx_idx >= SAM_HSMCI_SECTOR_SIZE) {
                s->write_op_count++;
                if (s->blk) {
                    int64_t blk_offset = (int64_t)s->write_lba * SAM_HSMCI_SECTOR_SIZE;
                    if (s->fault_on_write_n > 0 && s->write_op_count == s->fault_on_write_n) {
                        uint32_t tear_len = s->fault_tear_bytes;
                        if (tear_len == 0 || tear_len >= SAM_HSMCI_SECTOR_SIZE) {
                            tear_len = 128;
                        }
                        blk_pwrite(s->blk, blk_offset, tear_len, s->sector_data, 0);
                        blk_flush(s->blk);
                        fprintf(stderr, "[HSMCI-POWER-CUT] Injected torn write at LBA %u (%u/%u bytes) on write #%u\n",
                                s->write_lba, tear_len, SAM_HSMCI_SECTOR_SIZE, s->write_op_count);
                        fflush(stderr);
                        _exit(0);
                    }
                    int ret = blk_pwrite(s->blk, blk_offset, SAM_HSMCI_SECTOR_SIZE, s->sector_data, 0);
                    if (ret < 0) {
                        qemu_log_mask(LOG_GUEST_ERROR,
                                      "%s: Failed writing sector %u to block backend (ret=%d)\n",
                                      __func__, s->write_lba, ret);
                    } else {
                        blk_flush(s->blk);
                    }
                }
                s->write_pending = false;
                s->sr &= ~(HSMCI_SR_TXRDY | HSMCI_SR_DTIP);
                s->sr |= HSMCI_SR_BLKE | HSMCI_SR_XFRDONE | HSMCI_SR_FIFOEMPTY | HSMCI_SR_NOTBUSY;
                sam_hsmci_update_irq(s);
            }
        }
        break;
    case SAM_HSMCI_BLKR:
        if (s->wpmr & 1U) {
            s->wpsr = 1U | ((uint32_t)offset << 8);
            break;
        }
        s->blkr = val32;
        break;
    case SAM_HSMCI_CSTOR:
        if (s->wpmr & 1U) {
            s->wpsr = 1U | ((uint32_t)offset << 8);
            break;
        }
        s->cstor = val32 & 0x0000007FU;
        break;
    case SAM_HSMCI_IER:
        s->imr = (s->imr | val32) & 0xFDFF113FU;
        sam_hsmci_update_irq(s);
        break;
    case SAM_HSMCI_IDR:
        s->imr = (s->imr & ~val32) & 0xFDFF113FU;
        sam_hsmci_update_irq(s);
        break;
    case SAM_HSMCI_DMA:
        if (s->wpmr & 1U) {
            s->wpsr = 1U | ((uint32_t)offset << 8);
            break;
        }
        s->dma = val32 & 0x00001173U;
        break;
    case SAM_HSMCI_CFG:
        if (s->wpmr & 1U) {
            s->wpsr = 1U | ((uint32_t)offset << 8);
            break;
        }
        s->cfg = val32 & 0x00001111U;
        break;
    case SAM_HSMCI_WPMR:
        if ((val32 & 0xFFFFFF00U) == 0x4D434900U) {
            s->wpmr = val32 & 1U;
        } else if (s->wpmr & 1U) {
            s->wpsr = 1U | (0xE4U << 8);
        }
        break;
    default:
        break;
    }
}

static const MemoryRegionOps sam_hsmci_ops = {
    .read = sam_hsmci_read,
    .write = sam_hsmci_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
};

static void sam_hsmci_init(Object *obj)
{
    SamHsmciState *s = SAM_HSMCI(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &sam_hsmci_ops, s,
                          TYPE_SAM_HSMCI, 0x1000);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);
}

static void sam_hsmci_reset(DeviceState *dev)
{
    SamHsmciState *s = SAM_HSMCI(dev);

    s->enabled = false;
    s->mr = 0;
    s->dtor = 0;
    s->sdcr = 0;
    s->argr = 0;
    s->cmdr = 0;
    s->blkr = 0; /* Reset value 0x00000000 per DS60001527D §40.14.7 */
    s->cstor = 0;
    memset(s->rspr, 0, sizeof(s->rspr));
    s->sr = 0x0000C0E5U;
    s->imr = 0;
    s->dma = 0;
    s->cfg = 0;
    s->wpmr = 0;
    s->wpsr = 0;
    s->rx_idx = SAM_HSMCI_SECTOR_SIZE;
    s->tx_idx = 0;
    s->write_pending = false;
    s->write_lba = 0;
    s->write_op_count = 0;
    s->card_app_cmd = false;

    /* Initialize authentic FAT32 VBR (Volume Boot Record) */
    memset(s->sector_data, 0, sizeof(s->sector_data));
    s->sector_data[0] = 0xEB;
    s->sector_data[1] = 0x58;
    s->sector_data[2] = 0x90;
    memcpy(&s->sector_data[3], "MSWIN4.1", 8);
    s->sector_data[11] = 0x00;
    s->sector_data[12] = 0x02; /* 512 bytes per sector */
    s->sector_data[13] = 0x08; /* 8 sectors per cluster (4KB) */
    s->sector_data[14] = 0x20;
    s->sector_data[15] = 0x00; /* 32 reserved sectors */
    s->sector_data[16] = 0x02; /* 2 FAT tables */
    s->sector_data[21] = 0xF8; /* Media descriptor (fixed disk) */
    /* FAT32 BPB Signature 0x55AA at offset 510..511 */
    s->sector_data[510] = 0x55;
    s->sector_data[511] = 0xAA;
    qemu_set_irq(s->irq, 0);
}

static const VMStateDescription vmstate_sam_hsmci = {
    .name = TYPE_SAM_HSMCI,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(enabled, SamHsmciState),
        VMSTATE_UINT32(mr, SamHsmciState),
        VMSTATE_UINT32(sdcr, SamHsmciState),
        VMSTATE_UINT32(argr, SamHsmciState),
        VMSTATE_UINT32(cmdr, SamHsmciState),
        VMSTATE_UINT32(blkr, SamHsmciState),
        VMSTATE_UINT32_ARRAY(rspr, SamHsmciState, 4),
        VMSTATE_UINT32(sr, SamHsmciState),
        VMSTATE_UINT32(imr, SamHsmciState),
        VMSTATE_UINT8_ARRAY(sector_data, SamHsmciState, SAM_HSMCI_SECTOR_SIZE),
        VMSTATE_UINT32(rx_idx, SamHsmciState),
        VMSTATE_BOOL(card_app_cmd, SamHsmciState),
        VMSTATE_END_OF_LIST()
    }
};

static void sam_hsmci_realize(DeviceState *dev, Error **errp)
{
    SamHsmciState *s = SAM_HSMCI(dev);

    const char *env_n = getenv("HSMCI_FAULT_WRITE_N");
    if (env_n) {
        s->fault_on_write_n = (uint32_t)strtoul(env_n, NULL, 0);
    }
    const char *env_tear = getenv("HSMCI_FAULT_TEAR_BYTES");
    if (env_tear) {
        s->fault_tear_bytes = (uint32_t)strtoul(env_tear, NULL, 0);
    }

    if (s->blk) {
        if (blk_set_perm(s->blk, BLK_PERM_CONSISTENT_READ | BLK_PERM_WRITE,
                         BLK_PERM_ALL, errp) < 0) {
            return;
        }
    }
}

static const Property sam_hsmci_properties[] = {
    DEFINE_PROP_DRIVE("drive", SamHsmciState, blk),
    DEFINE_PROP_UINT32("fault-write-n", SamHsmciState, fault_on_write_n, 0),
    DEFINE_PROP_UINT32("fault-tear-bytes", SamHsmciState, fault_tear_bytes, 128),
};

static void sam_hsmci_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = sam_hsmci_realize;
    device_class_set_legacy_reset(dc, sam_hsmci_reset);
    device_class_set_props(dc, sam_hsmci_properties);
    dc->vmsd = &vmstate_sam_hsmci;
    dc->desc = "Microchip SAM E70 High Speed MultiMedia Card Interface (HSMCI)";
}

static const TypeInfo sam_hsmci_info = {
    .name          = TYPE_SAM_HSMCI,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamHsmciState),
    .instance_init = sam_hsmci_init,
    .class_init    = sam_hsmci_class_init,
};

static void sam_hsmci_register_types(void)
{
    type_register_static(&sam_hsmci_info);
}

type_init(sam_hsmci_register_types)
