/*
 * NXP Kinetis 16-bit SAR ADC & Programmable Delay Block (PDB)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_ARM_KINETIS_ADC_H
#define HW_ARM_KINETIS_ADC_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_KINETIS_ADC "kinetis-adc"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisAdcState, KINETIS_ADC)

#define TYPE_KINETIS_PDB "kinetis-pdb"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisPdbState, KINETIS_PDB)

/* ADC Register Offsets */
#define KINETIS_ADC_SC1A     0x00
#define KINETIS_ADC_SC1B     0x04
#define KINETIS_ADC_CFG1     0x08
#define KINETIS_ADC_CFG2     0x0C
#define KINETIS_ADC_RA       0x10
#define KINETIS_ADC_RB       0x14
#define KINETIS_ADC_CV1      0x18
#define KINETIS_ADC_CV2      0x1C
#define KINETIS_ADC_SC2      0x20
#define KINETIS_ADC_SC3      0x24
#define KINETIS_ADC_PDR      0x30

struct KinetisAdcState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq;
    qemu_irq dma_req;

    uint32_t sc1a;
    uint32_t sc1b;
    uint32_t cfg1;
    uint32_t cfg2;
    uint32_t ra;
    uint32_t rb;
    uint32_t cv1;
    uint32_t cv2;
    uint32_t sc2;
    uint32_t sc3;
    uint32_t pdr;
};

/* PDB Register Offsets */
#define KINETIS_PDB_SC       0x00
#define KINETIS_PDB_MOD      0x04
#define KINETIS_PDB_CNT      0x08
#define KINETIS_PDB_IDLY     0x0C
#define KINETIS_PDB_CH0C1    0x10
#define KINETIS_PDB_CH0S     0x14
#define KINETIS_PDB_CH0DLY0  0x18

struct KinetisPdbState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq;

    uint32_t sc;
    uint32_t mod;
    uint32_t cnt;
    uint32_t idly;
    uint32_t ch0c1;
    uint32_t ch0s;
    uint32_t ch0dly0;
};

#endif
