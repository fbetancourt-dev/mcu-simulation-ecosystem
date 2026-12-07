/*
 * Microchip SAME70 Standard SPI Controller Model for QEMU
 *
 * Compatible with SPI0 (0x40008000, IRQ 21) & SPI1 (0x40058000, IRQ 42)
 * on ATSAME70Q21B, with 4 external SPI Flash / RAM devices on CS0..CS3:
 *   CS0: Winbond W25Q128JV  (16 MB SPI NOR Flash, JEDEC EF 40 18)
 *   CS1: Microchip SST26VF064B (8 MB SPI NOR Flash, JEDEC BF 26 43)
 *   CS2: Microchip 23LC1024 (128 KB SPI Serial SRAM)
 *   CS3: AP Memory APS6404L (8 MB SPI/QSPI PSRAM, ID 0D 5D)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/sam_spi.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

#define SPI_CR      0x00
#define SPI_MR      0x04
#define SPI_RDR     0x08
#define SPI_TDR     0x0C
#define SPI_SR      0x10
#define SPI_IER     0x14
#define SPI_IDR     0x18
#define SPI_IMR     0x1C
#define SPI_CSR0    0x30
#define SPI_CSR3    0x3C
#define SPI_WPMR    0xE4
#define SPI_WPSR    0xE8

#define SPI_CR_SPIEN    (1U << 0)
#define SPI_CR_SPIDIS   (1U << 1)
#define SPI_CR_SWRST    (1U << 7)
#define SPI_CR_LASTXFER (1U << 24)

#define SPI_SR_RDRF     (1U << 0)
#define SPI_SR_TDRE     (1U << 1)
#define SPI_SR_OVRES    (1U << 3)
#define SPI_SR_TXEMPTY  (1U << 9)
#define SPI_SR_SPIENS   (1U << 16)
#define SPI_WPKEY       0x53504900U /* "SPI" */

static void sam_spi_update_irq(SamSpiState *s)
{
    qemu_set_irq(s->irq, (s->sr & s->imr) != 0);
}

static int sam_spi_decode_cs(uint32_t pcs)
{
    switch (pcs & 0xFU) {
    case 0x0U:
    case 0xEU:
        return 0;
    case 0x1U:
    case 0xDU:
        return 1;
    case 0x2U:
    case 0xBU:
        return 2;
    case 0x3U:
    case 0x7U:
        return 3;
    default:
        return -1;
    }
}

static bool sam_spi_is_flash(SamSpiMemType type)
{
    return type == SAM_SPI_DEV_W25Q128JV || type == SAM_SPI_DEV_SST26VF064B;
}

static void sam_spi_slot_ensure_mem(SamSpiMemSlot *slot)
{
    if (!slot->mem && slot->size > 0) {
        slot->mem = g_malloc(slot->size);
        memset(slot->mem, sam_spi_is_flash(slot->type) ? 0xFF : 0x00, slot->size);
    }
}

static uint32_t sst26_block_size(uint32_t addr)
{
    /* DS20005119J: 8KB @ 0..32KB & top 32KB, 32KB @ 32..64KB & 7F0000..7F7FFF, 64KB middle */
    if (addr < 0x008000U || addr >= 0x7F8000U) {
        return 0x2000U;
    }
    if (addr < 0x010000U || addr >= 0x7F0000U) {
        return 0x8000U;
    }
    return 0x10000U;
}

static void sam_spi_slot_deselect(SamSpiMemSlot *slot)
{
    if (sam_spi_is_flash(slot->type) &&
        (slot->cmd == 0x02 || slot->cmd == 0x20 || slot->cmd == 0x52 ||
         slot->cmd == 0xD8 || slot->cmd == 0xC7 || slot->cmd == 0x01 ||
         slot->cmd == 0x31 || slot->cmd == 0x11 || slot->cmd == 0x98)) {
        slot->status &= ~0x02U; /* Clear WEL after program/erase/WRSR/ULBPR */
    }
    slot->state = 0;
    slot->pos = 0;
    slot->cmd = 0;
}

