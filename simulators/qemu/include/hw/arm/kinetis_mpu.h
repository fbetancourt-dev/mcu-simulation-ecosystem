/*
 * NXP Kinetis Memory Protection Unit (MPU) Emulation Model
 *
 * Implements hardware access control, 12 Region Descriptors (RGD0..RGD11),
 * Master General Purpose Control, Alternate Access Control (RGDAAC),
 * Slave Port Error Status (CESR.SPERR w1c), Error Address (EARx), and
 * Error Detail (EDRx) registers.
 *
 * Silicon Invariants per NXP Ref Manual K64P144M120SF5RM Ch. 20:
 * - Word0/Word1/Word2 write atomically clears Word3.VLD
 * - RGDAAC writes update Word2 permissions WITHOUT invalidating Word3.VLD
 * - SPERR is Write-1-to-Clear (W1C)
 * - EAR/EDR latching adheres to First-Error-Holds until cleared by SPERR
 * - 32-byte alignment: Start bits [4:0]=0, End bits [4:0]=0x1F
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_KINETIS_MPU_H
#define HW_ARM_KINETIS_MPU_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_KINETIS_MPU "kinetis-mpu"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisMPUState, KINETIS_MPU)

#define KINETIS_MPU_NUM_REGIONS 12
#define KINETIS_MPU_NUM_SLAVES  5

typedef struct KinetisMPURegion {
    uint32_t word0; /* Start Address [31:5], bits [4:0] forced to 0 */
    uint32_t word1; /* End Address [31:5], bits [4:0] forced to 0x1F */
    uint32_t word2; /* Bus Master Permissions (M0..M3: User/Sup rwx; M4..M7: re/we) */
    uint32_t word3; /* bit 0: VLD, bits [23:16]: PIDMASK, bits [31:24]: PID */
} KinetisMPURegion;

struct KinetisMPUState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;

    /* Control / Error Status Register */
    uint32_t cesr;

    /* Error Address & Detail Registers per Slave Port (0..4) */
    uint32_t ear[KINETIS_MPU_NUM_SLAVES];
    uint32_t edr[KINETIS_MPU_NUM_SLAVES];

    /* 12 Region Descriptors */
    KinetisMPURegion regions[KINETIS_MPU_NUM_REGIONS];
};

/* Hardware access check API */
bool kinetis_mpu_check_access(KinetisMPUState *s, hwaddr addr, unsigned size,
                              int master_id, bool is_write, bool is_supervisor,
                              bool is_code);

#endif /* HW_ARM_KINETIS_MPU_H */
