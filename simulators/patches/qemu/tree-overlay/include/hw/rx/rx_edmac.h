/*
 * Renesas RX66N Ethernet DMA Controller (EDMAC) & Controller (ETHERC)
 *
 * Hardware Manual: RX66N Group User's Manual: Hardware (R01UH0852EJ)
 * Chapter 36: Ethernet Controller (ETHERC)
 * Chapter 37: Ethernet DMA Controller (EDMAC)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_RX_RX_EDMAC_H
#define HW_RX_RX_EDMAC_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_RX_EDMAC "rx-edmac"
OBJECT_DECLARE_SIMPLE_TYPE(RxEDMACState, RX_EDMAC)

/* EDMAC Register Offsets (Base 0x000C0000) */
#define EDMAC_EDMR      0x0000
#define EDMAC_EDTRR     0x0008
#define EDMAC_EDRRR     0x0010
#define EDMAC_TDLAR     0x0018
#define EDMAC_RDLAR     0x0020
#define EDMAC_EESR      0x0028
#define EDMAC_EESIPR    0x0030
#define EDMAC_TRSCER    0x0038
#define EDMAC_TFTR      0x0048
#define EDMAC_FDR       0x004C
#define EDMAC_RMCR      0x0058
#define EDMAC_TFUCR     0x0064
#define EDMAC_RFOCR     0x0068

/* ETHERC Register Offsets (Base 0x000C0100) */
#define ETHERC_ECMR     0x0100
#define ETHERC_RFLR     0x0108
#define ETHERC_ECSR     0x0110
#define ETHERC_ECSIPR   0x0118
#define ETHERC_PIR      0x0120
#define ETHERC_PSR      0x0128
#define ETHERC_RDMLR    0x0140
#define ETHERC_IPGR     0x0150
#define ETHERC_APR      0x0154
#define ETHERC_MPR      0x0158
#define ETHERC_MAHR     0x01C0
#define ETHERC_MALR     0x01C8

/* EDMAC Descriptor Structure (Little-Endian in RAM) */
typedef struct {
    uint32_t status;
    uint16_t size;
    uint16_t res;
    uint32_t buf_p;
    uint32_t next;
} QEMU_PACKED RxEDMACDesc;

struct RxEDMACState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq;

    /* EDMAC Registers */
    uint32_t edmr;
    uint32_t edtrr;
    uint32_t edrrr;
    uint32_t tdlar;
    uint32_t rdlar;
    uint32_t eesr;
    uint32_t eesipr;
    uint32_t trscer;
    uint32_t tftr;
    uint32_t fdr;
    uint32_t rmcr;
    uint32_t tfucr;
    uint32_t rfocr;

    /* ETHERC Registers */
    uint32_t ecmr;
    uint32_t rflr;
    uint32_t ecsr;
    uint32_t ecsipr;
    uint32_t pir;
    uint32_t psr;
    uint32_t rdmlr;
    uint32_t ipgr;
    uint32_t apr;
    uint32_t mpr;
    uint32_t mahr;
    uint32_t malr;
};

#endif