static uint8_t sam_spi_slot_xfer(SamSpiMemSlot *slot, uint8_t tx)
{
    if (slot->type == SAM_SPI_DEV_NONE || slot->size == 0) {
        return 0xFF;
    }
    sam_spi_slot_ensure_mem(slot);
    bool is_flash = sam_spi_is_flash(slot->type);

    if (slot->state == 0) {
        /* W25Q128JV Deep Power-Down ignores all commands except 0xAB */
        if (slot->type == SAM_SPI_DEV_W25Q128JV && slot->deep_pd && tx != 0xAB) {
            return 0xFF;
        }
        if (slot->type == SAM_SPI_DEV_APS6404L && tx != 0x99) {
            slot->reset_en = (tx == 0x66);
        }
        slot->cmd = tx;
        slot->pos = 0;
        slot->addr = 0;
        switch (tx) {
        case 0x06: /* WREN */
            if (is_flash) {
                slot->status |= 0x02U;
            }
            return 0xFF;
        case 0x04: /* WRDI */
            if (is_flash) {
                slot->status &= ~0x02U;
            }
            return 0xFF;
        case 0xB9: /* Deep Power-Down */
            if (slot->type == SAM_SPI_DEV_W25Q128JV) {
                slot->deep_pd = true;
            }
            return 0xFF;
        case 0xAB: /* Release Power-Down / Device ID */
            if (slot->type == SAM_SPI_DEV_W25Q128JV) {
                slot->deep_pd = false;
                slot->state = 1;
            }
            return 0xFF;
        case 0x98: /* ULBPR (SST26VF064B requires WREN) */
            if (slot->type == SAM_SPI_DEV_SST26VF064B && (slot->status & 0x02U)) {
                slot->status &= ~0x02U;
            }
            return 0xFF;
        case 0x66: /* RSTEN (APS6404L) */
            return 0xFF;
        case 0x99: /* RST (APS6404L) */
            if (slot->type == SAM_SPI_DEV_APS6404L && slot->reset_en) {
                slot->reset_en = false;
            }
            return 0xFF;
        case 0x05: /* RDSR / RDMR */
        case 0x35: /* RDSR2 / RDCR */
        case 0x15: /* RDSR3 */
        case 0x01: /* WRSR1 / WRMR */
        case 0x31: /* WRSR2 */
        case 0x11: /* WRSR3 */
            slot->state = 5;
            return 0xFF;
        case 0x9F: /* JEDEC / Read ID */
            slot->state = (slot->type == SAM_SPI_DEV_APS6404L) ? 1 : 5;
            return 0xFF;
        case 0x90: /* Manufacturer/Device ID (W25Q128JV) */
            if (slot->type == SAM_SPI_DEV_W25Q128JV) {
                slot->state = 1;
            }
            return 0xFF;
        case 0xC7:
        case 0x60: /* Chip Erase */
            if (is_flash && (slot->status & 0x02U)) {
                memset(slot->mem, 0xFF, slot->size);
                slot->status &= ~0x02U;
            }
            return 0xFF;
        case 0x03: /* Read */
        case 0x0B: /* Fast Read */
        case 0x02: /* Page Program / Write */
        case 0x20: /* 4KB Sector Erase */
        case 0x52: /* 32KB Block Erase */
        case 0xD8: /* Block Erase */
            slot->state = 1;
            return 0xFF;
        default:
            return 0xFF;
        }
    }

    if (slot->state >= 1 && slot->state <= 3) {
        slot->addr = (slot->addr << 8) | tx;
        slot->state++;
        if (slot->state == 4) {
            uint32_t base = slot->addr % slot->size;
            if (slot->cmd == 0x20 && is_flash) {
                if (slot->status & 0x02U) {
                    uint32_t sec = base & ~0xFFFU;
                    uint32_t len = (sec + 0x1000U <= slot->size) ? 0x1000U : (slot->size - sec);
                    memset(slot->mem + sec, 0xFF, len);
                    slot->status &= ~0x02U;
                }
                slot->state = 6;
            } else if (slot->cmd == 0x52 && slot->type == SAM_SPI_DEV_W25Q128JV) {
                if (slot->status & 0x02U) {
                    uint32_t blk = base & ~0x7FFFU;
                    uint32_t len = (blk + 0x8000U <= slot->size) ? 0x8000U : (slot->size - blk);
                    memset(slot->mem + blk, 0xFF, len);
                    slot->status &= ~0x02U;
                }
                slot->state = 6;
            } else if (slot->cmd == 0xD8 && is_flash) {
                if (slot->status & 0x02U) {
                    uint32_t bsz = (slot->type == SAM_SPI_DEV_SST26VF064B) ? sst26_block_size(base) : 0x10000U;
                    uint32_t blk = base & ~(bsz - 1U);
                    uint32_t len = (blk + bsz <= slot->size) ? bsz : (slot->size - blk);
                    memset(slot->mem + blk, 0xFF, len);
                    slot->status &= ~0x02U;
                }
                slot->state = 6;
            } else if (slot->cmd == 0x0B) {
                slot->state = 4; /* 1 dummy byte */
            } else {
                slot->state = 5;
            }
        }
        return 0xFF;
    }

    if (slot->state == 4) {
        slot->state = 5;
        return 0xFF;
    }

    if (slot->state == 6) {
        return 0xFF;
    }

    /* state == 5: streaming ID / status / data */
    if (slot->cmd == 0x9F) {
        uint8_t id[4] = { 0xFF, 0xFF, 0xFF, 0xFF };
        if (slot->type == SAM_SPI_DEV_W25Q128JV) {
            id[0] = 0xEF; id[1] = 0x40; id[2] = 0x18;
        } else if (slot->type == SAM_SPI_DEV_SST26VF064B) {
            id[0] = 0xBF; id[1] = 0x26; id[2] = 0x43;
        } else if (slot->type == SAM_SPI_DEV_APS6404L) {
            id[0] = 0x0D; id[1] = 0x5D; id[2] = 0x40; id[3] = 0x00;
        }
        uint8_t out = (slot->pos < 4) ? id[slot->pos] : 0xFF;
        slot->pos++;
        if (slot->type != SAM_SPI_DEV_APS6404L && slot->pos >= 3) {
            slot->state = 6;
            slot->pos = 0;
        }
        return out;
    }

    if (slot->cmd == 0x90 && slot->type == SAM_SPI_DEV_W25Q128JV) {
        uint8_t out = (((slot->pos++ + (slot->addr & 1U)) & 1U) == 0) ? 0xEF : 0x17;
        return out;
    }

    if (slot->cmd == 0xAB && slot->type == SAM_SPI_DEV_W25Q128JV) {
        return 0x17;
    }

    if (slot->cmd == 0x05) {
        return is_flash ? slot->status : (slot->mode_reg & 0xC0U);
    }
    if (slot->cmd == 0x35 && is_flash) {
        return slot->status2;
    }
    if (slot->cmd == 0x15 && slot->type == SAM_SPI_DEV_W25Q128JV) {
        return slot->status3;
    }

    if (slot->cmd == 0x01) {
        if (!is_flash) {
            uint8_t m = tx & 0xC0U;
            if (m != 0xC0U) { /* 0xC0 is reserved on 23LC1024 */
                slot->mode_reg = m;
            }
        } else if (slot->status & 0x02U) {
            slot->status = (slot->status & 0x03U) | (tx & ~0x03U);
            slot->status &= ~0x02U;
        }
        slot->state = 6;
        return 0xFF;
    }
    if (slot->cmd == 0x31 && is_flash) {
        if (slot->status & 0x02U) {
            slot->status2 = tx;
            slot->status &= ~0x02U;
        }
        slot->state = 6;
        return 0xFF;
    }
    if (slot->cmd == 0x11 && slot->type == SAM_SPI_DEV_W25Q128JV) {
        if (slot->status & 0x02U) {
            slot->status3 = tx;
            slot->status &= ~0x02U;
        }
        slot->state = 6;
        return 0xFF;
    }

    if (slot->cmd == 0x03 || slot->cmd == 0x0B) {
        if (slot->type == SAM_SPI_DEV_23LC1024) {
            uint8_t m = slot->mode_reg & 0xC0U;
            if (m == 0x00U) { /* Byte mode: 1 byte only */
                uint8_t v = (slot->pos == 0) ? slot->mem[slot->addr % slot->size] : 0xFF;
                slot->pos++;
                return v;
            } else if (m == 0x80U) { /* 32-byte Page wrap */
                uint32_t pbase = (slot->addr % slot->size) & ~0x1FU;
                uint32_t idx = pbase | ((slot->addr + slot->pos++) & 0x1FU);
                return slot->mem[idx];
            }
        }
        uint32_t idx = (slot->addr + slot->pos++) % slot->size;
        return slot->mem[idx];
    }

    if (slot->cmd == 0x02) {
        if (is_flash) {
            if (slot->status & 0x02U) {
                uint32_t page_base = (slot->addr % slot->size) & ~0xFFU;
                uint32_t idx = page_base | ((slot->addr + slot->pos) & 0xFFU);
                slot->mem[idx] &= tx;
            }
        } else if (slot->type == SAM_SPI_DEV_23LC1024) {
            uint8_t m = slot->mode_reg & 0xC0U;
            if (m == 0x00U) { /* Byte mode */
                if (slot->pos == 0) {
                    slot->mem[slot->addr % slot->size] = tx;
                }
            } else if (m == 0x80U) { /* 32-byte Page wrap */
                uint32_t pbase = (slot->addr % slot->size) & ~0x1FU;
                uint32_t idx = pbase | ((slot->addr + slot->pos) & 0x1FU);
                slot->mem[idx] = tx;
            } else { /* Sequential mode */
                uint32_t idx = (slot->addr + slot->pos) % slot->size;
                slot->mem[idx] = tx;
            }
        } else {
            uint32_t idx = (slot->addr + slot->pos) % slot->size;
            slot->mem[idx] = tx;
        }
        slot->pos++;
        return 0xFF;
    }

    return 0xFF;
}

