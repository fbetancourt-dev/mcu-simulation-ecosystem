/*
 * Microchip ATSAME70 D-Cache & DMA Visibility Controller Model
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/core/sysbus.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "hw/arm/sam_cache.h"

#define SAM_COHERENT_SRAM_BASE 0x20038000
#define SAM_COHERENT_SRAM_SIZE (SAM_CACHE_LINE_SIZE * SAM_CACHE_NUM_LINES) /* 1024 bytes */

/* MMIO Register Offsets */
#define REG_CACHE_CTRL       0x00
#define REG_CACHE_INV        0x04
#define REG_CACHE_CLN        0x08
#define REG_CACHE_CLNINV     0x0C
#define REG_CACHE_SR         0x10
#define REG_CACHE_DMA_WR     0x14
#define REG_CACHE_DMA_RD     0x18

/* Status Flags */
#define SR_STALE_RX_READ     (1U << 0)
#define SR_DIRTY_TX_READ     (1U << 1)
#define SR_RING_WRAP         (1U << 2)
#define SR_RING_UBR          (1U << 3)

static SamCacheState *global_sam_cache = NULL;

void qemu_arm_cache_maintenance_hook(uint32_t op, uint32_t addr)
{
    if (global_sam_cache) {
        sam_cache_maintenance(global_sam_cache, op, addr);
    }
}

void sam_cache_maintenance(void *opaque, uint32_t op, uint32_t addr)
{
    SamCacheState *s = opaque;
    if (!s) return;

    if (addr >= SAM_COHERENT_SRAM_BASE && addr < (SAM_COHERENT_SRAM_BASE + SAM_COHERENT_SRAM_SIZE)) {
        uint32_t offset = addr - SAM_COHERENT_SRAM_BASE;
        uint32_t line_idx = (offset / SAM_CACHE_LINE_SIZE) % SAM_CACHE_NUM_LINES;
        SamCacheLine *l = &s->lines[line_idx];

        if (op == 0) { /* Invalidate (DCIMVAC) */
            l->cpu_valid = false;
            l->cpu_dirty = false;
            l->dma_written = false;
            s->last_inv_addr = addr;
        } else if (op == 1) { /* Clean (DCCMVAC) */
            if (l->cpu_dirty) {
                memcpy(l->sram_phys, l->cpu_cache, SAM_CACHE_LINE_SIZE);
                l->cpu_dirty = false;
            }
            s->last_cln_addr = addr;
        } else if (op == 2) { /* Clean and Invalidate (DCCIMVAC) */
            if (l->cpu_dirty) {
                memcpy(l->sram_phys, l->cpu_cache, SAM_CACHE_LINE_SIZE);
                l->cpu_dirty = false;
            }
            l->cpu_valid = false;
            l->dma_written = false;
            s->last_inv_addr = addr;
            s->last_cln_addr = addr;
        }
    }
}

/* MMIO Operations @ 0x40074000 */
static uint64_t sam_cache_mmio_read(void *opaque, hwaddr offset, unsigned size)
{
    SamCacheState *s = opaque;

    switch (offset) {
    case REG_CACHE_CTRL:
        return s->ctrl;
    case REG_CACHE_SR:
        return s->status;
    case REG_CACHE_INV:
        return s->last_inv_addr;
    case REG_CACHE_CLN:
        return s->last_cln_addr;
    case REG_CACHE_DMA_RD: {
        /* Reading this register returns physical SRAM word at dma_rd_offset */
        uint32_t buf_off = s->dma_rd_offset & (SAM_COHERENT_SRAM_SIZE - 1);
        uint32_t line_idx = (buf_off / SAM_CACHE_LINE_SIZE) % SAM_CACHE_NUM_LINES;
        uint32_t line_off = buf_off % SAM_CACHE_LINE_SIZE;
        SamCacheLine *l = &s->lines[line_idx];
        if (l->cpu_dirty) {
            s->status |= SR_DIRTY_TX_READ;
        }
        if (line_off <= SAM_CACHE_LINE_SIZE - 4) {
            return ldn_le_p(&l->sram_phys[line_off], 4);
        } else {
            uint32_t word = 0;
            for (int b = 0; b < 4; b++) {
                uint32_t b_off = (buf_off + b) & (SAM_COHERENT_SRAM_SIZE - 1);
                uint32_t b_line = (b_off / SAM_CACHE_LINE_SIZE) % SAM_CACHE_NUM_LINES;
                uint32_t b_idx  = b_off % SAM_CACHE_LINE_SIZE;
                word |= ((uint32_t)s->lines[b_line].sram_phys[b_idx]) << (b * 8);
            }
            return word;
        }
    }
    default:
        return 0;
    }
}

