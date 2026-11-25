/*
 * NXP Kinetis Flash Memory Controller (FTFE) Header
 *
 * Implements Flash command execution, status monitoring, and Dual-Bank Swap Control (0x46)
 * for K64 (MK64FN1M0) and K66 (MK66FN2M0).
 *
 * Reference: NXP K64/K66 Reference Manual (FTFE Chapter)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_KINETIS_FTFE_H
#define HW_ARM_KINETIS_FTFE_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_KINETIS_FTFE "kinetis-ftfe"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisFTFEState, KINETIS_FTFE)

#define FTFE_FCCOB_COUNT 12

/* FTFE Swap Modes */
#define FTFE_SWAP_MODE_UNINITIALIZED 0x00
#define FTFE_SWAP_MODE_READY         0x01
#define FTFE_SWAP_MODE_UPDATE        0x02
#define FTFE_SWAP_MODE_UPDATE_ERASED 0x03
#define FTFE_SWAP_MODE_COMPLETE      0x04

/* FTFE Swap Control Sub-commands */
#define FTFE_SWAP_CTRL_INIT          0x01
#define FTFE_SWAP_CTRL_UPDATE        0x02
#define FTFE_SWAP_CTRL_COMPLETE      0x04
#define FTFE_SWAP_CTRL_REPORT        0x08

struct KinetisFTFEState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq;
    qemu_irq collision_irq;

    /* Registers */
    uint8_t fstat;
    uint8_t fcnfg;
    uint8_t fsec;
    uint8_t fopt;
    uint8_t fccob[FTFE_FCCOB_COUNT];
    uint8_t fprot[4];

    /* Dual-Bank Swap Internal State */
    uint8_t swap_mode;
    uint8_t current_swap_block;
    uint8_t next_swap_block;

    /* Flash Backing & Power-Loss Fault Injection */
    uint8_t *flash_data;
    uint32_t flash_size;
    const char *backing_path;
    uint32_t backing_size;
    uint32_t write_op_count;
    uint32_t fault_on_write_n;
    uint32_t fault_tear_bytes;
};

#endif /* HW_ARM_KINETIS_FTFE_H */
