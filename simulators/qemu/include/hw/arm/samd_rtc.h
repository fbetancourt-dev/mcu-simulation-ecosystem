/*
 * Microchip SAMD RTC (Real-Time Counter) Model for QEMU
 *
 * Implements RTC for ATSAMD20 / ATSAMD21:
 * - Base address: 0x40001400, Size: 0x100, IRQ 3
 * - MODE0: 32-bit free-running counter with COMP0, MATCHCLR
 * - MODE1: 16-bit counter with PER, COMP0, COMP1
 * - MODE2: Clock / Calendar with binary-packed fields, leap year, ALARM0, MASK0
 * - Prescalers: DIV1, DIV2, DIV4, DIV8, DIV16, DIV32, DIV64, DIV128, DIV256, DIV512, DIV1024
 * - SWRST, ENABLE, INTENCLR/SET, INTFLAG (W1C), STATUS.SYNCBUSY, READREQ
 * - Enable-protected configuration registers
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD_RTC_H
#define HW_ARM_SAMD_RTC_H

#include "hw/core/sysbus.h"
#include "hw/core/clock.h"
#include "qemu/timer.h"
#include "qom/object.h"

#define TYPE_SAMD_RTC "samd-rtc"
OBJECT_DECLARE_SIMPLE_TYPE(SAMDRTCState, SAMD_RTC)

/* Mode constants (CTRL.MODE[1:0]) */
#define SAMD_RTC_MODE_COUNT32   0
#define SAMD_RTC_MODE_COUNT16   1
#define SAMD_RTC_MODE_CLOCK     2

/* CTRL register bit definitions */
#define SAMD_RTC_CTRL_SWRST     (1 << 0)
#define SAMD_RTC_CTRL_ENABLE    (1 << 1)
#define SAMD_RTC_CTRL_MODE_SHIFT 2
#define SAMD_RTC_CTRL_MODE_MASK (3 << SAMD_RTC_CTRL_MODE_SHIFT)
#define SAMD_RTC_CTRL_CLKREP    (1 << 6)
#define SAMD_RTC_CTRL_MATCHCLR  (1 << 7)
#define SAMD_RTC_CTRL_PRESCALER_SHIFT 8
#define SAMD_RTC_CTRL_PRESCALER_MASK  (0xF << SAMD_RTC_CTRL_PRESCALER_SHIFT)

/* READREQ register bit definitions */
#define SAMD_RTC_READREQ_RREQ   (1 << 14)
#define SAMD_RTC_READREQ_RCONT  (1 << 15)
#define SAMD_RTC_READREQ_ADDR_MASK 0x3F

/* INTFLAG / INTEN bits */
#define SAMD_RTC_INT_CMP0       (1 << 0) /* Also ALARM0 in Mode 2 */
#define SAMD_RTC_INT_ALARM0     (1 << 0)
#define SAMD_RTC_INT_CMP1       (1 << 1) /* Mode 1 only */
#define SAMD_RTC_INT_SYNCRDY    (1 << 6)
#define SAMD_RTC_INT_OVF        (1 << 7)

/* STATUS bits */
#define SAMD_RTC_STATUS_SYNCBUSY (1 << 7)

/*
 * Silicon Truth: Synchronization Latency per DS60001504 §18.8.2 / §18.6.5
 * Write-synchronization requires ~2 GCLK_RTC cycles plus APB transfer.
 * At 32.768 kHz: 2 * (1e9 / 32768) ≈ 61,035 ns (61 µs).
 */
#define GCLK_RTC_FREQ_HZ         32768ULL
#define SAMD_RTC_SYNC_LATENCY_CYCLES 2ULL
#define SAMD_RTC_SYNC_LATENCY_NS     ((SAMD_RTC_SYNC_LATENCY_CYCLES * 1000000000ULL) / GCLK_RTC_FREQ_HZ)

struct SAMDRTCState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;

    /* Registers */
    uint16_t ctrl;          /* 0x00: Control */
    uint16_t readreq;       /* 0x02: Read Request */
    uint16_t evctrl;        /* 0x04: Event Control */
    uint8_t inten;          /* 0x06: INTENCLR / 0x07: INTENSET */
    uint8_t intflag;        /* 0x08: Interrupt Flag (W1C) */
    uint8_t status;         /* 0x0A: Status */
    uint8_t dbgctrl;        /* 0x0B: Debug Control */
    uint8_t freqcorr;       /* 0x0C: Frequency Correction */

    /* Mode-dependent Registers */
    uint32_t count0;        /* 0x10: COUNT in Mode 0 (32-bit) */
    uint16_t count1;        /* 0x10: COUNT in Mode 1 (16-bit) */
    uint16_t per1;          /* 0x14: PER in Mode 1 (16-bit) */
    uint32_t comp0;         /* 0x18: COMP0 in Mode 0 (32-bit) or Mode 1 (16-bit) */
    uint16_t comp1;         /* 0x1A: COMP1 in Mode 1 (16-bit) */

    /* Mode 2 (Calendar / Clock) */
    uint32_t clock;         /* 0x10: CLOCK (packed YEAR, MONTH, DAY, HOUR, MIN, SEC) */
    uint32_t alarm0;        /* 0x18: ALARM0 (packed) */
    uint8_t mask0;          /* 0x1C: MASK0 (SEL[2:0]) */

    /* Internal Hardware Timer & Synchronization State */
    Clock *gclk;                /* GCLK input clock from SoC */
    QEMUTimer *timer;
    QEMUTimer *sync_timer;
    int64_t last_sync_ns;
    int64_t sync_busy_until_ns;
    uint32_t prescaler_div;
    int64_t tick_period_ns;

    /* Silicon Truth Synchronization Origin & Latched Registers (§18.8.2) */
    bool sync_suppress_syncrdy; /* True when sync was caused by ENABLE or SWRST */
    bool sync_is_swrst;         /* True during active SWRST synchronization */
    uint8_t sync_min_reads;     /* Guarantees immediate post-write read observes SYNCBUSY in TCG */
    uint32_t last_synced_count; /* Latched value for RCONT=0 / RREQ reads */
    uint32_t last_synced_clock; /* Latched value for RCONT=0 / RREQ reads */

    /* Clock source frequency & RCONT=1 First Write Stall (§18.6.2.6 & §18.8.2) */
    uint32_t gclk_freq_hz;      /* Configurable GCLK_RTC frequency (default 32768 or 1024) */
    bool write_stalled;         /* True when first write with RCONT=1 is stalled in sync buffer */
    uint32_t stalled_write_val; /* Value held in write buffer during stall */
    uint8_t stalled_write_mode; /* Mode during stalled write */
};

#endif /* HW_ARM_SAMD_RTC_H */