static void sam_cache_mmio_write(void *opaque, hwaddr offset, uint64_t val64, unsigned size)
{
    SamCacheState *s = opaque;
    uint32_t val = (uint32_t)val64;

    switch (offset) {
    case REG_CACHE_CTRL:
        s->ctrl = val;
        if (val & (1U << 2)) { /* Reset */
            s->status = 0;
            s->dma_rd_offset = 0;
            memset(s->lines, 0, sizeof(s->lines));
        }
        break;
    case REG_CACHE_INV:
        sam_cache_maintenance(s, 0, val);
        break;
    case REG_CACHE_CLN:
        sam_cache_maintenance(s, 1, val);
        break;
    case REG_CACHE_CLNINV:
        sam_cache_maintenance(s, 2, val);
        break;
    case REG_CACHE_SR:
        s->status &= ~val; /* W1C */
        break;
    case REG_CACHE_DMA_WR: {
        /* Injects a DMA write to physical SRAM buffer: format [offset_bytes:16 | val:16] */
        uint32_t buf_off = ((val >> 16) & 0x3FF) & (SAM_COHERENT_SRAM_SIZE - 1);
        uint8_t byte0 = val & 0xFF;
        uint8_t byte1 = (val >> 8) & 0xFF;

        /* Write byte 0 */
        uint32_t l0 = (buf_off / SAM_CACHE_LINE_SIZE) % SAM_CACHE_NUM_LINES;
        uint32_t off0 = buf_off % SAM_CACHE_LINE_SIZE;
        s->lines[l0].sram_phys[off0] = byte0;
        s->lines[l0].dma_written = true;

        /* Write byte 1 */
        uint32_t buf_off1 = (buf_off + 1) & (SAM_COHERENT_SRAM_SIZE - 1);
        uint32_t l1 = (buf_off1 / SAM_CACHE_LINE_SIZE) % SAM_CACHE_NUM_LINES;
        uint32_t off1 = buf_off1 % SAM_CACHE_LINE_SIZE;
        s->lines[l1].sram_phys[off1] = byte1;
        s->lines[l1].dma_written = true;
        break;
    }
    case REG_CACHE_DMA_RD: {
        /* Sets target offset for DMA read */
        uint32_t buf_off = (val & 0x3FF) & (SAM_COHERENT_SRAM_SIZE - 1);
        s->dma_rd_offset = buf_off;
        uint32_t line_idx = (buf_off / SAM_CACHE_LINE_SIZE) % SAM_CACHE_NUM_LINES;
        SamCacheLine *l = &s->lines[line_idx];
        if (l->cpu_dirty) {
            s->status |= SR_DIRTY_TX_READ;
        }
        break;
    }
    default:
        break;
    }
}

