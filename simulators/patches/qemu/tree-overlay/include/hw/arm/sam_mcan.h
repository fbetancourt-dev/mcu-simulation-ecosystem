/*
 * Microchip SAM E70 / S70 / V71 Bosch M_CAN (CAN-FD) Controller
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_ARM_SAM_MCAN_H
#define HW_ARM_SAM_MCAN_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAM_MCAN "sam-mcan"
OBJECT_DECLARE_SIMPLE_TYPE(SamMCANState, SAM_MCAN)

/* Bosch M_CAN Register Offsets */
#define MCAN_CREL       0x00
#define MCAN_ENDN       0x04
#define MCAN_DBTP       0x0C
#define MCAN_TEST       0x10
#define MCAN_RWD        0x14
#define MCAN_CCCR       0x18
#define MCAN_NBTP       0x1C
#define MCAN_TSCC       0x20
#define MCAN_TSCV       0x24
#define MCAN_TOCC       0x28
#define MCAN_TOCV       0x2C
#define MCAN_ECR        0x40
#define MCAN_PSR        0x44
#define MCAN_TDCR       0x48
#define MCAN_IR         0x50
#define MCAN_IE         0x54
#define MCAN_ILS        0x58
#define MCAN_ILE        0x5C
#define MCAN_GFC        0x80
#define MCAN_SIDFC      0x84
#define MCAN_XIDFC      0x88
#define MCAN_XIDAM      0x90
#define MCAN_HPMS       0x94
#define MCAN_NDAT1      0x98
#define MCAN_NDAT2      0x9C
#define MCAN_RXF0C      0xA0
#define MCAN_RXF0S      0xA4
#define MCAN_RXF0A      0xA8
#define MCAN_RXBC       0xAC
#define MCAN_RXF1C      0xB0
#define MCAN_RXF1S      0xB4
#define MCAN_RXF1A      0xB8
#define MCAN_RXESC      0xBC
#define MCAN_TXBC       0xC0
#define MCAN_TXFQS      0xC4
#define MCAN_TXESC      0xC8
#define MCAN_TXBAR      0xD0
#define MCAN_TXBCR      0xD4
#define MCAN_TXBTO      0xD8
#define MCAN_TXBCF      0xDC
#define MCAN_TXBTIE     0xE0
#define MCAN_TXBCIE     0xE4
#define MCAN_TXEFC      0xF0
#define MCAN_TXEFS      0xF4
#define MCAN_TXEFA      0xF8

struct SamMCANState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq[2];

    uint32_t crel;
    uint32_t endn;
    uint32_t dbtp;
    uint32_t test;
    uint32_t rwd;
    uint32_t cccr;
    uint32_t nbtp;
    uint32_t tscc;
    uint32_t tscv;
    uint32_t tocc;
    uint32_t tocv;
    uint32_t ecr;
    uint32_t psr;
    uint32_t tdcr;
    uint32_t ir;
    uint32_t ie;
    uint32_t ils;
    uint32_t ile;
    uint32_t rxf0c;
    uint32_t rxf0s;
    uint32_t rxf0a;
    uint32_t rxbc;
    uint32_t rxf1c;
    uint32_t rxf1s;
    uint32_t rxf1a;
    uint32_t txbc;
    uint32_t txfqs;
    uint32_t txbar;
    uint32_t txbcr;
    uint32_t txbto;
    uint32_t txbcf;
    uint32_t txbtie;
    uint32_t gfc;
    uint32_t sidfc;
    uint32_t xidfc;
    uint32_t xidam;
    uint32_t hpms;
    uint32_t ndat1;
    uint32_t ndat2;
    uint32_t rxesc;
    uint32_t txesc;
    uint32_t txbcie;
    uint32_t txefc;
    uint32_t txefs;
    uint32_t txefa;

    uint32_t msg_ram[2048];
};

#endif
