/*
 * Microchip SAMD NVMCTRL (Flash Memory Controller) QEMU Header
 *
 * Supports:
 * - NVMCTRL v1: ATSAMD20 (256KB, 64B page, 256B row, 16 regions, CTRLA command)
 * - NVMCTRL v2: ATSAMD51 (512KB, 512B page, 8KB block, 32 regions, CTRLB command)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD_NVMCTRL_H
#define HW_ARM_SAMD_NVMCTRL_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAMD_NVMCTRL "samd-nvmctrl"
OBJECT_DECLARE_SIMPLE_TYPE(SAMDNVMCtrlState, SAMD_NVMCTRL)

#define SAMD_NVMCTRL_PAGE_BUF_MAX 512

typedef enum {
    SAMD_NVMCTRL_VERSION_V1 = 1, /* ATSAMD20 / SAMD21 */
    SAMD_NVMCTRL_VERSION_V2 = 2, /* ATSAMD51 / SAME54 */
} SAMDNVMCtrlVersion;

struct SAMDNVMCtrlState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    MemoryRegion *flash_mr; /* Pointer to SoC Flash memory region */
    uint8_t *flash_data;    /* Pointer to host backing storage for flash */
    uint32_t flash_size;

    qemu_irq irq;
    qemu_irq irq_smee; /* SAMD51 SmartEEPROM interrupt */

    /* Config properties */
    uint8_t version;
    uint32_t page_size;
    uint32_t row_or_block_size;
    uint32_t total_pages;

    /* Hardware Registers */
    uint16_t ctrla;
    uint32_t ctrlb;
    uint32_t param;
    uint16_t inten;
    uint16_t intflag;
    uint16_t status;
    uint32_t addr;
    uint32_t lock_or_runlock;

    /* Volatile Internal Page Buffer */
    uint8_t page_buffer[SAMD_NVMCTRL_PAGE_BUF_MAX];
    uint32_t page_buffer_addr; /* Page-aligned base address of current buffer */
    bool buffer_loaded;

    /* Non-volatile backing & power-loss fault injection */
    const char *backing_path;
    uint32_t backing_size;
    uint32_t write_op_count;
    uint32_t fault_on_write_n;
    uint32_t fault_tear_bytes;
};

/* Hook for SoC flash write interception */
void samd_nvmctrl_flash_write(SAMDNVMCtrlState *s, hwaddr offset, uint32_t val, unsigned size);

#endif /* HW_ARM_SAMD_NVMCTRL_H */
