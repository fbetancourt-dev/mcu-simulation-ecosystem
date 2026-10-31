/*
 * Microchip ATSAME70 D-Cache & DMA Visibility Controller Model
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAM_CACHE_H
#define HW_ARM_SAM_CACHE_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAM_CACHE "sam-same70-cache"
OBJECT_DECLARE_SIMPLE_TYPE(SamCacheState, SAM_CACHE)

#define SAM_CACHE_LINE_SIZE 32
#define SAM_CACHE_NUM_LINES 32 /* 1024 bytes buffer tracked */

typedef struct {
    uint8_t cpu_cache[SAM_CACHE_LINE_SIZE];
    uint8_t sram_phys[SAM_CACHE_LINE_SIZE];
    bool cpu_valid;
    bool cpu_dirty;
    bool dma_written;
} SamCacheLine;

struct SamCacheState {
    SysBusDevice parent_obj;
    MemoryRegion iomem;
    MemoryRegion buf_iomem;

    uint32_t ctrl;
    uint32_t status;
    uint32_t last_inv_addr;
    uint32_t last_cln_addr;
    uint32_t dma_rd_offset;

    SamCacheLine lines[SAM_CACHE_NUM_LINES];
};

void sam_cache_maintenance(void *opaque, uint32_t op, uint32_t addr);
void qemu_arm_cache_maintenance_hook(uint32_t op, uint32_t addr);

#endif
