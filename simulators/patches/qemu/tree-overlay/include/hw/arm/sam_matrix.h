/*
 * Microchip SAM Bus Matrix (MATRIX / HMATRIX) Peripheral Model
 *
 * Applicable to:
 * - ATSAME70 (Cortex-M7 AHB Bus Matrix @ 0x40088000)
 * - ATSAMD51 / PIC32CX (HSB Matrix @ 0x4100C000)
 *
 * Copyright (c) 2026 Francisco Betancourt
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_ARM_SAM_MATRIX_H
#define HW_ARM_SAM_MATRIX_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAM_MATRIX "sam-matrix"
OBJECT_DECLARE_SIMPLE_TYPE(SamMatrixState, SAM_MATRIX)

#define SAM_MATRIX_MAX_MASTERS 16
#define SAM_MATRIX_MAX_SLAVES  16

/* Register Offsets (ATSAME70 MATRIX) */
#define MATRIX_MCFG_BASE       0x0000 /* 0x00..0x3C */
#define MATRIX_SCFG_BASE       0x0040 /* 0x40..0x7C */
#define MATRIX_PRAS_BASE       0x0080 /* 0x80, 0x88, ... */
#define MATRIX_PRBS_BASE       0x0084 /* 0x84, 0x8C, ... */
#define MATRIX_MRCR            0x0100
#define MATRIX_CCFG_CAN0       0x0110
#define MATRIX_CCFG_SYSIO      0x0114
#define MATRIX_CCFG_PCCR       0x0118
#define MATRIX_CCFG_DYNCKG     0x011C
#define MATRIX_CCFG_USBMR      0x0120
#define MATRIX_CCFG_SMCNFCS    0x0124
#define MATRIX_WPMR            0x01E4
#define MATRIX_WPSR            0x01E8

#define MATRIX_WPMR_WPKEY      0x4D415400 /* "MAT" in bits [31:8] */
#define MATRIX_WPMR_WPEN       (1U << 0)
#define MATRIX_WPSR_WPVS       (1U << 0)

/* Register Offsets (SAMD51 / PIC32CX HMATRIX) */
#define HMATRIX_PRS_BASE       0x0080 /* 16 clusters of 8 bytes (PRAS + PRBS) */

struct SamMatrixState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;

    /* Configuration */
    bool is_hmatrix; /* true for SAMD51/PIC32CX, false for ATSAME70 */

    /* ATSAME70 MATRIX Registers */
    uint32_t mcfg[SAM_MATRIX_MAX_MASTERS];
    uint32_t scfg[SAM_MATRIX_MAX_SLAVES];
    uint32_t pras[SAM_MATRIX_MAX_SLAVES];
    uint32_t prbs[SAM_MATRIX_MAX_SLAVES];
    uint32_t mrcr;
    uint32_t ccfg_can0;
    uint32_t ccfg_sysio;
    uint32_t ccfg_pccr;
    uint32_t ccfg_dynckg;
    uint32_t ccfg_usbmr;
    uint32_t ccfg_smcnfcs;
    uint32_t wpmr;
    uint32_t wpsr;
};

#endif /* HW_ARM_SAM_MATRIX_H */
