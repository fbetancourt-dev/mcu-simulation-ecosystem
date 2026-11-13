/*
 * NXP Kinetis Crossbar Switch (AXBS) Header
 *
 * Multi-master bus matrix arbiter connecting CPU, eDMA, Ethernet, and USB masters
 * to Flash, SRAM_L, SRAM_U, and peripheral bridge slaves.
 *
 * Reference: NXP K64/K66 Reference Manual (AXBS Chapter)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_KINETIS_AXBS_H
#define HW_ARM_KINETIS_AXBS_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_KINETIS_AXBS "kinetis-axbs"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisAXBSState, KINETIS_AXBS)

#define KINETIS_AXBS_NUM_SLAVES  5
#define KINETIS_AXBS_NUM_MASTERS 8

/* Master IDs */
#define AXBS_MASTER_CORE_CODE 0  /* Cortex-M4 I-Code Bus */
#define AXBS_MASTER_CORE_SYS  1  /* Cortex-M4 D-Code / System Bus */
#define AXBS_MASTER_EDMA      2  /* Enhanced Direct Memory Access */
#define AXBS_MASTER_ETHERNET  3  /* 10/100 Ethernet MAC */
#define AXBS_MASTER_USB       4  /* USB OTG Controller */

/* Slave Port IDs */
#define AXBS_SLAVE_FLASH      0  /* Flash Memory Controller */
#define AXBS_SLAVE_SRAM_L     1  /* Lower SRAM (0x1FFF0000) */
#define AXBS_SLAVE_SRAM_U     2  /* Upper SRAM (0x20000000) */
#define AXBS_SLAVE_AIPS0      3  /* Peripheral Bridge 0 (0x40000000) */
#define AXBS_SLAVE_AIPS1_GPIO 4  /* Peripheral Bridge 1 / Fast GPIO */

struct KinetisAXBSState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;

    /* Configuration Registers */
    uint32_t prs[KINETIS_AXBS_NUM_SLAVES];    /* Priority Registers */
    uint32_t crs[KINETIS_AXBS_NUM_SLAVES];    /* Control Registers */
    uint32_t mgpcr[KINETIS_AXBS_NUM_MASTERS]; /* Master General Purpose Control */

    /* Bus Contention & Arbitration Telemetry */
    uint32_t contention_events[KINETIS_AXBS_NUM_SLAVES];
    uint32_t arbitration_cycles[KINETIS_AXBS_NUM_SLAVES];
    uint8_t  last_master[KINETIS_AXBS_NUM_SLAVES];
    uint8_t  round_robin_counter[KINETIS_AXBS_NUM_SLAVES];
};

/* Hardware Arbitration & Bus Contention Injection API */
uint8_t kinetis_axbs_arbitrate(KinetisAXBSState *s, int slave_port, int master_id);
void kinetis_axbs_record_contention(KinetisAXBSState *s, int slave_port, int master1, int master2);

#endif /* HW_ARM_KINETIS_AXBS_H */
