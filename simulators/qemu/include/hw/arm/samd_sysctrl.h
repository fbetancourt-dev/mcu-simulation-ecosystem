/*
 * Microchip SAMD SYSCTRL (System Controller) Model for QEMU
 *
 * Implements SYSCTRL for ATSAMD20 / ATSAMD21:
 * - Base address: 0x40000800, Size: 0x100, IRQ 1
 * - Power and Clocks Status Register (PCLKSR)
 * - Oscillators: XOSC, XOSC32K, OSC32K, OSCULP32K, OSC8M, DFLL48M
 * - Brown-Out Detector (BOD33)
 * - Voltage Regulator (VREG) and Voltage Reference (VREF)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD_SYSCTRL_H
#define HW_ARM_SAMD_SYSCTRL_H

#include "hw/core/sysbus.h"
#include "qemu/timer.h"
#include "qom/object.h"

#define TYPE_SAMD_SYSCTRL "samd-sysctrl"
OBJECT_DECLARE_SIMPLE_TYPE(SAMDSysctrlState, SAMD_SYSCTRL)

/* PCLKSR Bit Definitions (DS60001504 §17.8.4) */
#define SYSCTRL_PCLKSR_XOSCRDY      (1 << 0)
#define SYSCTRL_PCLKSR_XOSC32KRDY   (1 << 1)
#define SYSCTRL_PCLKSR_OSC32KRDY    (1 << 2)
#define SYSCTRL_PCLKSR_OSC8MRDY     (1 << 3)
#define SYSCTRL_PCLKSR_DFLLRDY      (1 << 4)
#define SYSCTRL_PCLKSR_DFLLOOB      (1 << 5)
#define SYSCTRL_PCLKSR_DFLLLCKF     (1 << 6)
#define SYSCTRL_PCLKSR_DFLLLCKC     (1 << 7)
#define SYSCTRL_PCLKSR_DFLLRCS      (1 << 8)
#define SYSCTRL_PCLKSR_BOD33RDY     (1 << 9)
#define SYSCTRL_PCLKSR_BOD33DET     (1 << 10)
#define SYSCTRL_PCLKSR_B33SRDY      (1 << 11)

/* INTFLAG / INTEN Bit Definitions */
#define SYSCTRL_INT_XOSCRDY         (1 << 0)
#define SYSCTRL_INT_XOSC32KRDY      (1 << 1)
#define SYSCTRL_INT_OSC32KRDY       (1 << 2)
#define SYSCTRL_INT_OSC8MRDY        (1 << 3)
#define SYSCTRL_INT_DFLLRDY         (1 << 4)
#define SYSCTRL_INT_DFLLOOB         (1 << 5)
#define SYSCTRL_INT_DFLLLCKF        (1 << 6)
#define SYSCTRL_INT_DFLLLCKC        (1 << 7)
#define SYSCTRL_INT_DFLLRCS         (1 << 8)
#define SYSCTRL_INT_BOD33RDY        (1 << 9)
#define SYSCTRL_INT_BOD33DET        (1 << 10)
#define SYSCTRL_INT_B33SRDY         (1 << 11)

#define SYSCTRL_PCLKSR_RESET        0x00000000U
#define SYSCTRL_OSC8M_RESET         0x87070382U /* ENABLE=1, PRESC=0, CALIB=default */
#define SYSCTRL_OSCULP32K_RESET     0x1FU
#define SYSCTRL_OSC32K_RESET        0x003F0080U
#define SYSCTRL_XOSC_RESET          0x0080U
#define SYSCTRL_XOSC32K_RESET       0x0080U

/* Valid mask definitions for clipping reserved bits (DS60001504 §17) */
#define SYSCTRL_INT_MASK            0x00000FFFU
#define SYSCTRL_PCLKSR_MASK         0x00000FFFU
#define SYSCTRL_XOSC_MASK           0xFFC6U
#define SYSCTRL_XOSC32K_MASK        0x17FEU
#define SYSCTRL_OSC32K_MASK         0x007F17CEU
#define SYSCTRL_OSCULP32K_MASK      0x9FU
#define SYSCTRL_OSC8M_MASK          0xCFFF03C2U
#define SYSCTRL_DFLLCTRL_MASK       0x03DEU
#define SYSCTRL_DFLLVAL_MASK        0xFFFFFFFFU
#define SYSCTRL_DFLLMUL_MASK        0xC0FFFFFFU
#define SYSCTRL_BOD33_MASK          0x003FF35EU
/*
 * VREG Bit 6 (RUNSTDBY) + Bit 13 (FORCELDO) per Microchip DS60001504 §17.8.15
 * and Atmel/Microchip SAMD20 CMSIS component/sysctrl.h:350
 */
#define SYSCTRL_VREG_MASK           0x2040U
#define SYSCTRL_VREF_MASK           0x07FF0006U

struct SAMDSysctrlState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq;

    /* Registers */
    uint32_t inten;         /* 0x00: INTENCLR / 0x04: INTENSET */
    uint32_t intflag;       /* 0x08: INTFLAG (W1C) */
    uint32_t pclksr;        /* 0x0C: PCLKSR (Read-Only) */
    uint16_t xosc;          /* 0x10: XOSC */
    uint16_t xosc32k;       /* 0x14: XOSC32K */
    uint32_t osc32k;        /* 0x18: OSC32K */
    uint8_t  osculp32k;     /* 0x1C: OSCULP32K */
    uint32_t osc8m;         /* 0x20: OSC8M */
    uint16_t dfllctrl;      /* 0x24: DFLLCTRL */
    uint32_t dfllval;       /* 0x28: DFLLVAL */
    uint32_t dfllmul;       /* 0x2C: DFLLMUL */
    uint8_t  dfllsync;      /* 0x30: DFLLSYNC */
    uint32_t bod33;         /* 0x34: BOD33 */
    uint16_t vreg;          /* 0x3C: VREG */
    uint32_t vref;          /* 0x40: VREF */

    /* Virtual timers for oscillator stabilization */
    QEMUTimer *xosc_timer;
    QEMUTimer *xosc32k_timer;
    QEMUTimer *osc32k_timer;
    QEMUTimer *dfll_timer;
};

#endif /* HW_ARM_SAMD_SYSCTRL_H */
