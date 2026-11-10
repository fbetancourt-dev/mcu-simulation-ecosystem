/*
 * Microchip SAMD External Interrupt Controller (EIC) Model for QEMU
 *
 * Implements EIC for ATSAMD20 / ATSAMD21:
 * - 16 external interrupt lines (EXTINT[15:0])
 * - Sense modes: NONE (0), RISE (1), FALL (2), BOTH (3), HIGH (4), LOW (5)
 * - Continuous level detection (HIGH / LOW persistent re-latch while level active)
 * - Persistent pin_level tracking across ENABLE toggles
 * - Byte/halfword access decoding (8-bit, 16-bit, 32-bit MMIO) across 0x00..0x1C
 * - Atomic INTENSET / INTENCLR
 * - W1C INTFLAG semantics
 * - SWRST and ENABLE synchronization
 * - Enable-protected registers (EVCTRL, CONFIG0, CONFIG1, NMICTRL) per DS60001504 sec 20.8.5 / 21.6.5
 * - Discrete event_out qemu_irq lines
 * - Formal Signal Coupling Abstraction: In ATSAMD20 SoC, physical EXTINT[n] input
 *   lines are driven via PORTA.OUT transitions to samd_eic_set_extint() as an
 *   architectural emulation abstraction for PMUX/PINCFG to ensure zero-overhead
 *   and deterministic bare-metal unit testing.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD_EIC_H
#define HW_ARM_SAMD_EIC_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAMD_EIC "samd-eic"
OBJECT_DECLARE_SIMPLE_TYPE(SAMDEICState, SAMD_EIC)

#define SAMD_EIC_NUM_LINES 16

/* Sense configurations */
#define SAMD_EIC_SENSE_NONE 0
#define SAMD_EIC_SENSE_RISE 1
#define SAMD_EIC_SENSE_FALL 2
#define SAMD_EIC_SENSE_BOTH 3
#define SAMD_EIC_SENSE_HIGH 4
#define SAMD_EIC_SENSE_LOW  5

struct SAMDEICState {
    /*< private >*/
    SysBusDevice parent_obj;

    /* Properties */
    bool is_v2;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq; /* v1 multiplexed IRQ */
    qemu_irq extint_irq[SAMD_EIC_NUM_LINES]; /* v2 discrete IRQs (NVIC 12..27) */
    qemu_irq nmi_irq;
    qemu_irq event_out[SAMD_EIC_NUM_LINES];

    /* Registers */
    uint8_t  ctrl;       /* 0x00: CTRL / CTRLA */
    uint8_t  status;     /* 0x01: STATUS (v1: SYNCBUSY bit 7) */
    uint8_t  nmictrl;    /* 0x02: NMISENSE (bits 2:0), NMIFILTEN (bit 3) */
    uint8_t  nmiflag;    /* 0x03: NMI (bit 0, W1C) */
    uint32_t syncbusy;   /* v2: 0x04 SYNCBUSY */
    uint32_t evctrl;     /* EXTINTEO[15:0] (Enable-Protected) */
    uint32_t inten;      /* INTENCLR / INTENSET */
    uint32_t intflag;    /* INTFLAG (W1C) */
    uint32_t wakeup;     /* WAKEUP[15:0] */
    uint32_t asynch;     /* v2: 0x18 ASYNCH */
    uint32_t config[2];  /* CONFIG0, CONFIG1 (Enable-Protected) */
    uint32_t pinstate;   /* v2: 0x38 PINSTATE */

    /* Line state tracking */
    uint16_t pin_level;     /* Mirrors physical EXTINT pin levels continuously */
    uint8_t  nmi_pin_level; /* Mirrors physical NMI pin level continuously */

    /*
     * Architectural boundary note (DS60001504 §26.6.2 / §29.6.3.1):
     * FILTENx and NMIFILTEN bits are faithfully stored and read back per register
     * spec (Refinement 1). Full periodic 3-sample majority voting clocked by
     * GCLK_EIC requires a cycle-level clock model; in this event-driven QEMU
     * model, 0->1 transitions emit LOG_GUEST_ERROR (Refinement 2) and propagate
     * unfiltered to preserve deterministic edge detection.
     */

    /* Lockout violation flag for negative controls */
    bool write_lockout_violation;
};

void samd_eic_set_extint(SAMDEICState *s, int line, int level);
void samd_eic_set_nmi(SAMDEICState *s, int level);

#endif /* HW_ARM_SAMD_EIC_H */
