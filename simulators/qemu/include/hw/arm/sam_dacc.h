/*
 * Microchip SAM E70 / S70 / V70 / V71 Digital-to-Analog Converter (DACC)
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

#ifndef HW_ARM_SAM_DACC_H
#define HW_ARM_SAM_DACC_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAM_DACC "sam-dacc"
OBJECT_DECLARE_SIMPLE_TYPE(SamDaccState, SAM_DACC)

/* Register Offsets (DS60001527D §45) */
#define DACC_CR        0x00  /* Control Register (WO) */
#define DACC_MR        0x04  /* Mode Register (RW) */
#define DACC_TRIGR     0x08  /* Trigger Register (RW) */
#define DACC_CHER      0x10  /* Channel Enable Register (WO) */
#define DACC_CHDR      0x14  /* Channel Disable Register (WO) */
#define DACC_CHSR      0x18  /* Channel Status Register (RO) */
#define DACC_CDR0      0x1C  /* Conversion Data Register 0 (WO) */
#define DACC_CDR1      0x20  /* Conversion Data Register 1 (WO) */
#define DACC_IER       0x24  /* Interrupt Enable Register (WO) */
#define DACC_IDR       0x28  /* Interrupt Disable Register (WO) */
#define DACC_IMR       0x2C  /* Interrupt Mask Register (RO) */
#define DACC_ISR       0x30  /* Interrupt Status Register (RO) */
#define DACC_ACR       0x94  /* Analog Current Register (RW) */
#define DACC_WPMR      0xE4  /* Write Protection Mode Register (RW) */
#define DACC_WPSR      0xE8  /* Write Protection Status Register (RO) */
#define DACC_VERSION   0xFC  /* Version Register (RO) */

/* DACC_CR Bits */
#define DACC_CR_SWRST      (1U << 0)

/* DACC_MR Bits */
#define DACC_MR_MAXS0      (1U << 0)
#define DACC_MR_MAXS1      (1U << 1)
#define DACC_MR_WORD       (1U << 4)
#define DACC_MR_ZERO       (1U << 5)
#define DACC_MR_REFRESH_MASK (0xFFU << 8)
#define DACC_MR_DIFF       (1U << 23)
#define DACC_MR_PRESCALER_MASK (0x0FU << 24)

/* DACC_TRIGR Bits */
#define DACC_TRIGR_TRGEN0  (1U << 0)
#define DACC_TRIGR_TRGEN1  (1U << 1)
#define DACC_TRIGR_TRGSEL0_MASK (0x07U << 4)
#define DACC_TRIGR_TRGSEL1_MASK (0x07U << 8)
#define DACC_TRIGR_OSR0_MASK    (0x07U << 16)
#define DACC_TRIGR_OSR1_MASK    (0x07U << 20)

/* DACC_CHER / DACC_CHDR / DACC_CHSR Bits */
#define DACC_CH_CH0        (1U << 0)
#define DACC_CH_CH1        (1U << 1)
#define DACC_CHSR_DACRDY0  (1U << 8)
#define DACC_CHSR_DACRDY1  (1U << 9)

/* DACC_ISR / DACC_IER / DACC_IDR / DACC_IMR Bits */
#define DACC_INT_TXRDY0    (1U << 0)
#define DACC_INT_TXRDY1    (1U << 1)
#define DACC_INT_EOC0      (1U << 4)
#define DACC_INT_EOC1      (1U << 5)
#define DACC_INT_ENDTX0    (1U << 8)
#define DACC_INT_ENDTX1    (1U << 9)
#define DACC_INT_TXBUFE0   (1U << 12)
#define DACC_INT_TXBUFE1   (1U << 13)

/* DACC_WPMR / DACC_WPSR Bits */
#define DACC_WPMR_WPEN     (1U << 0)
#define DACC_WPMR_WPKEY_MASK (0xFFFFFFU << 8)
#define DACC_WPMR_WPKEY_PASSWD (0x444143U << 8) /* "DAC" */

#define DACC_WPSR_WPVS     (1U << 0)
#define DACC_WPSR_WPVSRC_MASK (0xFFU << 8)

struct SamDaccState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq;
    qemu_irq dma_req;

    /* Registers */
    uint32_t mr;
    uint32_t trigr;
    uint32_t chsr;
    uint32_t cdr[2];
    uint32_t imr;
    uint32_t isr;
    uint32_t acr;
    uint32_t wpmr;
    uint32_t wpsr;

    /* Internal DAC channel converted output values (12-bit) */
    uint16_t ch_output[2];

    int fifo_fd;
};

#endif /* HW_ARM_SAM_DACC_H */
