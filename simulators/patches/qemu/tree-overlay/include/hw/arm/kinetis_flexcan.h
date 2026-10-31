/*
 * NXP Kinetis FlexCAN Controller Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_KINETIS_FLEXCAN_H
#define HW_ARM_KINETIS_FLEXCAN_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_KINETIS_FLEXCAN "kinetis-flexcan"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisFlexcanState, KINETIS_FLEXCAN)

#define KINETIS_FLEXCAN_NUM_MB 16

typedef struct KinetisMessageBuffer {
    uint32_t cs;
    uint32_t id;
    uint32_t data[2];
    bool rx_locked;
} KinetisMessageBuffer;

struct KinetisFlexcanState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq_mb;
    qemu_irq irq_busoff;

    uint32_t mcr;
    uint32_t ctrl1;
    uint32_t timer;
    uint32_t rxmgmask;
    uint32_t rx14mask;
    uint32_t rx15mask;
    uint32_t ecr;
    uint32_t esr1;
    uint32_t imask1;
    uint32_t iflag1;
    uint32_t rximr[KINETIS_FLEXCAN_NUM_MB];

    KinetisMessageBuffer mb[KINETIS_FLEXCAN_NUM_MB];

    char *name;
};

void kinetis_flexcan_rx_frame(KinetisFlexcanState *s, int src_mb, uint32_t raw_id,
                              bool ide, bool rtr, uint8_t dlc,
                              uint32_t data0, uint32_t data1);

#endif