static const MemoryRegionOps sam_cache_mmio_ops = {
    .read = sam_cache_mmio_read,
    .write = sam_cache_mmio_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

/* Helper for single-byte read from a specific cache line */
static uint8_t sam_cache_line_read_byte(SamCacheState *s, uint32_t buf_off)
{
    uint32_t line_idx = (buf_off / SAM_CACHE_LINE_SIZE) % SAM_CACHE_NUM_LINES;
    uint32_t line_off = buf_off % SAM_CACHE_LINE_SIZE;
    SamCacheLine *l = &s->lines[line_idx];

    /* If DMA modified physical SRAM while line was valid in CPU, and CPU did not invalidate */
    if (l->dma_written && l->cpu_valid) {
        s->status |= SR_STALE_RX_READ;
        return l->cpu_cache[line_off];
    }

    if (!l->cpu_dirty && !l->cpu_valid) {
        /* Cache miss: load whole line from physical SRAM */
        memcpy(l->cpu_cache, l->sram_phys, SAM_CACHE_LINE_SIZE);
        l->cpu_valid = true;
        l->dma_written = false;
    }

    return l->cpu_cache[line_off];
}

/* Helper for single-byte write to a specific cache line */
static void sam_cache_line_write_byte(SamCacheState *s, uint32_t buf_off, uint8_t byte_val)
{
    uint32_t line_idx = (buf_off / SAM_CACHE_LINE_SIZE) % SAM_CACHE_NUM_LINES;
    uint32_t line_off = buf_off % SAM_CACHE_LINE_SIZE;
    SamCacheLine *l = &s->lines[line_idx];

    /* If line is not valid in cache, allocate and fill from physical SRAM before write */
    if (!l->cpu_valid && !l->cpu_dirty) {
        memcpy(l->cpu_cache, l->sram_phys, SAM_CACHE_LINE_SIZE);
    }

    l->cpu_cache[line_off] = byte_val;
    l->cpu_dirty = true;
    l->cpu_valid = true;
}

/* Coherent Buffer Operations @ 0x20038000 */
static uint64_t sam_cache_buf_read(void *opaque, hwaddr offset, unsigned size)
{
    SamCacheState *s = opaque;
    uint32_t buf_off = offset & (SAM_COHERENT_SRAM_SIZE - 1);
    uint32_t line_off = buf_off % SAM_CACHE_LINE_SIZE;

    /* Fast path: access stays entirely within a single 32-byte cache line */
    if (line_off + size <= SAM_CACHE_LINE_SIZE) {
        uint32_t line_idx = (buf_off / SAM_CACHE_LINE_SIZE) % SAM_CACHE_NUM_LINES;
        SamCacheLine *l = &s->lines[line_idx];

        if (l->dma_written && l->cpu_valid) {
            s->status |= SR_STALE_RX_READ;
            return ldn_le_p(&l->cpu_cache[line_off], size);
        }

        if (l->cpu_dirty || l->cpu_valid) {
            return ldn_le_p(&l->cpu_cache[line_off], size);
        }

        /* Cache miss: load whole line from physical SRAM */
        memcpy(l->cpu_cache, l->sram_phys, SAM_CACHE_LINE_SIZE);
        l->cpu_valid = true;
        l->dma_written = false;
        return ldn_le_p(&l->cpu_cache[line_off], size);
    }

    /* Multi-line split path: access spans across 32-byte cache line boundaries */
    uint64_t result = 0;
    for (unsigned i = 0; i < size; i++) {
        uint32_t byte_off = (buf_off + i) & (SAM_COHERENT_SRAM_SIZE - 1);
        uint8_t byte = sam_cache_line_read_byte(s, byte_off);
        result |= ((uint64_t)byte << (i * 8));
    }
    return result;
}

static void sam_cache_buf_write(void *opaque, hwaddr offset, uint64_t val64, unsigned size)
{
    SamCacheState *s = opaque;
    uint32_t buf_off = offset & (SAM_COHERENT_SRAM_SIZE - 1);
    uint32_t line_off = buf_off % SAM_CACHE_LINE_SIZE;

    /* Fast path: access stays entirely within a single 32-byte cache line */
    if (line_off + size <= SAM_CACHE_LINE_SIZE) {
        uint32_t line_idx = (buf_off / SAM_CACHE_LINE_SIZE) % SAM_CACHE_NUM_LINES;
        SamCacheLine *l = &s->lines[line_idx];

        if (!l->cpu_valid && !l->cpu_dirty) {
            memcpy(l->cpu_cache, l->sram_phys, SAM_CACHE_LINE_SIZE);
        }

        stn_le_p(&l->cpu_cache[line_off], size, val64);
        l->cpu_dirty = true;
        l->cpu_valid = true;
        return;
    }

    /* Multi-line split path: write byte-by-byte into respective cache lines */
    for (unsigned i = 0; i < size; i++) {
        uint32_t byte_off = (buf_off + i) & (SAM_COHERENT_SRAM_SIZE - 1);
        uint8_t byte_val = (val64 >> (i * 8)) & 0xFF;
        sam_cache_line_write_byte(s, byte_off, byte_val);
    }
}

static const MemoryRegionOps sam_cache_buf_ops = {
    .read = sam_cache_buf_read,
    .write = sam_cache_buf_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4, .unaligned = true },
};

static void sam_cache_reset(DeviceState *dev)
{
    SamCacheState *s = SAM_CACHE(dev);
    s->ctrl = 0;
    s->status = 0;
    s->last_inv_addr = 0;
    s->last_cln_addr = 0;
    s->dma_rd_offset = 0;
    memset(s->lines, 0, sizeof(s->lines));
}

static void sam_cache_init(Object *obj)
{
    SamCacheState *s = SAM_CACHE(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &sam_cache_mmio_ops, s,
                          "atsame70.cache-ctrl", 0x100);
    sysbus_init_mmio(sbd, &s->iomem);

    memory_region_init_io(&s->buf_iomem, obj, &sam_cache_buf_ops, s,
                          "atsame70.coherent-sram", SAM_COHERENT_SRAM_SIZE);
    sysbus_init_mmio(sbd, &s->buf_iomem);

    global_sam_cache = s;
}

static void sam_cache_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, sam_cache_reset);
}

static const TypeInfo sam_cache_info = {
    .name          = TYPE_SAM_CACHE,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamCacheState),
    .instance_init = sam_cache_init,
    .class_init    = sam_cache_class_init,
};

static void sam_cache_register_types(void)
{
    type_register_static(&sam_cache_info);
}

type_init(sam_cache_register_types)