static uint64_t sam_spi_read(void *opaque, hwaddr offset, unsigned size)
{
    SamSpiState *s = SAM_SPI(opaque);
    uint32_t val = 0;

    switch (offset) {
    case SPI_MR:
        return s->mr;
    case SPI_RDR:
        val = s->rdr;
        s->sr &= ~SPI_SR_RDRF;
        sam_spi_update_irq(s);
        return val;
    case SPI_SR:
        val = s->sr;
        s->sr &= ~SPI_SR_OVRES; /* Read-to-Clear per DS60001527D §41.8.5 */
        sam_spi_update_irq(s);
        return val;
    case SPI_IMR:
        return s->imr;
    case SPI_WPMR:
        return s->wpmr;
    case SPI_WPSR:
        val = s->wpsr;
        s->wpsr = 0;
        return val;
    case 0xFC: /* SPI_VERSION */
        return 0x00000232U;
    default:
        if (offset >= SPI_CSR0 && offset <= SPI_CSR3 && (offset & 3) == 0) {
            return s->csr[(offset - SPI_CSR0) >> 2];
        }
        return 0;
    }
}

static void sam_spi_write(void *opaque, hwaddr offset, uint64_t value,
                          unsigned size)
{
    SamSpiState *s = SAM_SPI(opaque);
    uint32_t val32 = value;

    switch (offset) {
    case SPI_CR:
        if (s->wpmr & (1U << 2)) { /* WPCREN */
            s->wpsr = 1U | ((uint32_t)offset << 8);
            return;
        }
        if (val32 & SPI_CR_SWRST) {
            s->mr = 0;
            s->rdr = 0;
            s->sr = 0;
            s->imr = 0;
            memset(s->csr, 0, sizeof(s->csr));
            for (int i = 0; i < 4; i++) {
                sam_spi_slot_deselect(&s->slots[i]);
            }
            s->active_cs = -1;
            sam_spi_update_irq(s);
            return;
        }
        if (val32 & SPI_CR_LASTXFER) {
            if (s->active_cs >= 0 && s->active_cs < 4) {
                sam_spi_slot_deselect(&s->slots[s->active_cs]);
            }
            s->active_cs = -1;
        }
        if (val32 & SPI_CR_SPIEN) {
            s->sr |= SPI_SR_SPIENS | SPI_SR_TDRE | SPI_SR_TXEMPTY;
        }
        if (val32 & SPI_CR_SPIDIS) {
            if (s->active_cs >= 0 && s->active_cs < 4) {
                sam_spi_slot_deselect(&s->slots[s->active_cs]);
            }
            s->active_cs = -1;
            s->sr &= ~(SPI_SR_SPIENS | SPI_SR_TDRE | SPI_SR_TXEMPTY);
        }
        sam_spi_update_irq(s);
        break;
    case SPI_MR:
        if (s->wpmr & 1U) {
            s->wpsr = 1U | ((uint32_t)offset << 8);
            return;
        }
        s->mr = val32 & 0xFF0F00B7U;
        break;
    case SPI_TDR:
        if (!(s->sr & SPI_SR_SPIENS)) {
            return;
        }
        if (s->sr & SPI_SR_RDRF) {
            s->sr |= SPI_SR_OVRES;
        }
        uint32_t pcs = (s->mr & (1U << 1)) ? ((val32 >> 16) & 0xFU) : ((s->mr >> 16) & 0xFU);
        if (s->mr & (1U << 7)) { /* LLB */
            s->rdr = (val32 & 0xFFFFU) | (pcs << 16);
            if (s->active_cs >= 0 && s->active_cs < 4) {
                sam_spi_slot_deselect(&s->slots[s->active_cs]);
                s->active_cs = -1;
            }
        } else {
            int cs = sam_spi_decode_cs(pcs);
            if (cs != s->active_cs) {
                if (s->active_cs >= 0 && s->active_cs < 4) {
                    sam_spi_slot_deselect(&s->slots[s->active_cs]);
                }
                s->active_cs = cs;
            }
            uint8_t rx = 0xFF;
            if (cs >= 0 && cs < 4) {
                rx = sam_spi_slot_xfer(&s->slots[cs], (uint8_t)(val32 & 0xFFU));
            }
            s->rdr = (uint32_t)rx | (pcs << 16);
        }
        s->sr |= SPI_SR_RDRF | SPI_SR_TDRE | SPI_SR_TXEMPTY;
        sam_spi_update_irq(s);
        break;
    case SPI_IER:
        if (s->wpmr & (1U << 1)) { /* WPITEN */
            s->wpsr = 1U | ((uint32_t)offset << 8);
            return;
        }
        s->imr |= val32 & 0x0000070FU;
        sam_spi_update_irq(s);
        break;
    case SPI_IDR:
        if (s->wpmr & (1U << 1)) { /* WPITEN */
            s->wpsr = 1U | ((uint32_t)offset << 8);
            return;
        }
        s->imr &= ~(val32 & 0x0000070FU);
        sam_spi_update_irq(s);
        break;
    case SPI_WPMR:
        if ((val32 & 0xFFFFFF00U) == SPI_WPKEY) {
            s->wpmr = val32 & 0x07U;
        } else if (s->wpmr & 0x07U) {
            s->wpsr = 1U | (0xE4U << 8);
        }
        break;
    default:
        if (offset >= SPI_CSR0 && offset <= SPI_CSR3 && (offset & 3) == 0) {
            if (s->wpmr & 1U) {
                s->wpsr = 1U | ((uint32_t)offset << 8);
                return;
            }
            s->csr[(offset - SPI_CSR0) >> 2] = val32;
        }
        break;
    }
}

