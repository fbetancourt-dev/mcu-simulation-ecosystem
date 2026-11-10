/*
 * Microchip SAMD PORT (I/O Pin Controller & Pin Multiplexer) Model for QEMU
 *
 * Implements PORT for ATSAMD20 / ATSAMD21 / ATSAMD51:
 * - Base address: 0x41004400, Size: 0x200
 * - Groups: Port A (Group 0, 0x00..0x7F), Port B (Group 1, 0x80..0xFF)
 * - Atomic DIRSET/DIRCLR/DIRTGL and OUTSET/OUTCLR/OUTTGL
 * - Gated IN register (via PINCFG.INEN and pull-up/down)
 * - PMUX (Peripheral Multiplexing) functions A..H (PMUXE/PMUXO)
 * - PINCFG (PMUXEN, INEN, PULLEN, DRVSTR) with 0x47 mask
 * - Batch atomic WRCONFIG register supporting lower/upper pin groups
 *
 * Conforms strictly to Microchip DS60001504 §21 and SAMD20 CMSIS component/port.h.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD_PORT_H
#define HW_ARM_SAMD_PORT_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAMD_PORT "samd-port"
OBJECT_DECLARE_SIMPLE_TYPE(SAMDPortState, SAMD_PORT)

#define SAMD_PORT_NUM_GROUPS 2
#define SAMD_PORT_PINS_PER_GROUP 32

/* Bit Definitions from Microchip component/port.h */
#define PORT_PINCFG_PMUXEN          (1 << 0)
#define PORT_PINCFG_INEN            (1 << 1)
#define PORT_PINCFG_PULLEN          (1 << 2)
#define PORT_PINCFG_DRVSTR          (1 << 6)
#define PORT_PINCFG_MASK            0x47U

#define PORT_PMUX_PMUXE_MASK        0x0FU
#define PORT_PMUX_PMUXO_MASK        0xF0U
#define PORT_PMUX_MASK              0xFFU

#define PORT_WRCONFIG_PINMASK_MASK  0x0000FFFFU
#define PORT_WRCONFIG_PMUXEN        (1U << 16)
#define PORT_WRCONFIG_INEN          (1U << 17)
#define PORT_WRCONFIG_PULLEN        (1U << 18)
#define PORT_WRCONFIG_DRVSTR        (1U << 22)
#define PORT_WRCONFIG_PMUX_POS      24
#define PORT_WRCONFIG_PMUX_MASK     (0x0FU << PORT_WRCONFIG_PMUX_POS)
#define PORT_WRCONFIG_WRPMUX        (1U << 28)
#define PORT_WRCONFIG_WRPINCFG      (1U << 30)
#define PORT_WRCONFIG_HWSEL         (1U << 31)
#define PORT_WRCONFIG_MASK          0xDF47FFFFU

typedef struct SAMDPortGroup {
    uint32_t dir;
    uint32_t out;
    uint32_t in_ext;
    uint32_t in_ext_driven; /* Bitmask indicating which pins are actively driven by external stimulus */
    uint32_t ctrl;
    uint8_t  pmux[16];   /* 16 bytes: 2 pins per byte (even=[3:0], odd=[7:4]) */
    uint8_t  pincfg[32]; /* 32 bytes: 1 byte per pin */
} SAMDPortGroup;

struct SAMDPortState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;

    SAMDPortGroup groups[SAMD_PORT_NUM_GROUPS];

    /* Output lines to drive external peripherals (e.g. EIC EXTINT) */
    qemu_irq extint[16];
};

void samd_port_set_pin_input(SAMDPortState *s, int group, int pin, bool level);
void samd_port_release_pin_input(SAMDPortState *s, int group, int pin);

#endif /* HW_ARM_SAMD_PORT_H */
