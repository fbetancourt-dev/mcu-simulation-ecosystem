/*
 * Renesas RX66N / RX65N Event Link Controller (ELC)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_RX_RX_ELC_H
#define HW_RX_RX_ELC_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_RX_ELC "rx-elc"
OBJECT_DECLARE_SIMPLE_TYPE(RxELCState, RX_ELC)

/* Register Offsets (Base: 0x0008B100) */
#define RX_ELC_ELCR      0x00  /* Event Link Control Register */
#define RX_ELC_ELSR_BASE 0x01  /* ELSR0..ELSR57 (Offsets 0x01..0x3A) */
#define RX_ELC_ELSEGR    0x31  /* Software Event Generation Register (0x0008B131) */

/* ELCR Bits */
#define RX_ELCR_ELCON    0x80  /* Global Event Link Controller Enable */

struct RxELCState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;

    uint8_t elcr;
    uint8_t elsegr;
    uint8_t elsr[64];

    /* Output trigger IRQs to destination peripherals */
    qemu_irq s12ad_trg;  /* Trigger for S12AD ADC (Destination ELSR15) */
    qemu_irq dmaca_trg;  /* Trigger for DMACA DMA (Destination ELSR18/19) */
    qemu_irq dac_trg;    /* Trigger for DAC (Destination ELSR16) */
};

/* Public helper to inject an event into ELC */
void rx_elc_trigger_event(RxELCState *s, uint8_t event_id);

#endif