static const MemoryRegionOps sam_spi_ops = {
    .read = sam_spi_read,
    .write = sam_spi_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

static void sam_spi_init_slots(SamSpiState *s)
{
    static const struct {
        SamSpiMemType type;
        uint32_t size;
    } defaults[4] = {
        { SAM_SPI_DEV_W25Q128JV,   16U * 1024U * 1024U }, /* CS0: 16 MB Flash */
        { SAM_SPI_DEV_SST26VF064B,  8U * 1024U * 1024U }, /* CS1:  8 MB Flash */
        { SAM_SPI_DEV_23LC1024,   128U * 1024U         }, /* CS2: 128 KB SRAM */
        { SAM_SPI_DEV_APS6404L,     8U * 1024U * 1024U }, /* CS3:  8 MB PSRAM */
    };
    for (int i = 0; i < 4; i++) {
        s->slots[i].type = defaults[i].type;
        s->slots[i].size = defaults[i].size;
        s->slots[i].cmd = 0;
        s->slots[i].state = 0;
        s->slots[i].addr = 0;
        s->slots[i].pos = 0;
        s->slots[i].status = 0;
        s->slots[i].status2 = (defaults[i].type == SAM_SPI_DEV_SST26VF064B) ? 0x08 : 0x00;
        s->slots[i].status3 = 0;
        s->slots[i].mode_reg = 0x40; /* 23LC1024 Sequential Mode */
        s->slots[i].deep_pd = false;
        s->slots[i].reset_en = false;
        if (s->slots[i].mem) {
            memset(s->slots[i].mem, sam_spi_is_flash(defaults[i].type) ? 0xFF : 0x00,
                   defaults[i].size);
        }
    }
}

static void sam_spi_reset(DeviceState *dev)
{
    SamSpiState *s = SAM_SPI(dev);
    s->mr = 0;
    s->rdr = 0;
    s->sr = 0;
    s->imr = 0;
    memset(s->csr, 0, sizeof(s->csr));
    s->wpmr = 0;
    s->wpsr = 0;
    s->active_cs = -1;
    sam_spi_init_slots(s);
    qemu_set_irq(s->irq, 0);
}

static void sam_spi_realize(DeviceState *dev, Error **errp)
{
    SamSpiState *s = SAM_SPI(dev);
    sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->irq);
    memory_region_init_io(&s->iomem, OBJECT(dev), &sam_spi_ops, s,
                          TYPE_SAM_SPI, 0x100);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->iomem);
}

static const VMStateDescription vmstate_sam_spi = {
    .name = TYPE_SAM_SPI,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(mr, SamSpiState),
        VMSTATE_UINT32(rdr, SamSpiState),
        VMSTATE_UINT32(sr, SamSpiState),
        VMSTATE_UINT32(imr, SamSpiState),
        VMSTATE_UINT32_ARRAY(csr, SamSpiState, 4),
        VMSTATE_UINT32(wpmr, SamSpiState),
        VMSTATE_UINT32(wpsr, SamSpiState),
        VMSTATE_END_OF_LIST()
    }
};

static void sam_spi_class_init(ObjectClass *oc, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(oc);
    device_class_set_legacy_reset(dc, sam_spi_reset);
    dc->realize = sam_spi_realize;
    dc->vmsd = &vmstate_sam_spi;
}

static const TypeInfo sam_spi_info = {
    .name = TYPE_SAM_SPI,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamSpiState),
    .class_init = sam_spi_class_init,
};

static void sam_spi_register_types(void)
{
    type_register_static(&sam_spi_info);
}

type_init(sam_spi_register_types)
