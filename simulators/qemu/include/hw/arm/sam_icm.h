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

#ifndef HW_ARM_SAM_ICM_H
#define HW_ARM_SAM_ICM_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAM_ICM "sam-icm"
OBJECT_DECLARE_SIMPLE_TYPE(SamICMState, SAM_ICM)

/* Register Offsets */
#define SAM_ICM_CFG     0x00  /* Configuration Register */
#define SAM_ICM_CTRL    0x04  /* Control Register (WO) */
#define SAM_ICM_SR      0x08  /* Status Register (RO) */
#define SAM_ICM_CDBCR   0x0C  /* Configuration/Descriptor Bus Conflict Register */
#define SAM_ICM_IER     0x10  /* Interrupt Enable Register (WO) */
#define SAM_ICM_IDR     0x14  /* Interrupt Disable Register (WO) */
#define SAM_ICM_IMR     0x18  /* Interrupt Mask Register (RO) */
#define SAM_ICM_ISR     0x1C  /* Interrupt Status Register (RO, Clear-on-Read) */
#define SAM_ICM_UASR    0x20  /* Undefined Access Status Register (RO) */
#define SAM_ICM_DSCR    0x30  /* Region Descriptor Area Start Address */
#define SAM_ICM_HASH    0x34  /* Region Hash Area Start Address */
#define SAM_ICM_UIHVAL0 0x38  /* User Initial Hash Value 0 */
#define SAM_ICM_UIHVAL1 0x3C
#define SAM_ICM_UIHVAL2 0x40
#define SAM_ICM_UIHVAL3 0x44
#define SAM_ICM_UIHVAL4 0x48
#define SAM_ICM_UIHVAL5 0x4C
#define SAM_ICM_UIHVAL6 0x50
#define SAM_ICM_UIHVAL7 0x54

/* ICM_CTRL bits */
#define SAM_ICM_CTRL_ENABLE   (1U << 0)
#define SAM_ICM_CTRL_DISABLE  (1U << 1)
#define SAM_ICM_CTRL_SWRST    (1U << 2)

/* ICM_ISR bits */
#define SAM_ICM_ISR_RHC_MASK  (0x0FU << 0)   /* Region Hash Completed (0..3) */
#define SAM_ICM_ISR_RDM_MASK  (0x0FU << 4)   /* Region Digest Mismatch (0..3) */
#define SAM_ICM_ISR_RBE_MASK  (0x0FU << 8)   /* Region Bus Error (0..3) */
#define SAM_ICM_ISR_RWC_MASK  (0x0FU << 12)  /* Region Wrap Condition (0..3) */
#define SAM_ICM_ISR_REC_MASK  (0x0FU << 16)  /* Region End of Monitoring (0..3) */
#define SAM_ICM_ISR_RSU_MASK  (0x0FU << 20)  /* Region Status Updated (0..3) */
#define SAM_ICM_ISR_URAD      (1U << 24)     /* Undefined Register Access Detection */

struct SamICMState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;

    uint32_t cfg;
    uint32_t ctrl;
    uint32_t sr;
    uint32_t cdbcr;
    uint32_t imr;
    uint32_t isr;
    uint32_t uasr;
    uint32_t dscr;
    uint32_t hash;
    uint32_t uihval[8];
};

#endif /* HW_ARM_SAM_ICM_H */
