/*
 * Microchip ATSAMD51 Direct Memory Access Controller (DMAC) Model for QEMU
 *
 * Silicon Architecture: Cortex-M4F, 32 channels, SRAM in-memory descriptors
 * Base: 0x4100A000, 5 dedicated IRQ lines (DMAC_0..3 and DMAC_OTHER)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD51_DMAC_H
#define HW_ARM_SAMD51_DMAC_H

#include "hw/core/sysbus.h"
#include "system/dma.h"
#include "qom/object.h"

#define TYPE_SAMD51_DMAC "samd51-dmac"
OBJECT_DECLARE_SIMPLE_TYPE(SAMD51DmacState, SAMD51_DMAC)

#define SAMD51_DMAC_CHANNELS 32
#define SAMD51_DMAC_DESC_SIZE 16

/* Global Register Offsets */
#define DMAC_CTRL        0x00
#define DMAC_CRCCTRL     0x02
#define DMAC_CRCDATAIN   0x04
#define DMAC_CRCCHKSUM   0x08
#define DMAC_CRCSTATUS   0x0C
#define DMAC_DBGCTRL     0x0D
#define DMAC_SWTRIGCTRL  0x10
#define DMAC_PRICTRL0    0x14
#define DMAC_INTPEND     0x20
#define DMAC_INTSTATUS   0x24
#define DMAC_BUSYCH      0x28
#define DMAC_PENDCH      0x2C
#define DMAC_ACTIVE      0x30
#define DMAC_BASEADDR    0x34
#define DMAC_WRBADDR     0x38

/* Channel Register Cluster Offsets (Base: 0x40 + ch * 0x10) */
#define DMAC_CH_CHCTRLA     0x00
#define DMAC_CH_CHCTRLB     0x04
#define DMAC_CH_CHPRILVL    0x05
#define DMAC_CH_CHEVCTRL    0x06
#define DMAC_CH_CHINTENCLR  0x0C
#define DMAC_CH_CHINTENSET  0x0D
#define DMAC_CH_CHINTFLAG   0x0E
#define DMAC_CH_CHSTATUS    0x0F

/* Bitfield definitions */
#define DMAC_CTRL_SWRST     (1U << 0)
#define DMAC_CTRL_DMAENABLE (1U << 1)
#define DMAC_CTRL_CRCENABLE (1U << 2)

#define DMAC_CHCTRLA_SWRST   (1U << 0)
#define DMAC_CHCTRLA_ENABLE  (1U << 1)

#define DMAC_INT_TERR   (1U << 0)
#define DMAC_INT_TCMPL  (1U << 1)
#define DMAC_INT_SUSP   (1U << 2)
#define DMAC_INT_MASK   (DMAC_INT_TERR | DMAC_INT_TCMPL | DMAC_INT_SUSP)

#define DMAC_CHSTATUS_PEND   (1U << 0)
#define DMAC_CHSTATUS_BUSY   (1U << 1)
#define DMAC_CHSTATUS_FERR   (1U << 2)
#define DMAC_CHSTATUS_CRCERR (1U << 3)

/* Descriptor BTCTRL bits */
#define BT_VALID   (1U << 0)
#define BT_EVOSEL  (3U << 1)
#define BT_BLOCKACT (3U << 3)
#define BT_BEATSIZE (3U << 8)
#define BT_SRCINC  (1U << 10)
#define BT_DSTINC  (1U << 11)
#define BT_STEPSEL (1U << 12)
#define BT_STEPSIZE (7U << 13)

typedef struct DmacChannel {
    uint32_t ctrla;
    uint8_t  ctrlb;
    uint8_t  prilvl;
    uint8_t  evctrl;
    uint8_t  inten;
    uint8_t  intflag;
    uint8_t  status;

    /* Working descriptor state */
    uint16_t btctrl;
    uint16_t btcnt;
    uint32_t srcaddr;
    uint32_t dstaddr;
    uint32_t descaddr;
} DmacChannel;

struct SAMD51DmacState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    AddressSpace *dma_as;

    /* 5 IRQ lines: 0=DMAC_0, 1=DMAC_1, 2=DMAC_2, 3=DMAC_3, 4=DMAC_OTHER */
    qemu_irq irq[5];

    uint16_t ctrl;
    uint16_t crcctrl;
    uint32_t crcdatain;
    uint32_t crcchksum;
    uint8_t  crcstatus;
    uint8_t  dbgctrl;
    uint32_t swtrigctrl;
    uint32_t prictrl0;
    uint32_t baseaddr;
    uint32_t wrbaddr;

    DmacChannel ch[SAMD51_DMAC_CHANNELS];
};

void samd51_dmac_trigger(SAMD51DmacState *s, unsigned trigger_src);

#endif /* HW_ARM_SAMD51_DMAC_H */
