/*
 * Microchip SAMD Event System (EVSYS) Controller Model for QEMU
 *
 * Implements EVSYS v1 (ATSAMD20, 8 channels, indirect indexed registers)
 * and EVSYS v2 (ATSAMD51, 32 channels, flat arrays CHANNEL[32] at 0x20 & USER[67] at 0x120).
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD_EVSYS_H
#define HW_ARM_SAMD_EVSYS_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAMD_EVSYS "samd-evsys"
OBJECT_DECLARE_SIMPLE_TYPE(SAMDEvsysState, SAMD_EVSYS)

#define SAMD_EVSYS_MAX_CHANNELS 32
#define SAMD_EVSYS_MAX_USERS    67

typedef struct EvsysChannel {
    uint32_t channel; /* Config: EVGEN, PATH, EDGSEL */
    uint8_t  inten;
    uint8_t  intflag;
    uint8_t  status;
} EvsysChannel;

struct SAMDEvsysState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq[5]; /* v1: irq[0]; v2: 0..3 dedicated, 4=OTHER */
    qemu_irq user_out[SAMD_EVSYS_MAX_USERS];

    uint8_t  ctrla;
    uint32_t swevt;
    uint8_t  prictrl;
    uint16_t intpend;
    uint32_t intstatus;
    uint32_t busych;
    uint32_t readyusr;

    /* Channel and User storage */
    EvsysChannel ch[SAMD_EVSYS_MAX_CHANNELS];
    uint32_t user[SAMD_EVSYS_MAX_USERS];

    /* v1 indirect latch registers */
    uint32_t v1_channel_reg;
    uint16_t v1_user_reg;

    bool is_v2;
};

void samd_evsys_trigger_user(SAMDEvsysState *s, unsigned user_id);

#endif /* HW_ARM_SAMD_EVSYS_H */
