/*
 * Microchip SAM D20 / SAM D51 Digital-to-Analog Converter (DAC) Model
 *
 * Copyright (c) 2026 Francisco Betancourt
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#ifndef HW_ARM_SAMD_DAC_H
#define HW_ARM_SAMD_DAC_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAMD_DAC "samd-dac"
OBJECT_DECLARE_SIMPLE_TYPE(SAMDDacState, SAMD_DAC)

#define SAMD_DAC_NUM_IRQS 5

/* SAM D51 DAC register offsets (v2) */
#define SAMD51_DAC_CTRLA       0x00
#define SAMD51_DAC_CTRLB       0x01
#define SAMD51_DAC_EVCTRL      0x02
#define SAMD51_DAC_INTENCLR    0x04
#define SAMD51_DAC_INTENSET    0x05
#define SAMD51_DAC_INTFLAG     0x06
#define SAMD51_DAC_STATUS      0x07
#define SAMD51_DAC_SYNCBUSY    0x08
#define SAMD51_DAC_DACCTRL0    0x0C
#define SAMD51_DAC_DACCTRL1    0x0E
#define SAMD51_DAC_DATA0       0x10
#define SAMD51_DAC_DATA1       0x12
#define SAMD51_DAC_DATABUF0    0x14
#define SAMD51_DAC_DATABUF1    0x16
#define SAMD51_DAC_DBGCTRL     0x18

/* SAM D20 DAC register offsets (v1) */
#define SAMD20_DAC_CTRLA       0x00
#define SAMD20_DAC_CTRLB       0x01
#define SAMD20_DAC_EVCTRL      0x02
#define SAMD20_DAC_INTENCLR    0x04
#define SAMD20_DAC_INTENSET    0x05
#define SAMD20_DAC_INTFLAG     0x06
#define SAMD20_DAC_STATUS      0x07
#define SAMD20_DAC_DATA        0x08
#define SAMD20_DAC_DATABUF     0x0C

/* INTFLAG bitmasks for SAM D51 (v2) */
#define SAMD51_DAC_INT_UNDERRUN0  (1U << 0)
#define SAMD51_DAC_INT_UNDERRUN1  (1U << 1)
#define SAMD51_DAC_INT_EMPTY0     (1U << 2)
#define SAMD51_DAC_INT_EMPTY1     (1U << 3)
#define SAMD51_DAC_INT_RESRDY0    (1U << 4)
#define SAMD51_DAC_INT_RESRDY1    (1U << 5)
#define SAMD51_DAC_INT_OVERRUN0   (1U << 6)
#define SAMD51_DAC_INT_OVERRUN1   (1U << 7)

/* INTFLAG bitmasks for SAM D20 (v1) */
#define SAMD20_DAC_INT_UNDERRUN   (1U << 0)
#define SAMD20_DAC_INT_EMPTY      (1U << 1)
#define SAMD20_DAC_INT_SYNCRDY    (1U << 2)

struct SAMDDacState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq[SAMD_DAC_NUM_IRQS];

    /* Properties */
    bool is_v2; /* true for SAM D51 (Dual 12-bit), false for SAM D20 (Single 10-bit) */

    /* Common & v2 Registers */
    uint8_t ctrla;
    uint8_t ctrlb;
    uint8_t evctrl;
    uint8_t inten;
    uint8_t intflag;
    uint8_t status;
    uint32_t syncbusy;
    uint8_t dbgctrl;

    /* Channel 0 & 1 registers */
    uint16_t dacctrl[2];
    uint16_t data[2];
    uint16_t databuf[2];
    bool databuf_valid[2];
};

#endif /* HW_ARM_SAMD_DAC_H */
