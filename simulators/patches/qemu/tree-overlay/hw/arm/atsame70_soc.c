/*
 * Microchip ATSAME70Q21B SoC Implementation
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "system/address-spaces.h"
#include "system/system.h"
#include "hw/arm/atsame70_soc.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-clock.h"
#include "hw/misc/unimp.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* PMC (Power Management Controller) registers */
#define PMC_SCER   0x0000 /* System Clock Enable Register */
#define PMC_SCDR   0x0004 /* System Clock Disable Register */
#define PMC_SCSR   0x0008 /* System Clock Status Register */
#define PMC_PCER0  0x0010 /* Peripheral Clock Enable Register 0 */
#define PMC_PCDR0  0x0014 /* Peripheral Clock Disable Register 0 */
#define PMC_PCSR0  0x0018 /* Peripheral Clock Status Register 0 */
#define CKGR_UCKR  0x001C /* UTMI Clock Register */
#define CKGR_MOR   0x0020 /* Main Oscillator Register */
#define CKGR_MCFR  0x0024 /* Main Clock Frequency Register */
#define CKGR_PLLAR 0x0028 /* PLLA Register */
#define PMC_MCKR   0x0030 /* Master Clock Register */
#define PMC_USB    0x0038 /* USB Clock Register */
#define PMC_PCK0   0x0040 /* Programmable Clock 0 */
#define PMC_PCK7   0x005C /* Programmable Clock 7 */
#define PMC_IER    0x0060 /* Interrupt Enable Register */
#define PMC_IDR    0x0064 /* Interrupt Disable Register */
#define PMC_SR     0x0068 /* Status Register */
#define PMC_IMR    0x006C /* Interrupt Mask Register */
#define PMC_FSMR   0x0070 /* Fast Startup Mode Register */
#define PMC_FSPR   0x0074 /* Fast Startup Polarity Register */
#define PMC_WPMR   0x00E4 /* Write Protection Mode Register */
#define PMC_WPSR   0x00E8 /* Write Protection Status Register */
#define PMC_PCER1  0x0100 /* Peripheral Clock Enable Register 1 */
#define PMC_PCDR1  0x0104 /* Peripheral Clock Disable Register 1 */
#define PMC_PCSR1  0x0108 /* Peripheral Clock Status Register 1 */
#define PMC_PCR    0x010C /* Peripheral Control Register */
#define PMC_OCR    0x0110 /* Oscillator Calibration Register */

#define PMC_WPMR_WPKEY 0x504D4300 /* "PMC" in bits [31:8] */
#define PMC_WPMR_WPEN  (1U << 0)
#define CKGR_MOR_KEY   0x00370000U

static void sam_pmc_update_irq(ATSAME70SoCState *s)
{
    qemu_set_irq(s->pmc_irq, (s->pmc_sr & s->pmc_imr) ? 1 : 0);
}

static uint64_t sam_pmc_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    if (offset >= PMC_PCK0 && offset <= PMC_PCK7) {
        return s->pmc_pck[(offset - PMC_PCK0) >> 2];
    }
    switch (offset) {
    case PMC_SCSR:
        return s->pmc_scsr;
    case PMC_PCSR0:
        return s->pmc_pcsr0;
    case PMC_PCSR1:
        return s->pmc_pcsr1;
    case CKGR_MOR:
        return s->pmc_ckgr_mor & 0x0700FFFFU; /* KEY reads as 0 */
    case CKGR_UCKR:
        return s->pmc_uckr;
    case PMC_PCR:
        return s->pmc_pcr;
    case CKGR_MCFR:
        return (1U << 16) | 6000U; /* MAINFRDY=1, MAINF for 12 MHz vs 32.768 kHz */
    case CKGR_PLLAR:
        return s->pmc_ckgr_pllar;
    case PMC_MCKR:
        return s->pmc_mckr;
    case PMC_USB:
        return s->pmc_usb;
    case PMC_SR:
        return s->pmc_sr;
    case PMC_IMR:
        return s->pmc_imr;
    case PMC_FSMR:
        return s->pmc_fsmr;
    case PMC_FSPR:
        return s->pmc_fspr;
    case PMC_OCR:
        return s->pmc_ocr;
    case PMC_WPMR:
        return s->pmc_wpmr & PMC_WPMR_WPEN; /* WPKEY reads as 0 */
    case PMC_WPSR:
    {
        uint32_t val = s->pmc_wpsr;
        /* Silicon Truth: Read-to-Clear (RC) */
        s->pmc_wpsr = 0;
        return val;
    }
    case 0x0FC: /* PMC_VERSION */
        return 0x00000401U;
    case 0x11C: /* PMC_SLPWK_SR0 */
        return s->pmc_slpwk_sr0;
    case 0x120: /* PMC_SLPWK_ASR0 */
        return s->pmc_slpwk_asr0;
    case 0x13C: /* PMC_SLPWK_SR1 */
        return s->pmc_slpwk_sr1;
    case 0x140: /* PMC_SLPWK_ASR1 */
        return s->pmc_slpwk_asr1;
    case 0x144: /* PMC_SLPWK_AIPR */
        return s->pmc_slpwk_aipr;
    default:
        return 0;
    }
}

static void sam_pmc_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    uint32_t val32 = value;

    if (offset == PMC_WPMR) {
        /* Silicon Truth: KEY = 0x504D43 ("PMC") required to update WPEN */
        if ((val32 & 0xFFFFFF00) == PMC_WPMR_WPKEY) {
            s->pmc_wpmr = val32 & PMC_WPMR_WPEN;
        } else if (s->pmc_wpmr & PMC_WPMR_WPEN) {
            s->pmc_wpsr = (1U << 0) | (((uint32_t)offset & 0xFFFF) << 8);
        }
        return;
    }

    /* Check Write-Protection */
    if (s->pmc_wpmr & PMC_WPMR_WPEN) {
        bool is_pck = (offset >= PMC_PCK0 && offset <= PMC_PCK7);
        if (offset == PMC_SCER  || offset == PMC_SCDR  ||
            offset == PMC_PCER0 || offset == PMC_PCDR0 ||
            offset == PMC_PCER1 || offset == PMC_PCDR1 ||
            offset == PMC_MCKR  || offset == PMC_PCR   ||
            offset == PMC_FSMR  || offset == PMC_FSPR  ||
            offset == PMC_OCR   || offset == CKGR_UCKR ||
            offset == 0x114     || offset == 0x118     ||
            offset == 0x134     || offset == 0x138     ||
            offset == CKGR_MOR  || offset == CKGR_PLLAR || offset == PMC_USB || is_pck) {
            s->pmc_wpsr = (1U << 0) | (((uint32_t)offset & 0xFFFF) << 8);
            qemu_log_mask(LOG_GUEST_ERROR,
                          "ATSAME70 PMC: Write Protect violation at offset 0x%04x\n", (uint32_t)offset);
            return;
        }
    }

    if (offset >= PMC_PCK0 && offset <= PMC_PCK7) {
        uint32_t idx = (offset - PMC_PCK0) >> 2;
        s->pmc_pck[idx] = val32 & 0x00000FF7U;
        s->pmc_sr |= (1U << (8 + idx)); /* PCKRDY[0..7] */
        sam_pmc_update_irq(s);
        return;
    }

    switch (offset) {
    case PMC_SCER:
        s->pmc_scsr |= (val32 & 0x0000FFFFU);
        break;
    case PMC_SCDR:
        s->pmc_scsr &= ~(val32 & 0x0000FFFFU);
        break;
    case PMC_PCER0:
        s->pmc_pcsr0 |= val32;
        break;
    case PMC_PCDR0:
        s->pmc_pcsr0 &= ~val32;
        break;
    case PMC_PCER1:
        s->pmc_pcsr1 |= val32;
        break;
    case PMC_PCDR1:
        s->pmc_pcsr1 &= ~val32;
        break;
    case CKGR_UCKR:
        s->pmc_uckr = val32 & 0x01F10000U;
        if (s->pmc_uckr & (1U << 16)) { /* UPLLEN */
            s->pmc_sr |= (1U << 6); /* LOCKU */
        } else {
            s->pmc_sr &= ~(1U << 6);
        }
        sam_pmc_update_irq(s);
        break;
    case PMC_PCR:
    {
        uint32_t pid = val32 & 0x7FU;
        if (val32 & (1U << 12)) { /* CMD = 1 */
            if (pid < 64) {
                s->pmc_pcr_pid[pid] = val32 & ~(1U << 12);
                if (pid < 32) {
                    if (val32 & (1U << 28)) {
                        s->pmc_pcsr0 |= (1U << pid);
                    } else {
                        s->pmc_pcsr0 &= ~(1U << pid);
                    }
                } else {
                    if (val32 & (1U << 28)) {
                        s->pmc_pcsr1 |= (1U << (pid - 32));
                    } else {
                        s->pmc_pcsr1 &= ~(1U << (pid - 32));
                    }
                }
            }
            s->pmc_pcr = val32;
        } else {
            if (pid < 64) {
                s->pmc_pcr = (s->pmc_pcr_pid[pid] & ~0x7FU) | pid;
            } else {
                s->pmc_pcr = pid;
            }
        }
        break;
    }
    case CKGR_MOR:
        if ((val32 & 0x00FF0000U) == CKGR_MOR_KEY) {
            s->pmc_ckgr_mor = val32 & 0x0700FFFFU;
            if (val32 & (1U << 0)) {
                s->pmc_sr |= (1U << 0); /* MOSCXTS */
            } else {
                s->pmc_sr &= ~(1U << 0);
            }
            if (val32 & (1U << 3)) {
                s->pmc_sr |= (1U << 17); /* MOSCRCS */
            } else {
                s->pmc_sr &= ~(1U << 17);
            }
            s->pmc_sr |= (1U << 16); /* MOSCSELS */
            sam_pmc_update_irq(s);
        }
        break;
    case CKGR_PLLAR:
        s->pmc_ckgr_pllar = val32 & 0x27FF3FFFU;
        /* DS60001527D §31.20.11: bit 29 (ONE) must be 1 for PLLA to lock */
        if ((val32 & (1U << 29)) && ((val32 >> 16) & 0x7FFU) > 0 && (val32 & 0xFFU) > 0) {
            s->pmc_sr |= (1U << 1); /* LOCKA */
        } else {
            s->pmc_sr &= ~(1U << 1);
        }
        sam_pmc_update_irq(s);
        break;
    case PMC_MCKR:
        s->pmc_mckr = val32 & 0x00002373U;
        s->pmc_sr |= (1U << 3); /* MCKRDY */
        sam_pmc_update_irq(s);
        break;
    case PMC_USB:
        s->pmc_usb = val32 & 0x00000F01U;
        break;
    case PMC_IER:
        s->pmc_imr = (s->pmc_imr | val32) & 0x0027FF4BU;
        sam_pmc_update_irq(s);
        break;
    case PMC_IDR:
        s->pmc_imr = (s->pmc_imr & ~val32) & 0x0027FF4BU;
        sam_pmc_update_irq(s);
        break;
    case PMC_FSMR:
        s->pmc_fsmr = val32 & 0x003FFFFFU;
        break;
    case PMC_FSPR:
        s->pmc_fspr = val32 & 0x0000FFFFU;
        break;
    case PMC_OCR:
        s->pmc_ocr = val32 & 0x00FFFFFFU;
        break;
    case 0x114: /* PMC_SLPWK_ER0 */
        s->pmc_slpwk_sr0 |= val32;
        break;
    case 0x118: /* PMC_SLPWK_DR0 */
        s->pmc_slpwk_sr0 &= ~val32;
        break;
    case 0x134: /* PMC_SLPWK_ER1 */
        s->pmc_slpwk_sr1 |= val32;
        break;
    case 0x138: /* PMC_SLPWK_DR1 */
        s->pmc_slpwk_sr1 &= ~val32;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps sam_pmc_ops = {
    .read = sam_pmc_read,
    .write = sam_pmc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

/* WDT (Watchdog Timer) registers */
#define WDT_CR 0x00
#define WDT_MR 0x04
#define WDT_SR 0x08

static void sam_wdt_rearm(ATSAME70SoCState *s)
{
    if (!s->wdt_timer) {
        return;
    }
    if (s->wdt_mr & (1U << 15)) { /* WDDIS = 1 */
        timer_del(s->wdt_timer);
        return;
    }
    uint32_t wdv = s->wdt_mr & 0xFFFU;
    uint64_t period_ns = ((uint64_t)(wdv + 1U) * 1000000000ULL) / 256ULL;
    if (period_ns < 500000ULL) {
        period_ns = 500000ULL;
    }
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    s->wdt_period_ns = period_ns;
    s->wdt_deadline_ns = now + (int64_t)period_ns;
    timer_mod(s->wdt_timer, s->wdt_deadline_ns);
}

static void sam_wdt_timeout(void *opaque)
{
    ATSAME70SoCState *s = opaque;
    if (s->wdt_mr & (1U << 15)) {
        return;
    }
    s->wdt_sr |= 1U; /* WDUNF */
    if (s->wdt_mr & (1U << 12)) { /* WDFIEN */
        qemu_set_irq(s->wdt_irq, 1);
    }
    sam_wdt_rearm(s);
}

static void sam_rswdt_rearm(ATSAME70SoCState *s)
{
    if (!s->rswdt_timer) {
        return;
    }
    if (s->rswdt_mr & (1U << 15)) { /* WDDIS = 1 */
        timer_del(s->rswdt_timer);
        return;
    }
    uint32_t wdv = s->rswdt_mr & 0xFFFU;
    uint64_t period_ns = ((uint64_t)(wdv + 1U) * 1000000000ULL) / 256ULL;
    if (period_ns < 500000ULL) {
        period_ns = 500000ULL;
    }
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    s->rswdt_period_ns = period_ns;
    s->rswdt_deadline_ns = now + (int64_t)period_ns;
    timer_mod(s->rswdt_timer, s->rswdt_deadline_ns);
}

static void sam_rswdt_timeout(void *opaque)
{
    ATSAME70SoCState *s = opaque;
    if (s->rswdt_mr & (1U << 15)) {
        return;
    }
    s->rswdt_sr |= 1U; /* WDUNF */
    if (s->rswdt_mr & (1U << 12)) { /* WDFIEN */
        qemu_set_irq(s->rswdt_irq, 1);
    }
    sam_rswdt_rearm(s);
}

static uint64_t sam_wdt_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    switch (offset) {
    case WDT_MR:
        return s->wdt_mr;
    case WDT_SR:
    {
        uint32_t val = s->wdt_sr;
        s->wdt_sr = 0;
        qemu_set_irq(s->wdt_irq, 0);
        return val;
    }
    default:
        return 0;
    }
}

static void sam_wdt_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    if (offset == WDT_MR) {
        /* Silicon Truth: WDT_MR is Write-Once-After-Reset */
        if (!s->wdt_mr_written) {
            s->wdt_mr = (uint32_t)value;
            s->wdt_mr_written = true;
            sam_wdt_rearm(s);
        }
    } else if (offset == WDT_CR) {
        uint32_t val32 = value;
        /* KEY = 0xA5 in bits [31:24] and WDRSTT = bit 0 required for Watchdog Counter Reload */
        if ((val32 >> 24) == 0xA5 && (val32 & 0x1U)) {
            if (!(s->wdt_mr & (1U << 15)) && s->wdt_period_ns > 0) {
                int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                if (s->wdt_deadline_ns > now) {
                    uint64_t rem_ns = (uint64_t)(s->wdt_deadline_ns - now);
                    uint32_t wdv = s->wdt_mr & 0xFFFU;
                    uint32_t wdd = (s->wdt_mr >> 16) & 0xFFFU;
                    uint32_t cur_cnt = (uint32_t)((rem_ns * (wdv + 1U)) / s->wdt_period_ns);
                    if (cur_cnt > wdd) {
                        s->wdt_sr |= (1U << 1); /* WDERR */
                        if (s->wdt_mr & (1U << 12)) {
                            qemu_set_irq(s->wdt_irq, 1);
                        }
                    }
                }
            }
            sam_wdt_rearm(s);
        } else if ((val32 >> 24) != 0xA5) {
            s->wdt_sr |= (1U << 1); /* WDERR */
            if (s->wdt_mr & (1U << 12)) {
                qemu_set_irq(s->wdt_irq, 1);
            }
        }
    }
}

static const MemoryRegionOps sam_wdt_ops = {
    .read = sam_wdt_read,
    .write = sam_wdt_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

/* RSWDT (Reinforced Safety Watchdog Timer @ 0x400E1900) */
static uint64_t sam_rswdt_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    switch (offset) {
    case WDT_MR: return s->rswdt_mr;
    case WDT_SR:
    {
        uint32_t val = s->rswdt_sr;
        s->rswdt_sr = 0;
        qemu_set_irq(s->rswdt_irq, 0);
        return val;
    }
    default:     return 0;
    }
}

static void sam_rswdt_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    if (offset == WDT_MR) {
        if (!s->rswdt_mr_written) {
            s->rswdt_mr = (uint32_t)value;
            s->rswdt_mr_written = true;
            sam_rswdt_rearm(s);
        }
    } else if (offset == WDT_CR) {
        uint32_t val32 = (uint32_t)value;
        /* DS60001527D §25.5.1: KEY = 0xC4 in bits [31:24] and WDRSTT = bit 0 */
        if ((val32 >> 24) == 0xC4U && (val32 & 0x1U)) {
            if (!(s->rswdt_mr & (1U << 15)) && s->rswdt_period_ns > 0) {
                int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                if (s->rswdt_deadline_ns > now) {
                    uint64_t rem_ns = (uint64_t)(s->rswdt_deadline_ns - now);
                    uint32_t wdv = s->rswdt_mr & 0xFFFU;
                    uint32_t wdd = (s->rswdt_mr >> 16) & 0xFFFU;
                    uint32_t cur_cnt = (uint32_t)((rem_ns * (wdv + 1U)) / s->rswdt_period_ns);
                    if (cur_cnt > wdd) {
                        s->rswdt_sr |= (1U << 1); /* WDERR */
                        if (s->rswdt_mr & (1U << 12)) {
                            qemu_set_irq(s->rswdt_irq, 1);
                        }
                    }
                }
            }
            sam_rswdt_rearm(s);
        } else if ((val32 >> 24) != 0xC4U) {
            s->rswdt_sr |= (1U << 1); /* WDERR */
            if (s->rswdt_mr & (1U << 12)) {
                qemu_set_irq(s->rswdt_irq, 1);
            }
        }
    }
}

static const MemoryRegionOps sam_rswdt_ops = {
    .read = sam_rswdt_read,
    .write = sam_rswdt_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

/* EEFC (Embedded Flash Controller) registers */
#define EEFC_FMR  0x00
#define EEFC_FCR  0x04
#define EEFC_FSR  0x08
#define EEFC_FRR  0x0C
#define EEFC_WPMR 0xE4
#define EEFC_WPSR 0xE8

static uint64_t sam_eefc_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    switch (offset) {
    case EEFC_FMR:
        return s->eefc_fmr;
    case EEFC_FSR:
    {
        uint32_t val = s->eefc_fsr;
        /* Silicon Truth: FCMDE (bit 1) and FLOCKE/FLERR are cleared on read */
        s->eefc_fsr &= ~((1U << 1) | (1U << 2) | (1U << 3));
        qemu_set_irq(s->eefc_irq, (s->eefc_fmr & 0x1U) && (s->eefc_fsr & 0x1U) ? 1 : 0);
        return val;
    }
    case EEFC_FRR:
    {
        uint32_t val = 0;
        if (s->eefc_frr_idx < s->eefc_frr_len) {
            val = s->eefc_frr_buf[s->eefc_frr_idx++];
        }
        return val;
    }
    case EEFC_WPMR:
        return s->eefc_wpmr & 0x1U;
    case EEFC_WPSR:
    {
        uint32_t val = s->eefc_wpsr;
        s->eefc_wpsr = 0; /* Read-to-Clear */
        return val;
    }
    case 0xFC: /* EEFC_VERSION */
        return 0x00000201U;
    default:
        return 0;
    }
}

static void sam_eefc_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    uint32_t val32 = value;

    if (offset == EEFC_WPMR) {
        if ((val32 & 0xFFFFFF00U) == 0x45464300U) { /* "EFC" */
            s->eefc_wpmr = val32 & 0x1U;
        } else if (s->eefc_wpmr & 0x1U) {
            s->eefc_wpsr = 0x1U | ((uint32_t)offset << 8);
        }
        return;
    }
    if (offset == EEFC_FMR) {
        if (s->eefc_wpmr & 0x1U) {
            s->eefc_wpsr = 0x1U | ((uint32_t)offset << 8);
            return;
        }
        /* DS60001527D §22.5.1: FRDY(0), FWS(11:8), SCOD(16), FAM(24), CLOE(26) */
        s->eefc_fmr = val32 & 0x05010F01U;
        qemu_set_irq(s->eefc_irq, (s->eefc_fmr & 0x1U) && (s->eefc_fsr & 0x1U) ? 1 : 0);
        return;
    }
    if (offset == EEFC_FCR) {
        uint8_t fcmd = val32 & 0xFFU;
        uint16_t farg = (val32 >> 8) & 0xFFFFU;
        uint8_t fkey = (val32 >> 24) & 0xFFU;

        /* Silicon Truth: FKEY MUST be 0x5A. Any other key rejects command and latches FCMDE (bit 1) */
        if (fkey != 0x5A) {
            s->eefc_fsr |= (1U << 1); /* FCMDE = 1 (Flash Command Error) */
            qemu_log_mask(LOG_GUEST_ERROR,
                          "ATSAME70 EEFC: Invalid FKEY 0x%02x (expected 0x5A), FCMDE set\n", fkey);
            return;
        }

        switch (fcmd) {
        case 0x00: /* GETD: Get Flash Descriptor (DS60001527D §22.4.3.1: single 2MB plane) */
            s->eefc_frr_buf[0] = 0x00000000U; /* FL_ID */
            s->eefc_frr_buf[1] = 0x00200000U; /* 2 MB Flash Size */
            s->eefc_frr_buf[2] = 0x00000200U; /* 512 B Page Size */
            s->eefc_frr_buf[3] = 0x00000001U; /* 1 Plane (Single-Plane 2MB) */
            s->eefc_frr_buf[4] = 0x00200000U; /* 2 MB Plane 0 */
            s->eefc_frr_buf[5] = 0x00000080U; /* FL_NB_LOCK = 128 */
            s->eefc_frr_buf[6] = 0x00004000U; /* FL_LOCK[0] = 16 KB region */
            s->eefc_frr_idx = 0;
            s->eefc_frr_len = 7;
            break;
        case 0x01: /* WP: Write Page */
        case 0x03: /* EWP: Erase and Write Page */
        {
            uint32_t region = (farg >> 5) & 0x7FU;
            if (s->eefc_lock_bits[region >> 5] & (1U << (region & 0x1FU))) {
                s->eefc_fsr |= (1U << 2); /* FLOCKE */
            }
            break;
        }
        case 0x02: /* WPL: Write Page and Lock */
        case 0x04: /* EWPL: Erase and Write Page and Lock */
        {
            uint32_t region = (farg >> 5) & 0x7FU;
            if (s->eefc_lock_bits[region >> 5] & (1U << (region & 0x1FU))) {
                s->eefc_fsr |= (1U << 2); /* FLOCKE */
            } else {
                s->eefc_lock_bits[region >> 5] |= (1U << (region & 0x1FU));
            }
            break;
        }
        case 0x05: /* EA: Erase All */
        case 0x07: /* EPA: Erase Pages */
        {
            uint32_t region = (farg >> 5) & 0x7FU;
            if (offset == 0x05 || (s->eefc_lock_bits[0] | s->eefc_lock_bits[1] | s->eefc_lock_bits[2] | s->eefc_lock_bits[3])) {
                if (fcmd == 0x05 && (s->eefc_lock_bits[0] | s->eefc_lock_bits[1] | s->eefc_lock_bits[2] | s->eefc_lock_bits[3])) {
                    s->eefc_fsr |= (1U << 2); /* FLOCKE */
                } else if (fcmd == 0x07 && (s->eefc_lock_bits[region >> 5] & (1U << (region & 0x1FU)))) {
                    s->eefc_fsr |= (1U << 2); /* FLOCKE */
                }
            }
            break;
        }
        case 0x08: /* SLB: Set Lock Bit */
        {
            uint32_t region = (farg >> 5) & 0x7FU;
            s->eefc_lock_bits[region >> 5] |= (1U << (region & 0x1FU));
            break;
        }
        case 0x09: /* CLB: Clear Lock Bit */
        {
            uint32_t region = (farg >> 5) & 0x7FU;
            s->eefc_lock_bits[region >> 5] &= ~(1U << (region & 0x1FU));
            break;
        }
        case 0x0A: /* GLB: Get Lock Bits */
            for (int i = 0; i < 4; i++) {
                s->eefc_frr_buf[i] = s->eefc_lock_bits[i];
            }
            s->eefc_frr_idx = 0;
            s->eefc_frr_len = 4;
            break;
        case 0x0B: /* SGPB: Set GPNVM bit (DS60001527D §22.4.3.5: FARG 0..8 only) */
            if (farg <= 8U) {
                s->gpnvm |= (1U << farg);
            } else {
                s->eefc_fsr |= (1U << 1); /* FCMDE */
            }
            s->eefc_frr_buf[0] = s->gpnvm;
            s->eefc_frr_idx = 0;
            s->eefc_frr_len = 1;
            break;
        case 0x0C: /* CGPB: Clear GPNVM bit (DS60001527D §22.4.3.5: FARG 0..8 only) */
            if (farg <= 8U) {
                s->gpnvm &= ~(1U << farg);
            } else {
                s->eefc_fsr |= (1U << 1); /* FCMDE */
            }
            s->eefc_frr_buf[0] = s->gpnvm;
            s->eefc_frr_idx = 0;
            s->eefc_frr_len = 1;
            break;
        case 0x0D: /* GGPB: Get GPNVM bits -> result in FRR */
            s->eefc_frr_buf[0] = s->gpnvm;
            s->eefc_frr_idx = 0;
            s->eefc_frr_len = 1;
            break;
        case 0x0E: /* STUI: Start Read Unique Identifier (FRDY=0 until SPUI) */
            s->eefc_frr_buf[0] = 0x53414D45U;
            s->eefc_frr_buf[1] = 0x37305132U;
            s->eefc_frr_buf[2] = 0x31420001U;
            s->eefc_frr_buf[3] = 0xCAFEBABEU;
            s->eefc_frr_idx = 0;
            s->eefc_frr_len = 4;
            s->eefc_fsr &= ~(1U << 0);
            qemu_set_irq(s->eefc_irq, 0);
            return;
        case 0x0F: /* SPUI: Stop Read Unique Identifier */
            break;
        case 0x10: /* GCALB: Get Calibration Bit */
            s->eefc_frr_buf[0] = 0x00000080U;
            s->eefc_frr_idx = 0;
            s->eefc_frr_len = 1;
            break;
        case 0x11: /* ES: Erase Sector */
        case 0x12: /* WUS: Write User Signature */
        case 0x13: /* EUS: Erase User Signature */
        case 0x15: /* SPUS: Stop Read User Signature */
            break;
        case 0x14: /* STUS: Start Read User Signature (FRDY=0 until SPUS) */
            s->eefc_fsr &= ~(1U << 0);
            qemu_set_irq(s->eefc_irq, 0);
            return;
        default:
            s->eefc_fsr |= (1U << 1); /* Invalid command code -> FCMDE */
            break;
        }
        s->eefc_fsr |= (1U << 0); /* FRDY = 1 */
        if (s->eefc_fmr & 0x1U) {
            qemu_set_irq(s->eefc_irq, 1);
        }
    }
}

static const MemoryRegionOps sam_eefc_ops = {
    .read = sam_eefc_read,
    .write = sam_eefc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

/* RSTC (Reset Controller) registers: RSTC_CR (0x00), RSTC_SR (0x04), RSTC_MR (0x08) */
#define RSTC_CR 0x00
#define RSTC_SR 0x04
#define RSTC_MR 0x08

static uint64_t sam_rstc_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    switch (offset) {
    case RSTC_SR:
    {
        /* Bit [10:8] RSTTYP: 0=General/POR, 1=Backup, 2=Watchdog, 3=Software, 4=User */
        uint32_t val = s->rstc_sr;
        s->rstc_sr &= ~(1U << 0); /* URSTS is cleared on read */
        return val;
    }
    case RSTC_MR:
        return s->rstc_mr;
    default:
        return 0;
    }
}

static void sam_rstc_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    uint32_t val32 = value;
    if (offset == RSTC_CR) {
        /* KEY = 0xA5 in bits [31:24] */
        if ((val32 >> 24) == 0xA5) {
            if (val32 & (1U << 0)) { /* PROCRST */
                s->rstc_sr = (3U << 8) | (1U << 16); /* RSTTYP = 3, NRSTL = 1 */
            }
        }
    } else if (offset == RSTC_MR) {
        if ((val32 >> 24) == 0xA5) {
            s->rstc_mr = val32 & 0x00000F11U;
        }
    }
}

static uint64_t sam_supc_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    switch (offset) {
    case 0x04: return s->supc_smmr;
    case 0x08: return s->supc_mr;
    case 0x0C: return s->supc_wumr;
    case 0x10: return s->supc_wuir;
    case 0x14:
    {
        uint32_t sr = s->supc_sr;
        s->supc_sr &= ~0x0000005BU; /* WKUPS|FWUPS|BODRSTS|SMRSTS|SMOS are Read-to-Clear */
        return sr;
    }
    default: return 0;
    }
}

static void sam_supc_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    uint32_t val32 = value;
    switch (offset) {
    case 0x00: /* SUPC_CR */
        if ((val32 >> 24) == 0xA5U && (val32 & (1U << 3))) {
            s->supc_sr |= (1U << 7); /* OSCSEL = 1 */
        }
        break;
    case 0x04: s->supc_smmr = val32 & 0x0000370FU; break;
    case 0x08:
        if ((val32 >> 24) == 0xA5U) {
            s->supc_mr = val32 & 0x00FFFFFFU;
        }
        break;
    case 0x0C: s->supc_wumr = val32 & 0x000770EEU; break;
    case 0x10: s->supc_wuir = val32 & 0x3FFF3FFFU; break;
    default: break;
    }
}

static const MemoryRegionOps sam_supc_ops = {
    .read = sam_supc_read,
    .write = sam_supc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

static uint64_t sam_chipid_read(void *opaque, hwaddr offset, unsigned size)
{
    switch (offset) {
    case 0x00: /* CHIPID_CIDR: ATSAME70Q21B (Rev B) */
        return 0xA1020E01U;
    case 0x04: /* CHIPID_EXID: SAME70Q21 */
        return 0x00000002U;
    default:
        return 0;
    }
}

static const MemoryRegionOps sam_chipid_ops = {
    .read = sam_chipid_read,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

static const MemoryRegionOps sam_rstc_ops = {
    .read = sam_rstc_read,
    .write = sam_rstc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

/* UTMI (USB High-Speed UTMI+ Interface @ 0x400E0400, DS60001527D §20.3) */
static uint64_t sam_utmi_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    switch (offset) {
    case 0x10: /* UTMI_OHCIICR */
        return s->utmi_ohciicr;
    case 0x30: /* UTMI_CKTRIM */
        return s->utmi_cktrim;
    default:
        return 0;
    }
}

static void sam_utmi_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    uint32_t val32 = (uint32_t)value;
    switch (offset) {
    case 0x10:
        s->utmi_ohciicr = val32 & 0x00800007U;
        break;
    case 0x30:
        s->utmi_cktrim = val32 & 0x00010003U;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps sam_utmi_ops = {
    .read = sam_utmi_read,
    .write = sam_utmi_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

/* GPBR (General Purpose Backup Registers @ 0x400E1890, DS60001527D §27.3) */
static uint64_t sam_gpbr_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    unsigned idx = offset >> 2;
    if (idx < 8) {
        return s->gpbr[idx];
    }
    return 0;
}

static void sam_gpbr_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    unsigned idx = offset >> 2;
    if (idx < 8) {
        s->gpbr[idx] = (uint32_t)value;
    }
}

static const MemoryRegionOps sam_gpbr_ops = {
    .read = sam_gpbr_read,
    .write = sam_gpbr_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

/* RTT (Real-Time Timer @ 0x400E1830) registers: RTT_MR (0x00), RTT_AR (0x04), RTT_VR (0x08), RTT_SR (0x0C) */
#define RTT_MR 0x00
#define RTT_AR 0x04
#define RTT_VR 0x08
#define RTT_SR 0x0C

static void sam_rtt_update_irq(ATSAME70SoCState *s)
{
    bool irq = ((s->rtt_sr & 0x3U) & (s->rtt_mr >> 16)) != 0;
    qemu_set_irq(s->rtt_irq, irq ? 1 : 0);
}

static void sam_rtt_rearm(ATSAME70SoCState *s)
{
    if (!s->rtt_timer) {
        return;
    }
    if (s->rtt_mr & (1U << 20)) { /* RTTDIS */
        timer_del(s->rtt_timer);
        return;
    }
    uint32_t pres = s->rtt_mr & 0xFFFFU;
    uint32_t div = (pres == 0) ? 0x10000U : pres;
    uint64_t period_ns = ((uint64_t)div * 1000000000ULL) / 32768ULL;
    if (period_ns < 30000ULL) {
        period_ns = 30000ULL;
    }
    timer_mod(s->rtt_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + period_ns);
}

static void sam_rtt_tick(void *opaque)
{
    ATSAME70SoCState *s = opaque;
    if (s->rtt_mr & (1U << 20)) {
        return;
    }
    s->rtt_vr++;
    s->rtt_sr |= (1U << 1); /* RTTINC */
    if (s->rtt_vr == s->rtt_ar + 1U) {
        s->rtt_sr |= (1U << 0); /* ALMS */
    }
    sam_rtt_update_irq(s);
    sam_rtt_rearm(s);
}

static uint64_t sam_rtt_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    switch (offset) {
    case RTT_MR:
        return s->rtt_mr;
    case RTT_AR:
        return s->rtt_ar;
    case RTT_VR:
        return s->rtt_vr;
    case RTT_SR:
    {
        uint32_t val = s->rtt_sr;
        /* Silicon Truth: Read-to-Clear (RC) on reading RTT_SR */
        s->rtt_sr = 0;
        qemu_set_irq(s->rtt_irq, 0);
        return val;
    }
    default:
        return 0;
    }
}

static void sam_rtt_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    uint32_t val32 = value;

    switch (offset) {
    case RTT_MR:
        /* Bit 18: RTTRST (Restart/Reset Counter) */
        if (val32 & (1U << 18)) {
            s->rtt_vr = 0;
        }
        /* RTTRST is self-clearing command bit in hardware */
        s->rtt_mr = val32 & 0x0113FFFFU & ~(1U << 18);
        sam_rtt_rearm(s);
        sam_rtt_update_irq(s);
        break;
    case RTT_AR:
        s->rtt_ar = val32;
        /* Check if matching existing VR */
        if (s->rtt_vr == (s->rtt_ar + 1) || s->rtt_vr == s->rtt_ar) {
            s->rtt_sr |= (1U << 0); /* ALMS */
            sam_rtt_update_irq(s);
        }
        break;
    case RTT_VR:
        /* Strictly Read-Only in silicon: writes discarded */
        break;
    case RTT_SR:
        /* Strictly Read-Only in silicon: writes discarded */
        break;
    default:
        break;
    }
}

static const MemoryRegionOps sam_rtt_ops = {
    .read = sam_rtt_read,
    .write = sam_rtt_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

/* RTC Registers from 0x400E1860 (Datasheet DS60001527 §28) */
#define RTC_CR      0x00
#define RTC_MR      0x04
#define RTC_TIMR    0x08
#define RTC_CALR    0x0C
#define RTC_TIMALR  0x10
#define RTC_CALALR  0x14
#define RTC_SR      0x18
#define RTC_SCCR    0x1C
#define RTC_IER     0x20
#define RTC_IDR     0x24
#define RTC_IMR     0x28
#define RTC_VER     0x2C

static bool sam_rtc_is_valid_bcd_time(uint32_t val)
{
    uint32_t sec_u = val & 0xF;
    uint32_t sec_t = (val >> 4) & 0x7;
    uint32_t min_u = (val >> 8) & 0xF;
    uint32_t min_t = (val >> 12) & 0x7;
    uint32_t hr_u  = (val >> 16) & 0xF;
    uint32_t hr_t  = (val >> 20) & 0x3;

    if (sec_u > 9 || sec_t > 5) return false;
    if (min_u > 9 || min_t > 5) return false;
    if (hr_u > 9 || hr_t > 2) return false;
    if (hr_t == 2 && hr_u > 3) return false;
    return true;
}

static bool sam_rtc_is_valid_bcd_calendar(uint32_t val)
{
    uint32_t cent_u = val & 0xF;
    uint32_t cent_t = (val >> 4) & 0x7;
    uint32_t yr_u   = (val >> 8) & 0xF;
    uint32_t yr_t   = (val >> 12) & 0xF;
    uint32_t mo_u   = (val >> 16) & 0xF;
    uint32_t mo_t   = (val >> 20) & 0x1;
    uint32_t dt_u   = (val >> 24) & 0xF;
    uint32_t dt_t   = (val >> 28) & 0x3;

    if (cent_u > 9 || cent_t > 2) return false;
    if (yr_u > 9 || yr_t > 9) return false;
    uint32_t month = mo_t * 10U + mo_u;
    uint32_t date  = dt_t * 10U + dt_u;
    if (mo_u > 9 || mo_t > 1 || month < 1U || month > 12U) return false;
    if (dt_u > 9 || dt_t > 3 || date < 1U || date > 31U) return false;
    return true;
}

static uint64_t sam_rtc_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAME70SoCState *s = opaque;

    switch (offset) {
    case RTC_CR:     return s->rtc_cr;
    case RTC_MR:     return s->rtc_mr;
    case RTC_TIMR:   return s->rtc_timr;
    case RTC_CALR:   return s->rtc_calr;
    case RTC_TIMALR: return s->rtc_timalr;
    case RTC_CALALR: return s->rtc_calalr;
    case RTC_SR:     return s->rtc_sr;
    case RTC_SCCR:   return 0; /* Write-only in silicon */
    case RTC_IER:    return 0; /* Write-only in silicon */
    case RTC_IDR:    return 0; /* Write-only in silicon */
    case RTC_IMR:    return s->rtc_imr;
    case RTC_VER:    return s->rtc_ver;
    default:         return 0;
    }
}

static void sam_rtc_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    uint32_t val32 = value;

    switch (offset) {
    case RTC_CR:
        if (s->rtc_wpmr & 1U) {
            break;
        }
        s->rtc_cr = val32 & 0x00030303U;
        /* Silicon Truth: UPDTIM (bit 0) or UPDCAL (bit 1) asserts ACKUPD in RTC_SR */
        if (val32 & 0x03) {
            s->rtc_sr |= (1U << 0); /* ACKUPD = 1 */
        }
        qemu_set_irq(s->rtc_irq, (s->rtc_sr & s->rtc_imr) ? 1 : 0);
        break;
    case RTC_MR:
        if (!(s->rtc_wpmr & 1U)) {
            s->rtc_mr = val32 & 0x3777FF13U;
        }
        break;
    case RTC_TIMR:
        s->rtc_timr = val32;
        if (!sam_rtc_is_valid_bcd_time(val32)) {
            s->rtc_ver |= (1U << 0); /* NVTIM */
        } else {
            s->rtc_ver &= ~(1U << 0);
        }
        break;
    case RTC_CALR:
        s->rtc_calr = val32;
        if (!sam_rtc_is_valid_bcd_calendar(val32)) {
            s->rtc_ver |= (1U << 1); /* NVCAL */
        } else {
            s->rtc_ver &= ~(1U << 1);
        }
        break;
    case RTC_TIMALR:
        if (!(s->rtc_wpmr & 1U)) {
            s->rtc_timalr = val32;
        }
        break;
    case RTC_CALALR:
        if (!(s->rtc_wpmr & 1U)) {
            s->rtc_calalr = val32;
        }
        break;
    case RTC_SR:
        /* Strictly Read-Only in silicon: writes discarded */
        break;
    case RTC_SCCR:
        /* Status Clear Command Register clears RTC_SR flags */
        s->rtc_sr &= ~(val32 & 0x3F);
        qemu_set_irq(s->rtc_irq, (s->rtc_sr & s->rtc_imr) ? 1 : 0);
        break;
    case RTC_IER:
        s->rtc_imr |= (val32 & 0x3F);
        qemu_set_irq(s->rtc_irq, (s->rtc_sr & s->rtc_imr) ? 1 : 0);
        break;
    case RTC_IDR:
        s->rtc_imr &= ~(val32 & 0x3F);
        qemu_set_irq(s->rtc_irq, (s->rtc_sr & s->rtc_imr) ? 1 : 0);
        break;
    case RTC_VER:
        /* Strictly Read-Only in silicon: writes discarded */
        break;
    default:
        break;
    }
}

static const MemoryRegionOps sam_rtc_ops = {
    .read = sam_rtc_read,
    .write = sam_rtc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

/* TWIHS0 (Two-Wire Interface High Speed @ 0x40018000) with simulated FXOS8700CQ @ 0x1D */
#define TWIHS_CR   0x00
#define TWIHS_MMR  0x04
#define TWIHS_IADR 0x0C
#define TWIHS_CWGR 0x10
#define TWIHS_SR   0x20
#define TWIHS_IER  0x24
#define TWIHS_IDR  0x28
#define TWIHS_IMR  0x2C
#define TWIHS_RHR   0x30
#define TWIHS_THR   0x34
#define TWIHS_SMBTR 0x38
#define TWIHS_FILTR 0x44
#define TWIHS_SWMR  0x4C
#define TWIHS_WPMR  0xE4
#define TWIHS_WPSR  0xE8
#define TWIHS_VER   0xFC

static void sam_twihs_update_irq(SamTwihsState *t)
{
    qemu_set_irq(t->irq, (t->sr & t->imr) ? 1 : 0);
}

static uint64_t sam_twihs_read(void *opaque, hwaddr offset, unsigned size)
{
    SamTwihsState *t = opaque;
    switch (offset) {
    case TWIHS_MMR:  return t->mmr;
    case 0x08:       return t->smr; /* TWIHS_SMR */
    case TWIHS_IADR: return t->iadr;
    case TWIHS_CWGR: return t->cwgr;
    case TWIHS_SR:
    {
        uint32_t val = t->sr;
        t->sr &= ~0x01C0U; /* OVRE(6), UNRE(7), NACK(8) cleared on read */
        sam_twihs_update_irq(t);
        return val;
    }
    case TWIHS_IMR:  return t->imr;
    case TWIHS_RHR:
        t->sr &= ~(1U << 1); /* RXRDY cleared on RHR read */
        sam_twihs_update_irq(t);
        return t->rhr;
    case TWIHS_SMBTR: return t->smbtr;
    case TWIHS_FILTR: return t->filtr;
    case TWIHS_SWMR:  return t->swmr;
    case TWIHS_WPMR:
        return t->wpmr & 1U;
    case TWIHS_WPSR:
    {
        uint32_t wpsr = t->wpsr;
        t->wpsr = 0; /* Read-to-Clear */
        return wpsr;
    }
    case TWIHS_VER:  return 0x00000602U;
    default:         return 0;
    }
}

static void sam_twihs_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    SamTwihsState *t = opaque;
    uint32_t val32 = value;
    uint8_t dadr = (t->mmr >> 16) & 0x7FU;
    bool mread = (t->mmr & (1U << 12)) != 0;

    if (offset == TWIHS_WPMR) {
        if ((val32 & 0xFFFFFF00U) == 0x54574900U) { /* "TWI" */
            t->wpmr = val32 & 1U;
        } else if (t->wpmr & 1U) {
            t->wpsr = 1U | (0xE4U << 8);
        }
        return;
    }
    if ((t->wpmr & 1U) &&
        (offset == TWIHS_MMR || offset == 0x08 || offset == TWIHS_IADR ||
         offset == TWIHS_CWGR || offset == TWIHS_SMBTR || offset == TWIHS_FILTR ||
         offset == TWIHS_SWMR)) {
        t->wpsr = 1U | (((uint32_t)offset & 0xFFFFU) << 8);
        return;
    }

    switch (offset) {
    case TWIHS_CR:
        if (val32 & (1U << 7)) { /* SWRST */
            t->mmr = 0;
            t->smr = 0;
            t->iadr = 0;
            t->cwgr = 0;
            t->smbtr = 0;
            t->filtr = 0;
            t->swmr = 0;
            t->sr = 0x03000009U; /* SDA=1, SCL=1, SVREAD=1, TXCOMP=1 per DS60001527D §43.7 */
            t->imr = 0;
            t->rhr = 0;
            t->wpsr = 0;
            t->reg_ptr = 0;
            t->reg_latched = false;
            sam_twihs_update_irq(t);
        }
        if (val32 & (1U << 2)) { /* MSEN: Master Mode Enable -> TXRDY=1 */
            t->sr |= (1U << 2);
            sam_twihs_update_irq(t);
        }
        if (val32 & (1U << 3)) { /* MSDIS */
            t->sr &= ~(1U << 2);
            sam_twihs_update_irq(t);
        }
        if ((val32 & (1U << 0)) && mread) { /* START in Master Read */
            if (t->has_fxos8700 && dadr == 0x1DU) {
                uint8_t reg = t->reg_latched ? t->reg_ptr : (uint8_t)(t->iadr & 0xFFU);
                t->rhr = (reg == 0x0DU) ? 0xC7U : 0x00U; /* FXOS8700CQ WHO_AM_I */
                t->sr |= (1U << 1) | (1U << 0); /* RXRDY | TXCOMP */
                t->sr &= ~(1U << 8);
            } else {
                t->sr |= (1U << 8) | (1U << 0); /* NACK | TXCOMP */
                t->sr &= ~(1U << 1);
            }
            sam_twihs_update_irq(t);
        }
        break;
    case TWIHS_MMR:
        t->mmr = val32 & 0x017F1F00U;
        break;
    case 0x08: /* TWIHS_SMR */
        t->smr = val32;
        break;
    case TWIHS_IADR:
        t->iadr = val32 & 0x00FFFFFFU;
        break;
    case TWIHS_CWGR:
        t->cwgr = val32 & 0x3F07FFFFU;
        break;
    case TWIHS_SMBTR:
        t->smbtr = val32;
        break;
    case TWIHS_FILTR:
        t->filtr = val32 & 0x00000707U;
        break;
    case TWIHS_SWMR:
        t->swmr = val32;
        break;
    case TWIHS_IER:
        t->imr = (t->imr | val32) & 0x001F0FF7U;
        sam_twihs_update_irq(t);
        break;
    case TWIHS_IDR:
        t->imr = (t->imr & ~val32) & 0x001F0FF7U;
        sam_twihs_update_irq(t);
        break;
    case TWIHS_THR:
        t->thr = (uint8_t)val32;
        if (t->has_fxos8700 && dadr == 0x1DU) {
            t->reg_ptr = t->thr;
            t->reg_latched = true;
            t->sr |= (1U << 2) | (1U << 0); /* TXRDY | TXCOMP */
            t->sr &= ~(1U << 8);
        } else {
            t->sr |= (1U << 8) | (1U << 0); /* NACK */
        }
        sam_twihs_update_irq(t);
        break;
    default:
        break;
    }
}

static const MemoryRegionOps sam_twihs_ops = {
    .read = sam_twihs_read,
    .write = sam_twihs_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

/* TC0..3 (Timer Counters, 3 channels + QDEC block each) */
static void sam_tc_rearm(SamTcState *tc, uint32_t ch)
{
    if (!tc->timer[ch]) {
        return;
    }
    if (!(tc->sr[ch] & (1U << 16))) { /* CLKSTA == 0 */
        timer_del(tc->timer[ch]);
        return;
    }
    timer_mod(tc->timer[ch], qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + 10000ULL);
}

static void sam_tc_tick(void *opaque)
{
    SamTcChanCtx *ctx = opaque;
    SamTcState *tc = ctx->tc;
    uint32_t ch = ctx->ch;
    if (!(tc->sr[ch] & (1U << 16))) {
        return;
    }
    tc->cv[ch] = (tc->cv[ch] + 1U) & 0xFFFFU;
    if (tc->cv[ch] == 0U) {
        tc->sr[ch] |= (1U << 0); /* COVFS */
    }
    if ((tc->cmr[ch] & (1U << 15)) && tc->rc[ch] > 0U && tc->cv[ch] == (tc->rc[ch] & 0xFFFFU)) {
        tc->sr[ch] |= (1U << 4); /* CPCS */
        if (tc->cmr[ch] & (1U << 14)) { /* CPCTRG */
            tc->cv[ch] = 0U;
        }
    }
    qemu_set_irq(tc->irq[ch], (tc->sr[ch] & tc->imr[ch] & 0xFFU) ? 1 : 0);
    sam_tc_rearm(tc, ch);
}

static uint64_t sam_tc_read(void *opaque, hwaddr offset, unsigned size)
{
    SamTcState *tc = opaque;
    if (offset < 0xC0) {
        uint32_t ch = offset >> 6;
        uint32_t reg = offset & 0x3F;
        switch (reg) {
        case 0x04: return tc->cmr[ch];
        case 0x08: return tc->smmr[ch];
        case 0x0C: return tc->ra[ch]; /* TC_RAB */
        case 0x10: return tc->cv[ch];
        case 0x14: return tc->ra[ch];
        case 0x18: return tc->rb[ch];
        case 0x1C: return tc->rc[ch];
        case 0x20:
        {
            uint32_t val = tc->sr[ch];
            tc->sr[ch] &= ~(0xFFU); /* Flags cleared on read, CLKSTA kept */
            qemu_set_irq(tc->irq[ch], 0);
            return val;
        }
        case 0x2C: return tc->imr[ch];
        case 0x30: return tc->emr[ch];
        default:   return 0;
        }
    }
    switch (offset) {
    case 0xC4: return tc->bmr;
    case 0xD0: return tc->qimr;
    case 0xD4:
    {
        uint32_t val = tc->qisr;
        tc->qisr &= ~(0x0FU); /* IDX, DIRCHG, QERR, MPE cleared on read */
        return val;
    }
    case 0xD8: return tc->fmr;
    case 0xE4: return tc->wpmr & 0x1U;
    case 0xE8:
    {
        uint32_t wpsr = tc->wpsr;
        tc->wpsr = 0;
        return wpsr;
    }
    case 0xFC: return 0x00000403U;
    default:   return 0;
    }
}

static void sam_tc_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    SamTcState *tc = opaque;
    uint32_t val32 = value;
    if (offset == 0xE4) { /* TC_WPMR */
        if ((val32 & 0xFFFFFF00U) == 0x54494D00U) { /* "TIM" */
            tc->wpmr = val32 & 0x1U;
        } else if (tc->wpmr & 0x1U) {
            tc->wpsr = 1U | ((uint32_t)offset << 8);
        }
        return;
    }
    if (offset < 0xC0) {
        uint32_t ch = offset >> 6;
        uint32_t reg = offset & 0x3F;
        switch (reg) {
        case 0x00: /* TC_CCR */
            if (val32 & (1U << 0)) {
                tc->sr[ch] |= (1U << 16); /* CLKSTA = 1 */
            }
            if (val32 & (1U << 1)) {
                tc->sr[ch] &= ~(1U << 16);
                if (tc->timer[ch]) {
                    timer_del(tc->timer[ch]);
                }
            }
            if ((val32 & (1U << 2)) && (tc->sr[ch] & (1U << 16))) { /* SWTRG */
                if ((tc->bmr & (1U << 8)) && (tc->bmr & (1U << 9)) && ch == 0) {
                    tc->cv[0] = 4096U; /* 1024-line 4x QDEC position */
                    tc->qisr |= (1U << 0); /* IDX */
                } else if ((tc->bmr & (1U << 8)) && (tc->bmr & (1U << 10)) && ch == 1) {
                    tc->cv[1] = 1500U; /* Velocity capture */
                } else {
                    tc->cv[ch] = 0U;
                    sam_tc_rearm(tc, ch);
                }
            }
            break;
        case 0x04:
            if (tc->wpmr & 0x1U) { tc->wpsr = 1U | ((uint32_t)offset << 8); }
            else { tc->cmr[ch] = (val32 & (1U << 15)) ? val32 : (val32 & 0x000FC7FFU); }
            break;
        case 0x08: /* TC_SMMR */
            if (tc->wpmr & 0x1U) { tc->wpsr = 1U | ((uint32_t)offset << 8); }
            else { tc->smmr[ch] = val32 & 0x3U; }
            break;
        case 0x14:
            if (tc->wpmr & 0x1U) { tc->wpsr = 1U | ((uint32_t)offset << 8); }
            else if (tc->cmr[ch] & (1U << 15)) { tc->ra[ch] = val32; }
            break;
        case 0x18:
            if (tc->wpmr & 0x1U) { tc->wpsr = 1U | ((uint32_t)offset << 8); }
            else if (tc->cmr[ch] & (1U << 15)) { tc->rb[ch] = val32; }
            break;
        case 0x1C:
            if (tc->wpmr & 0x1U) { tc->wpsr = 1U | ((uint32_t)offset << 8); }
            else { tc->rc[ch] = val32; }
            break;
        case 0x24:
            tc->imr[ch] = (tc->imr[ch] | val32) & 0x000000FFU;
            qemu_set_irq(tc->irq[ch], (tc->sr[ch] & tc->imr[ch] & 0xFFU) ? 1 : 0);
            break;
        case 0x28:
            tc->imr[ch] = (tc->imr[ch] & ~val32) & 0x000000FFU;
            qemu_set_irq(tc->irq[ch], (tc->sr[ch] & tc->imr[ch] & 0xFFU) ? 1 : 0);
            break;
        case 0x30:
            if (tc->wpmr & 0x1U) { tc->wpsr = 1U | ((uint32_t)offset << 8); }
            else { tc->emr[ch] = val32 & 0x00000133U; }
            break;
        default:   break;
        }
        return;
    }
    switch (offset) {
    case 0xC0: /* TC_BCR SYNC */
        if (val32 & 0x1U) {
            if ((tc->bmr & (1U << 8)) && (tc->bmr & (1U << 9))) {
                tc->cv[0] = 4096U;
                tc->qisr |= (1U << 0); /* IDX */
            }
            if ((tc->bmr & (1U << 8)) && (tc->bmr & (1U << 10))) {
                tc->cv[1] = 1500U;
            }
        }
        break;
    case 0xC4:
        if (tc->wpmr & 0x1U) { tc->wpsr = 1U | ((uint32_t)offset << 8); }
        else { tc->bmr = val32 & 0x03F3FF3FU; }
        break;
    case 0xC8: tc->qimr |= (val32 & 0x0FU); break;
    case 0xCC: tc->qimr &= ~(val32 & 0x0FU); break;
    case 0xD8:
        if (tc->wpmr & 0x1U) { tc->wpsr = 1U | ((uint32_t)offset << 8); }
        else { tc->fmr = val32 & 0x03U; }
        break;
    default:   break;
    }
}

static const MemoryRegionOps sam_tc_ops = {
    .read = sam_tc_read,
    .write = sam_tc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

/* ACC (Analog Comparator Controller @ 0x40044000, IRQ 33) */
static void sam_acc_update_irq(ATSAME70SoCState *s)
{
    qemu_set_irq(s->acc_irq, (s->acc_isr & s->acc_imr & 0x1U) ? 1 : 0);
}

static uint64_t sam_acc_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    switch (offset) {
    case 0x04: return s->acc_mr;
    case 0x2C: return s->acc_imr;
    case 0x30:
    {
        uint32_t v = s->acc_isr;
        s->acc_isr &= ~0x1U; /* CE cleared on read */
        sam_acc_update_irq(s);
        return v;
    }
    case 0x94: return s->acc_acr;
    case 0xE4: return s->acc_wpmr & 0x1U;
    case 0xE8:
    {
        uint32_t v = s->acc_wpsr;
        s->acc_wpsr = 0;
        return v;
    }
    case 0xFC: /* ACC_VER */
        return 0x00000110U;
    default: return 0;
    }
}

static void sam_acc_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    uint32_t val32 = (uint32_t)value;
    switch (offset) {
    case 0x00: /* ACC_CR */
        if (val32 & 0x1U) {
            s->acc_mr = 0;
            s->acc_imr = 0;
            s->acc_isr = 0;
            s->acc_acr = 0;
            sam_acc_update_irq(s);
        }
        break;
    case 0x04: /* ACC_MR */
        if (s->acc_wpmr & 0x1U) {
            s->acc_wpsr = 0x1U | (0x04U << 8);
            break;
        }
        s->acc_mr = val32 & 0x00007777U;
        if (!(s->acc_mr & (1U << 8))) {
            s->acc_isr &= ~((1U << 1) | (1U << 31));
        } else {
            uint32_t selminus = s->acc_mr & 0x7U;
            uint32_t selplus = (s->acc_mr >> 4) & 0x7U;
            bool sco = selplus > selminus;
            if (s->acc_mr & (1U << 12)) {
                sco = !sco;
            }
            bool prev = (s->acc_isr & (1U << 1)) != 0;
            if (sco) s->acc_isr |= (1U << 1); else s->acc_isr &= ~(1U << 1);
            uint32_t edgetyp = (s->acc_mr >> 9) & 0x3U;
            if ((edgetyp == 0 && !prev && sco) ||
                (edgetyp == 1 && prev && !sco) ||
                (edgetyp == 2 && prev != sco)) {
                s->acc_isr |= 0x1U;
            }
        }
        sam_acc_update_irq(s);
        break;
    case 0x24: s->acc_imr |= (val32 & 0x1U); sam_acc_update_irq(s); break;
    case 0x28: s->acc_imr &= ~(val32 & 0x1U); sam_acc_update_irq(s); break;
    case 0x94:
        if (s->acc_wpmr & 0x1U) {
            s->acc_wpsr = 0x1U | (0x94U << 8);
            break;
        }
        s->acc_acr = val32 & 0x7U;
        break;
    case 0xE4:
        if ((val32 & 0xFFFFFF00U) == 0x41434300U) {
            s->acc_wpmr = val32 & 0x1U;
        } else if (s->acc_wpmr & 0x1U) {
            s->acc_wpsr = 0x1U | (0xE4U << 8);
        }
        break;
    default:
        break;
    }
}

static const MemoryRegionOps sam_acc_ops = {
    .read = sam_acc_read,
    .write = sam_acc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

enum {
    SAM_BLK_SMC = 0,
    SAM_BLK_SSC = 1,
    SAM_BLK_ISI = 2,
    SAM_BLK_SDRAMC = 3,
    SAM_BLK_I2SC = 4,
};

static uint64_t sam_wpmr_block_read(void *opaque, hwaddr offset, unsigned size)
{
    typeof(((ATSAME70SoCState *)0)->sys_blocks[0]) *blk = opaque;
    if (offset == 0xE4) {
        return blk->wpmr & 1U;
    }
    if (offset == 0xE8) {
        uint32_t v = blk->wpsr;
        blk->wpsr = 0;
        return v;
    }
    if (offset == 0xFC) {
        return blk->version;
    }
    switch (blk->kind) {
    case SAM_BLK_SSC:
        if (offset == 0x00 || offset == 0x24 || offset == 0x44 || offset == 0x48) return 0; /* WO */
        if (offset == 0x40) return blk->sr;
        if (offset == 0x4C) return blk->imr;
        break;
    case SAM_BLK_ISI:
        if (offset == 0x10 || offset == 0x18 || offset == 0x1C) return 0; /* WO */
        if (offset == 0x14) return blk->sr;
        if (offset == 0x20) return blk->imr;
        break;
    case SAM_BLK_SDRAMC:
        if (offset == 0x14 || offset == 0x18) return 0; /* WO */
        if (offset == 0x1C) return blk->imr;
        if (offset == 0x20) return blk->sr;
        break;
    case SAM_BLK_I2SC:
        if (offset == 0x00 || offset == 0x0C || offset == 0x10 ||
            offset == 0x18 || offset == 0x1C || offset == 0x28) return 0; /* WO */
        if (offset == 0x08) return blk->sr;
        if (offset == 0x20) return blk->imr;
        break;
    default:
        break;
    }
    uint32_t idx = (uint32_t)(offset >> 2);
    return (idx < 64) ? blk->regs[idx] : 0;
}

static void sam_wpmr_block_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    typeof(((ATSAME70SoCState *)0)->sys_blocks[0]) *blk = opaque;
    uint32_t v = (uint32_t)val;
    if (offset == 0xE4) {
        if ((v & 0xFFFFFF00U) == blk->wpkey) {
            blk->wpmr = v & 1U;
        } else if (blk->wpmr & 1U) {
            blk->wpsr = 1U | (0xE4U << 8);
        }
        return;
    }
    if (offset == 0xE8 || offset == 0xFC) { /* WPSR / VERSION are Read-Only */
        return;
    }
    /* Non-write-protected CR/IER/IDR/SCR/SSR/THR registers per DS60001527D */
    if (blk->kind == SAM_BLK_SSC) {
        if (offset == 0x00) {
            if (v & 0x8000U) {
                memset(blk->regs, 0, sizeof(blk->regs));
                blk->sr = 0; blk->imr = 0;
            }
            return;
        }
        if (offset == 0x44) { blk->imr = (blk->imr | v) & 0x00000F33U; return; }
        if (offset == 0x48) { blk->imr = (blk->imr & ~v) & 0x00000F33U; return; }
        if (offset == 0x24) { return; } /* THR WO */
        if (offset == 0x20 || offset == 0x40 || offset == 0x4C) { return; } /* RO */
    } else if (blk->kind == SAM_BLK_ISI) {
        if (offset == 0x10) {
            if (v & 0x4U) {
                memset(blk->regs, 0, sizeof(blk->regs));
                blk->sr = 0; blk->imr = 0;
            }
            return;
        }
        if (offset == 0x18) { blk->imr = (blk->imr | v) & 0x0F030406U; return; }
        if (offset == 0x1C) { blk->imr = (blk->imr & ~v) & 0x0F030406U; return; }
        if (offset == 0x14 || offset == 0x20) { return; } /* RO */
    } else if (blk->kind == SAM_BLK_SDRAMC) {
        if (offset == 0x14) { blk->imr = (blk->imr | v) & 0x00000001U; return; }
        if (offset == 0x18) { blk->imr = (blk->imr & ~v) & 0x00000001U; return; }
        if (offset == 0x1C || offset == 0x20) { return; } /* RO */
    } else if (blk->kind == SAM_BLK_I2SC) {
        if (offset == 0x00) {
            if (v & 0x80U) {
                memset(blk->regs, 0, sizeof(blk->regs));
                blk->sr = 0; blk->imr = 0;
            }
            return;
        }
        if (offset == 0x0C) { blk->sr &= ~v; return; } /* I2SC_SCR */
        if (offset == 0x10) { blk->sr |= v; return; }  /* I2SC_SSR */
        if (offset == 0x18) { blk->imr = (blk->imr | v) & 0x00000066U; return; }
        if (offset == 0x1C) { blk->imr = (blk->imr & ~v) & 0x00000066U; return; }
        if (offset == 0x28) { return; } /* THR WO */
        if (offset == 0x08 || offset == 0x20 || offset == 0x24) { return; } /* RO */
    }
    if (blk->wpmr & 1U) {
        blk->wpsr = 1U | (((uint32_t)offset & 0xFFFFU) << 8);
        return;
    }
    if (blk->kind == SAM_BLK_SSC) {
        if (offset == 0x04) v &= 0x00000FFFU;
        else if (offset == 0x10) v &= 0xFFFF1FFFU;
        else if (offset == 0x14) v &= 0xF17F0FBFU;
        else if (offset == 0x18) v &= 0xFFFF0FFFU;
        else if (offset == 0x1C) v &= 0xF1FF0FBFU;
    } else if (blk->kind == SAM_BLK_ISI && offset == 0x00) {
        v &= 0xFFFFFF3FU;
    } else if (blk->kind == SAM_BLK_I2SC && offset == 0x04) {
        v &= 0xFF3F771DU;
    } else if (blk->kind == SAM_BLK_SMC) {
        if (offset < 0x40) {
            uint32_t r = (uint32_t)(offset & 0xFU);
            if (r == 0x00) v &= 0x3F3F3F3FU;
            else if (r == 0x04) v &= 0x7F7F7F7FU;
            else if (r == 0x08) v &= 0x01FF01FFU;
        } else if (offset == 0x80) {
            v &= 0x000F0001U;
        }
    } else if (blk->kind == SAM_BLK_SDRAMC) {
        if (offset == 0x00) v &= 0x00000007U;
        else if (offset == 0x04) v &= 0x00000FFFU;
        else if (offset == 0x10) v &= 0x00003F73U;
        else if (offset == 0x24) v &= 0x00000003U;
        else if (offset == 0x28) v &= 0x0000010FU;
    }
    uint32_t idx = (uint32_t)(offset >> 2);
    if (idx < 64) {
        blk->regs[idx] = v;
    }
}

static const MemoryRegionOps sam_wpmr_block_ops = {
    .read = sam_wpmr_block_read,
    .write = sam_wpmr_block_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

static uint64_t sam_dwt_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAME70SoCState *s = ATSAME70_SOC(opaque);
    switch (offset) {
    case 0x00:
        return s->dwt_ctrl;
    case 0x04:
        if (s->dwt_ctrl & 1U) {
            int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            uint64_t elapsed = (now > s->dwt_base_ns) ? (uint64_t)(now - s->dwt_base_ns) : 0ULL;
            uint32_t cyc = s->dwt_cyccnt_offset + (uint32_t)((elapsed * 300ULL) / 1000ULL);
            if (cyc <= s->dwt_last_cyc) {
                s->dwt_cyccnt_offset += 64U;
                cyc = s->dwt_cyccnt_offset + (uint32_t)((elapsed * 300ULL) / 1000ULL);
            }
            s->dwt_last_cyc = cyc;
            return cyc;
        }
        return s->dwt_cyccnt_offset;
    default:
        return 0;
    }
}

static void sam_dwt_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    ATSAME70SoCState *s = ATSAME70_SOC(opaque);
    uint32_t v = (uint32_t)val;
    if (offset == 0x00) {
        bool was_en = (s->dwt_ctrl & 1U) != 0;
        bool now_en = (v & 1U) != 0;
        int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        if (was_en && !now_en) {
            uint64_t elapsed = (now > s->dwt_base_ns) ? (uint64_t)(now - s->dwt_base_ns) : 0ULL;
            s->dwt_cyccnt_offset += (uint32_t)((elapsed * 300ULL) / 1000ULL);
        } else if (!was_en && now_en) {
            s->dwt_base_ns = now;
        }
        s->dwt_ctrl = (v & 0x007FFFFFU) | 0x40000000U;
    } else if (offset == 0x04) {
        s->dwt_cyccnt_offset = v;
        s->dwt_last_cyc = v;
        s->dwt_base_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    }
}

static const MemoryRegionOps sam_dwt_ops = {
    .read = sam_dwt_read,
    .write = sam_dwt_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

static void atsame70_soc_init(Object *obj)
{
    ATSAME70SoCState *s = ATSAME70_SOC(obj);

    object_initialize_child(obj, "armv7m", &s->armv7m, TYPE_ARMV7M);
    object_initialize_child(obj, "pioa", &s->pioa, TYPE_SAM_PIO);
    object_initialize_child(obj, "piob", &s->piob, TYPE_SAM_PIO);
    object_initialize_child(obj, "pioc", &s->pioc, TYPE_SAM_PIO);
    object_initialize_child(obj, "piod", &s->piod, TYPE_SAM_PIO);
    object_initialize_child(obj, "pioe", &s->pioe, TYPE_SAM_PIO);
    object_initialize_child(obj, "uart0", &s->uart0, TYPE_SAM_UART);
    object_initialize_child(obj, "uart1", &s->uart1, TYPE_SAM_UART);
    object_initialize_child(obj, "uart2", &s->uart2, TYPE_SAM_UART);
    object_initialize_child(obj, "uart3", &s->uart3, TYPE_SAM_UART);
    object_initialize_child(obj, "uart4", &s->uart4, TYPE_SAM_UART);
    object_initialize_child(obj, "usart0", &s->usart0, TYPE_SAM_UART);
    object_initialize_child(obj, "usart1", &s->usart1, TYPE_SAM_UART);
    object_initialize_child(obj, "usart2", &s->usart2, TYPE_SAM_UART);
    object_initialize_child(obj, "pwm0", &s->pwm0, TYPE_SAM_PWM);
    object_initialize_child(obj, "pwm1", &s->pwm1, TYPE_SAM_PWM);
    object_initialize_child(obj, "afec0", &s->afec0, TYPE_SAM_AFEC);
    object_initialize_child(obj, "afec1", &s->afec1, TYPE_SAM_AFEC);
    object_initialize_child(obj, "xdmac", &s->xdmac, TYPE_SAM_XDMAC);
    object_initialize_child(obj, "gmac", &s->gmac, TYPE_CADENCE_GEM);
    object_initialize_child(obj, "spi0", &s->spi0, TYPE_SAM_SPI);
    object_initialize_child(obj, "spi1", &s->spi1, TYPE_SAM_SPI);
    object_initialize_child(obj, "mcan0", &s->mcan0, TYPE_SAM_MCAN);
    object_initialize_child(obj, "mcan1", &s->mcan1, TYPE_SAM_MCAN);
    object_initialize_child(obj, "usbhs", &s->usbhs, TYPE_SAM_USBHS);
    object_initialize_child(obj, "trng", &s->trng, TYPE_SAM_TRNG);
    object_initialize_child(obj, "aes", &s->aes, TYPE_SAM_AES);
    object_initialize_child(obj, "icm", &s->icm, TYPE_SAM_ICM);
    object_initialize_child(obj, "cache", &s->cache, TYPE_SAM_CACHE);
    object_initialize_child(obj, "qspi", &s->qspi, TYPE_SAM_QSPI);
    object_initialize_child(obj, "dacc", &s->dacc, TYPE_SAM_DACC);
    object_initialize_child(obj, "matrix", &s->matrix, TYPE_SAM_MATRIX);
    object_initialize_child(obj, "hsmci", &s->hsmci, TYPE_SAM_HSMCI);

    s->sysclk = qdev_init_clock_in(DEVICE(s), "sysclk", NULL, NULL, 0);
}

static void atsame70_soc_realize(DeviceState *dev, Error **errp)
{
    ATSAME70SoCState *s = ATSAME70_SOC(dev);
    MemoryRegion *system_memory = get_system_memory();
    DeviceState *armv7m;

    /* 1. Internal Flash (2048 KB @ 0x00400000) */
    memory_region_init_rom(&s->flash, OBJECT(dev), "atsame70.flash",
                           ATSAME70_FLASH_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, ATSAME70_FLASH_BASE, &s->flash);

    /* 2. Boot Mirror Alias (2048 KB @ 0x00000000 mirroring Flash) */
    memory_region_init_alias(&s->flash_alias, OBJECT(dev), "atsame70.flash_alias",
                             &s->flash, 0, ATSAME70_FLASH_SIZE);
    memory_region_add_subregion(system_memory, ATSAME70_BOOT_BASE, &s->flash_alias);

    /* 3. Internal SRAM (384 KB @ 0x20000000) */
    memory_region_init_ram(&s->sram, OBJECT(dev), "atsame70.sram",
                           ATSAME70_SRAM_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, ATSAME70_SRAM_BASE, &s->sram);

    /* 4. SRAM Alias @ 0x20400000 */
    memory_region_init_alias(&s->sram_alias, OBJECT(dev), "atsame70.sram_alias",
                             &s->sram, 0, ATSAME70_SRAM_SIZE);
    memory_region_add_subregion(system_memory, ATSAME70_SRAM_ALIAS, &s->sram_alias);

    /* 4b. Boot ROM (16 KB RO @ 0x00800000), External EBI CS0..CS3 (16 MB each), SDRAM (2 MB) & USBHS DPRAM (64 KB) */
    memory_region_init_rom(&s->boot_rom, OBJECT(dev), "atsame70.boot_rom",
                           ATSAME70_BOOT_ROM_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, ATSAME70_BOOT_ROM_BASE, &s->boot_rom);

    memory_region_init_ram(&s->ebi_cs0, OBJECT(dev), "atsame70.ebi_cs0",
                           ATSAME70_EBI_CS0_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, ATSAME70_EBI_CS0_BASE, &s->ebi_cs0);

    memory_region_init_ram(&s->ebi_cs1, OBJECT(dev), "atsame70.ebi_cs1",
                           ATSAME70_EBI_CS0_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, ATSAME70_EBI_CS1_BASE, &s->ebi_cs1);

    memory_region_init_ram(&s->ebi_cs2, OBJECT(dev), "atsame70.ebi_cs2",
                           ATSAME70_EBI_CS0_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, ATSAME70_EBI_CS2_BASE, &s->ebi_cs2);

    memory_region_init_ram(&s->ebi_cs3, OBJECT(dev), "atsame70.ebi_cs3",
                           ATSAME70_EBI_CS0_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, ATSAME70_EBI_CS3_BASE, &s->ebi_cs3);

    memory_region_init_ram(&s->sdram, OBJECT(dev), "atsame70.sdram",
                           ATSAME70_SDRAM_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, ATSAME70_SDRAM_BASE, &s->sdram);

    memory_region_init_ram(&s->usbhs_dpram, OBJECT(dev), "atsame70.usbhs_dpram",
                           ATSAME70_USBHS_DPRAM_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, ATSAME70_USBHS_DPRAM_BASE, &s->usbhs_dpram);

    /* 5. Cortex-M7 Core (ARMv7M) */
    armv7m = DEVICE(&s->armv7m);
    qdev_prop_set_uint32(armv7m, "num-irq", 96);
    qdev_prop_set_uint32(armv7m, "mpu-ns-regions", 16);
    qdev_prop_set_uint8(armv7m, "num-prio-bits", 3);
    qdev_prop_set_string(armv7m, "cpu-type", ARM_CPU_TYPE_NAME("cortex-m7"));
    qdev_prop_set_bit(armv7m, "enable-bitband", true);
    qdev_connect_clock_in(armv7m, "cpuclk", s->sysclk);
    object_property_set_link(OBJECT(&s->armv7m), "memory",
                             OBJECT(system_memory), &error_abort);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->armv7m), errp)) {
        return;
    }

    /* 6. PMC Peripheral (0x400E0600) -> IRQ 5 */
    memory_region_init_io(&s->pmc_iomem, OBJECT(dev), &sam_pmc_ops, s,
                          "atsame70.pmc", 0x200);
    memory_region_add_subregion(system_memory, ATSAME70_PMC_BASE, &s->pmc_iomem);
    s->pmc_irq = qdev_get_gpio_in(armv7m, 5);

    /* 7. WDT Peripheral (0x400E1850, size 0x10) & RSWDT Peripheral (0x400E1900, size 0x10) */
    memory_region_init_io(&s->wdt_iomem, OBJECT(dev), &sam_wdt_ops, s,
                          "atsame70.wdt", 0x10);
    memory_region_add_subregion(system_memory, ATSAME70_WDT_BASE, &s->wdt_iomem);
    s->wdt_irq = qdev_get_gpio_in(armv7m, 4);
    s->wdt_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, sam_wdt_timeout, s);

    memory_region_init_io(&s->rswdt_iomem, OBJECT(dev), &sam_rswdt_ops, s,
                          "atsame70.rswdt", 0x10);
    memory_region_add_subregion(system_memory, ATSAME70_RSWDT_BASE, &s->rswdt_iomem);
    s->rswdt_irq = qdev_get_gpio_in(armv7m, 63);
    s->rswdt_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, sam_rswdt_timeout, s);
    s->rtt_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, sam_rtt_tick, s);

    /* 8. PIOA..PIOE Peripherals (0x400E0E00..0x400E1600) -> IRQs 10, 11, 12, 16, 17 */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->pioa), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->pioa), 0, ATSAME70_PIOA_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->pioa), 0, qdev_get_gpio_in(armv7m, 10));

    if (!sysbus_realize(SYS_BUS_DEVICE(&s->piob), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->piob), 0, ATSAME70_PIOB_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->piob), 0, qdev_get_gpio_in(armv7m, 11));

    if (!sysbus_realize(SYS_BUS_DEVICE(&s->pioc), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->pioc), 0, ATSAME70_PIOC_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->pioc), 0, qdev_get_gpio_in(armv7m, 12));

    if (!sysbus_realize(SYS_BUS_DEVICE(&s->piod), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->piod), 0, ATSAME70_PIOD_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->piod), 0, qdev_get_gpio_in(armv7m, 16));

    if (!sysbus_realize(SYS_BUS_DEVICE(&s->pioe), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->pioe), 0, ATSAME70_PIOE_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->pioe), 0, qdev_get_gpio_in(armv7m, 17));

    /* 9. UART0..4 & USART0..2 Peripherals */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->uart0), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->uart0), 0, ATSAME70_UART0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->uart0), 0, qdev_get_gpio_in(armv7m, 7));

    if (!sysbus_realize(SYS_BUS_DEVICE(&s->uart1), errp)) return;
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->uart1), 0, ATSAME70_UART1_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->uart1), 0, qdev_get_gpio_in(armv7m, 8));

    if (!sysbus_realize(SYS_BUS_DEVICE(&s->uart2), errp)) return;
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->uart2), 0, ATSAME70_UART2_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->uart2), 0, qdev_get_gpio_in(armv7m, 44));

    if (!sysbus_realize(SYS_BUS_DEVICE(&s->uart3), errp)) return;
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->uart3), 0, ATSAME70_UART3_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->uart3), 0, qdev_get_gpio_in(armv7m, 45));

    if (!sysbus_realize(SYS_BUS_DEVICE(&s->uart4), errp)) return;
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->uart4), 0, ATSAME70_UART4_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->uart4), 0, qdev_get_gpio_in(armv7m, 46));

    qdev_prop_set_bit(DEVICE(&s->usart0), "is-usart", true);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->usart0), errp)) return;
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->usart0), 0, ATSAME70_USART0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->usart0), 0, qdev_get_gpio_in(armv7m, 13));

    qdev_prop_set_bit(DEVICE(&s->usart1), "is-usart", true);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->usart1), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->usart1), 0, ATSAME70_USART1_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->usart1), 0,
                       qdev_get_gpio_in(armv7m, 14));

    qdev_prop_set_bit(DEVICE(&s->usart2), "is-usart", true);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->usart2), errp)) return;
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->usart2), 0, ATSAME70_USART2_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->usart2), 0, qdev_get_gpio_in(armv7m, 15));

    /* 11. PWM0 & PWM1 Peripherals */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->pwm0), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->pwm0), 0, ATSAME70_PWM0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->pwm0), 0,
                       qdev_get_gpio_in(armv7m, 31));

    if (!sysbus_realize(SYS_BUS_DEVICE(&s->pwm1), errp)) return;
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->pwm1), 0, ATSAME70_PWM1_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->pwm1), 0, qdev_get_gpio_in(armv7m, 60));

    /* 12. AFEC0 & AFEC1 Peripherals */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->afec0), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->afec0), 0, ATSAME70_AFEC0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->afec0), 0,
                       qdev_get_gpio_in(armv7m, 29));

    if (!sysbus_realize(SYS_BUS_DEVICE(&s->afec1), errp)) return;
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->afec1), 0, ATSAME70_AFEC1_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->afec1), 0, qdev_get_gpio_in(armv7m, 40));

    /* 13. XDMAC Peripheral (0x40078000) -> IRQ 58 (Silicon Official ID_XDMAC) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->xdmac), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->xdmac), 0, ATSAME70_XDMAC_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->xdmac), 0,
                       qdev_get_gpio_in(armv7m, 58));

    /* Connect AFEC0 DMA Request (line 0) to XDMAC Peripheral Request line 35 */
    qdev_connect_gpio_out_named(DEVICE(&s->afec0), "dma-req", 0,
                                qdev_get_gpio_in_named(DEVICE(&s->xdmac), "request", 35));
    qdev_connect_gpio_out_named(DEVICE(&s->afec1), "dma-req", 0,
                                qdev_get_gpio_in_named(DEVICE(&s->xdmac), "request", 36));

    /* 14. GMAC Peripheral (Cadence GEM @ 0x40050000) -> IRQ 39 (Queue 0), IRQ 66 (Queue 1 per DS60001527D §14.1) */
    object_property_set_link(OBJECT(&s->gmac), "dma",
                             OBJECT(system_memory), &error_fatal);
    qdev_prop_set_uint8(DEVICE(&s->gmac), "num-priority-queues", 2);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->gmac), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->gmac), 0, ATSAME70_GMAC_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->gmac), 0,
                       qdev_get_gpio_in(armv7m, 39));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->gmac), 1,
                       qdev_get_gpio_in(armv7m, 66));

    /* 15. MCAN0 Peripheral (Bosch M_CAN @ 0x40030000) -> IRQ 35 (Line 0), IRQ 36 (Line 1) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->mcan0), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->mcan0), 0, ATSAME70_MCAN0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->mcan0), 0,
                       qdev_get_gpio_in(armv7m, 35));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->mcan0), 1,
                       qdev_get_gpio_in(armv7m, 36));

    /* 16. MCAN1 Peripheral (Bosch M_CAN @ 0x40034000) -> IRQ 37 (Line 0), IRQ 38 (Line 1) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->mcan1), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->mcan1), 0, ATSAME70_MCAN1_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->mcan1), 0,
                       qdev_get_gpio_in(armv7m, 37));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->mcan1), 1,
                       qdev_get_gpio_in(armv7m, 38));

    /* 16b. USBHS Peripheral (0x40038000) -> IRQ 34 */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->usbhs), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->usbhs), 0, ATSAME70_USBHS_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->usbhs), 0,
                       qdev_get_gpio_in(armv7m, ATSAME70_USBHS_IRQ));

    /* 17. TRNG Peripheral (0x40070000) -> IRQ 57 */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->trng), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->trng), 0, ATSAME70_TRNG_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->trng), 0,
                       qdev_get_gpio_in(armv7m, 57));

    /* 18. AES Peripheral (0x4006C000) -> IRQ 56 */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->aes), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->aes), 0, ATSAME70_AES_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->aes), 0,
                       qdev_get_gpio_in(armv7m, 56));

    /* 19. ICM Peripheral (0x40048000) -> IRQ 32 */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->icm), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->icm), 0, ATSAME70_ICM_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->icm), 0,
                       qdev_get_gpio_in(armv7m, 32));

    /* 20. EEFC Flash Controller (0x400E0C00) -> IRQ 6 (per ATSAME70Q21.svd) */
    memory_region_init_io(&s->eefc_iomem, OBJECT(dev), &sam_eefc_ops, s,
                          "atsame70.eefc", 0x200);
    memory_region_add_subregion(system_memory, ATSAME70_EEFC_BASE, &s->eefc_iomem);
    s->eefc_irq = qdev_get_gpio_in(armv7m, 6);

    /* 21. Cache & DMA Visibility Controller (0x40074000) & Coherent SRAM (0x20038000) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->cache), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->cache), 0, ATSAME70_CACHE_BASE);
    memory_region_add_subregion_overlap(system_memory, ATSAME70_COHERENT_SRAM_BASE,
                                        sysbus_mmio_get_region(SYS_BUS_DEVICE(&s->cache), 1), 1);

    /* 22. QSPI Controller (0x4007C000, AHB XIP 0x80000000, IRQ 43) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->qspi), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->qspi), 0, ATSAME70_QSPI_BASE);
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->qspi), 1, ATSAME70_QSPI_XIP_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->qspi), 0,
                       qdev_get_gpio_in(armv7m, ATSAME70_QSPI_IRQ));

    /* 23. DACC Peripheral (0x40040000, IRQ 30, DMA Request 30) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->dacc), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->dacc), 0, ATSAME70_DACC_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->dacc), 0,
                       qdev_get_gpio_in(armv7m, ATSAME70_DACC_IRQ));
    qdev_connect_gpio_out_named(DEVICE(&s->dacc), "dma-req", 0,
                                qdev_get_gpio_in_named(DEVICE(&s->xdmac), "request", 30));

    /* 24. RSTC Reset Controller (0x400E1800, size 0x10, IRQ 1) */
    memory_region_init_io(&s->rstc_iomem, OBJECT(dev), &sam_rstc_ops, s,
                          "atsame70.rstc", 0x10);
    memory_region_add_subregion(system_memory, ATSAME70_RSTC_BASE, &s->rstc_iomem);
    s->rstc_irq = qdev_get_gpio_in(armv7m, 1);

    /* 24a. SUPC Supply Controller (0x400E1810, size 0x20, IRQ 0) */
    memory_region_init_io(&s->supc_iomem, OBJECT(dev), &sam_supc_ops, s,
                          "atsame70.supc", 0x20);
    memory_region_add_subregion(system_memory, ATSAME70_SUPC_BASE, &s->supc_iomem);
    s->supc_irq = qdev_get_gpio_in(armv7m, 0);

    /* 24b. CHIPID (0x400E0940, size 0x20) - priority 1 to override UART0 window */
    memory_region_init_io(&s->chipid_iomem, OBJECT(dev), &sam_chipid_ops, s,
                          "atsame70.chipid", 0x20);
    memory_region_add_subregion_overlap(system_memory, 0x400E0940, &s->chipid_iomem, 1);

    /* 24c. UTMI (0x400E0400, size 0x40) */
    memory_region_init_io(&s->utmi_iomem, OBJECT(dev), &sam_utmi_ops, s,
                          "atsame70.utmi", 0x40);
    memory_region_add_subregion(system_memory, ATSAME70_UTMI_BASE, &s->utmi_iomem);

    /* 24d. GPBR (0x400E1890, size 0x50) */
    memory_region_init_io(&s->gpbr_iomem, OBJECT(dev), &sam_gpbr_ops, s,
                          "atsame70.gpbr", 0x50);
    memory_region_add_subregion(system_memory, ATSAME70_GPBR_BASE, &s->gpbr_iomem);

    /* 25. RTT Real-Time Timer (0x400E1830, size 0x20, IRQ 3) */
    memory_region_init_io(&s->rtt_iomem, OBJECT(dev), &sam_rtt_ops, s,
                          "atsame70.rtt", 0x20);
    memory_region_add_subregion(system_memory, ATSAME70_RTT_BASE, &s->rtt_iomem);
    s->rtt_irq = qdev_get_gpio_in(armv7m, 3);

    /* 26. RTC Real-Time Clock (0x400E1860, size 0x30, IRQ 2) */
    memory_region_init_io(&s->rtc_iomem, OBJECT(dev), &sam_rtc_ops, s,
                          "atsame70.rtc", 0x30);
    memory_region_add_subregion(system_memory, ATSAME70_RTC_BASE, &s->rtc_iomem);
    s->rtc_irq = qdev_get_gpio_in(armv7m, ATSAME70_RTC_IRQ);

    /* 27. MATRIX AHB Bus Matrix (0x40088000) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->matrix), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->matrix), 0, ATSAME70_MATRIX_BASE);

    /* 28. HSMCI Peripheral (0x40000000, IRQ 18) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->hsmci), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->hsmci), 0, ATSAME70_HSMCI_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->hsmci), 0,
                       qdev_get_gpio_in(armv7m, ATSAME70_HSMCI_IRQ));

    /* 29. SPI0 & SPI1 Peripherals */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->spi0), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->spi0), 0, ATSAME70_SPI0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->spi0), 0,
                       qdev_get_gpio_in(armv7m, ATSAME70_SPI0_IRQ));

    if (!sysbus_realize(SYS_BUS_DEVICE(&s->spi1), errp)) return;
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->spi1), 0, ATSAME70_SPI1_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->spi1), 0,
                       qdev_get_gpio_in(armv7m, ATSAME70_SPI1_IRQ));

    /* 29b. ACC Analog Comparator Controller (0x40044000, IRQ 33) */
    memory_region_init_io(&s->acc_iomem, OBJECT(dev), &sam_acc_ops, s,
                          "atsame70.acc", 0x100);
    memory_region_add_subregion(system_memory, ATSAME70_ACC_BASE, &s->acc_iomem);
    s->acc_irq = qdev_get_gpio_in(armv7m, ATSAME70_ACC_IRQ);

    /* 30. TWIHS0..2 Peripherals */
    s->twihs[0].has_fxos8700 = true;
    memory_region_init_io(&s->twihs0_iomem, OBJECT(dev), &sam_twihs_ops, &s->twihs[0],
                          "atsame70.twihs0", 0x128);
    memory_region_add_subregion(system_memory, ATSAME70_TWIHS0_BASE, &s->twihs0_iomem);
    s->twihs[0].irq = qdev_get_gpio_in(armv7m, ATSAME70_TWIHS0_IRQ);

    memory_region_init_io(&s->twihs1_iomem, OBJECT(dev), &sam_twihs_ops,
                          &s->twihs[1], "atsame70.twihs1", 0x128);
    memory_region_add_subregion(system_memory, ATSAME70_TWIHS1_BASE, &s->twihs1_iomem);
    s->twihs[1].irq = qdev_get_gpio_in(armv7m, ATSAME70_TWIHS1_IRQ);

    memory_region_init_io(&s->twihs2_iomem, OBJECT(dev), &sam_twihs_ops,
                          &s->twihs[2], "atsame70.twihs2", 0x128);
    memory_region_add_subregion(system_memory, ATSAME70_TWIHS2_BASE, &s->twihs2_iomem);
    s->twihs[2].irq = qdev_get_gpio_in(armv7m, ATSAME70_TWIHS2_IRQ);

    /* 31. TC0..3 Peripherals */
    static const struct { const char *name; hwaddr base; int irqs[3]; } tc_cfg[4] = {
        { "atsame70.tc0", ATSAME70_TC0_BASE, { ATSAME70_TC0_CH0_IRQ, ATSAME70_TC0_CH1_IRQ, ATSAME70_TC0_CH2_IRQ } },
        { "atsame70.tc1", ATSAME70_TC1_BASE, { ATSAME70_TC1_CH0_IRQ, ATSAME70_TC1_CH1_IRQ, ATSAME70_TC1_CH2_IRQ } },
        { "atsame70.tc2", ATSAME70_TC2_BASE, { ATSAME70_TC2_CH0_IRQ, ATSAME70_TC2_CH1_IRQ, ATSAME70_TC2_CH2_IRQ } },
        { "atsame70.tc3", ATSAME70_TC3_BASE, { ATSAME70_TC3_CH0_IRQ, ATSAME70_TC3_CH1_IRQ, ATSAME70_TC3_CH2_IRQ } },
    };
    MemoryRegion *tc_iomems[4] = { &s->tc0_iomem, &s->tc1_iomem, &s->tc2_iomem, &s->tc3_iomem };
    for (int i = 0; i < 4; i++) {
        memory_region_init_io(tc_iomems[i], OBJECT(dev), &sam_tc_ops, &s->tc[i],
                              tc_cfg[i].name, 0x100);
        memory_region_add_subregion(system_memory, tc_cfg[i].base, tc_iomems[i]);
        for (int ch = 0; ch < 3; ch++) {
            s->tc[i].irq[ch] = qdev_get_gpio_in(armv7m, tc_cfg[i].irqs[ch]);
            s->tc[i].chan_ctx[ch].tc = &s->tc[i];
            s->tc[i].chan_ctx[ch].ch = ch;
            s->tc[i].timer[ch] = timer_new_ns(QEMU_CLOCK_VIRTUAL, sam_tc_tick,
                                              &s->tc[i].chan_ctx[ch]);
        }
    }

    /* 32. Remaining DS60001527D Table 14-1 Blocks (SMC, SSC, ISI, SDRAMC, I2SC0..1) */
    static const struct { const char *name; hwaddr base; uint32_t key; uint8_t kind; uint32_t ver; } extra_blocks[6] = {
        { "atsame70.smc",    ATSAME70_SMC_BASE,    0x534D4300U, SAM_BLK_SMC,    0x00000102U },
        { "atsame70.ssc",    ATSAME70_SSC_BASE,    0x53534300U, SAM_BLK_SSC,    0x00000412U },
        { "atsame70.isi",    ATSAME70_ISI_BASE,    0x49534900U, SAM_BLK_ISI,    0x00000105U },
        { "atsame70.sdramc", ATSAME70_SDRAMC_BASE, 0x53445200U, SAM_BLK_SDRAMC, 0x00000101U },
        { "atsame70.i2sc0",  ATSAME70_I2SC0_BASE,  0x49325300U, SAM_BLK_I2SC,   0x00000104U },
        { "atsame70.i2sc1",  ATSAME70_I2SC1_BASE,  0x49325300U, SAM_BLK_I2SC,   0x00000104U },
    };
    MemoryRegion *extra_mrs[6] = {
        &s->smc_iomem, &s->ssc_iomem, &s->isi_iomem,
        &s->sdramc_iomem, &s->i2sc0_iomem, &s->i2sc1_iomem
    };
    for (int i = 0; i < 6; i++) {
        s->sys_blocks[i].kind = extra_blocks[i].kind;
        s->sys_blocks[i].wpkey = extra_blocks[i].key;
        s->sys_blocks[i].version = extra_blocks[i].ver;
        memory_region_init_io(extra_mrs[i], OBJECT(dev), &sam_wpmr_block_ops,
                              &s->sys_blocks[i], extra_blocks[i].name, 0x100);
        memory_region_add_subregion(system_memory, extra_blocks[i].base, extra_mrs[i]);
    }
    memory_region_init_io(&s->dwt_iomem, OBJECT(dev), &sam_dwt_ops, s,
                          "atsame70.dwt", 0x1000);
    memory_region_add_subregion_overlap(&s->armv7m.container, 0xE0001000, &s->dwt_iomem, 2);
}

static void atsame70_soc_reset(DeviceState *dev)
{
    ATSAME70SoCState *s = ATSAME70_SOC(dev);
    s->pmc_scsr = 0x01;     /* Processor clock enabled */
    s->pmc_pcsr0 = 0;
    s->pmc_pcsr1 = 0;
    s->pmc_ckgr_mor = 0x08; /* MOSCRCEN = 1 */
    s->pmc_ckgr_pllar = 0x3F00;
    s->pmc_mckr = 0x01;     /* Main clock selected */
    s->pmc_usb = 0;
    memset(s->pmc_pck, 0, sizeof(s->pmc_pck));
    s->pmc_fsmr = 0;
    s->pmc_fspr = 0;
    s->pmc_sr = 0x00030008; /* MOSCRCS | MOSCSELS | MCKRDY per DS60001527D §31.20.17 */
    s->pmc_imr = 0;
    s->pmc_ocr = 0x00404040U;
    s->pmc_wpmr = 0;        /* Write protection disabled */
    s->pmc_wpsr = 0;
    s->pmc_pcr = 0;
    memset(s->pmc_pcr_pid, 0, sizeof(s->pmc_pcr_pid));
    s->wdt_mr = 0x3FFF2FFF; /* Default reset value with WDDIS=0 */
    s->wdt_sr = 0;
    s->wdt_mr_written = false;
    s->rswdt_mr = 0x3FFFAFFFU; /* DS60001527D §25.5.2: WDDIS=1 at reset */
    s->rswdt_sr = 0;
    s->rswdt_mr_written = false;
    sam_wdt_rearm(s);
    sam_rswdt_rearm(s);
    s->gpnvm = 0x02;        /* GPNVM1 = 1 (Boot from Flash) */
    s->rstc_sr = (3U << 8) | (1U << 16); /* RSTTYP = 3, NRSTL = 1 */
    s->rstc_mr = 0x01;
    s->supc_smmr = 0;
    s->supc_mr = 0x00005A00U;
    s->supc_wumr = 0;
    s->supc_wuir = 0;
    s->supc_sr = 0;
    s->eefc_fmr = 0x04000000; /* SVD reset value (CLOE=1) */
    s->eefc_fsr = 0x01;     /* FRDY = 1, error flags = 0 */
    s->eefc_wpmr = 0;
    s->eefc_wpsr = 0;
    memset(s->eefc_lock_bits, 0, sizeof(s->eefc_lock_bits));
    memset(s->eefc_frr_buf, 0, sizeof(s->eefc_frr_buf));
    s->eefc_frr_buf[0] = s->gpnvm;
    s->eefc_frr_idx = 0;
    s->eefc_frr_len = 1;
    for (int i = 0; i < 3; i++) {
        bool has_sensor = s->twihs[i].has_fxos8700;
        qemu_irq irq = s->twihs[i].irq;
        memset(&s->twihs[i], 0, sizeof(s->twihs[i]));
        s->twihs[i].has_fxos8700 = has_sensor;
        s->twihs[i].irq = irq;
        s->twihs[i].sr = 0x03000009U; /* SDA=1, SCL=1, SVREAD=1, TXCOMP=1 per DS60001527D §43.7 */
        qemu_set_irq(s->twihs[i].irq, 0);
    }
    for (int i = 0; i < 4; i++) {
        qemu_irq irqs[3] = { s->tc[i].irq[0], s->tc[i].irq[1], s->tc[i].irq[2] };
        QEMUTimer *timers[3] = { s->tc[i].timer[0], s->tc[i].timer[1], s->tc[i].timer[2] };
        SamTcChanCtx ctxs[3] = { s->tc[i].chan_ctx[0], s->tc[i].chan_ctx[1], s->tc[i].chan_ctx[2] };
        memset(&s->tc[i], 0, sizeof(s->tc[i]));
        for (int ch = 0; ch < 3; ch++) {
            s->tc[i].irq[ch] = irqs[ch];
            s->tc[i].timer[ch] = timers[ch];
            s->tc[i].chan_ctx[ch] = ctxs[ch];
            if (s->tc[i].timer[ch]) {
                timer_del(s->tc[i].timer[ch]);
            }
            qemu_set_irq(s->tc[i].irq[ch], 0);
        }
    }
    s->rtt_mr = 0x00008000; /* Default RTPRES = 0x8000 */
    s->rtt_ar = 0xFFFFFFFF;
    s->rtt_vr = 0x00000000;
    s->rtt_sr = 0x00000000;
    sam_rtt_rearm(s);
    s->rtc_cr = 0x00000000;
    s->rtc_mr = 0x00000000;
    s->rtc_timr = 0x00000000;
    s->rtc_calr = 0x01E11320; /* Rev B reset value per DS60001527D §28.6.4 */
    s->rtc_timalr = 0x00000000;
    s->rtc_calalr = 0x01010000;
    s->rtc_sr = 0x00000000;
    s->rtc_imr = 0x00000000;
    s->rtc_ver = 0x00000000;
    s->rtc_wpmr = 0x00000000;
    s->utmi_ohciicr = 0x00000000;
    s->utmi_cktrim = 0x00010000U; /* DS60001527D §20.3.2 reset */
    memset(s->gpbr, 0, sizeof(s->gpbr));
    s->acc_mr = 0;
    s->acc_imr = 0;
    s->acc_isr = 0;
    s->dwt_ctrl = 0x40000000U;
    s->dwt_cyccnt_offset = 0;
    s->dwt_last_cyc = 0;
    s->dwt_base_ns = 0;
    s->acc_acr = 0;
    s->acc_wpmr = 0;
    s->acc_wpsr = 0;
    for (int i = 0; i < 6; i++) {
        s->sys_blocks[i].wpmr = 0;
        s->sys_blocks[i].wpsr = 0;
        memset(s->sys_blocks[i].regs, 0, sizeof(s->sys_blocks[i].regs));
    }
    qemu_set_irq(s->pmc_irq, 0);
    qemu_set_irq(s->eefc_irq, 0);
    qemu_set_irq(s->acc_irq, 0);
    qemu_set_irq(s->wdt_irq, 0);
    qemu_set_irq(s->rswdt_irq, 0);
    qemu_set_irq(s->rtt_irq, 0);
    qemu_set_irq(s->rtc_irq, 0);
    qemu_set_irq(s->rstc_irq, 0);
    qemu_set_irq(s->supc_irq, 0);
}

static void atsame70_soc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->realize = atsame70_soc_realize;
    device_class_set_legacy_reset(dc, atsame70_soc_reset);
}

static const TypeInfo atsame70_soc_info = {
    .name          = TYPE_ATSAME70_SOC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(ATSAME70SoCState),
    .instance_init = atsame70_soc_init,
    .class_init    = atsame70_soc_class_init,
};

static void atsame70_soc_register_types(void)
{
    type_register_static(&atsame70_soc_info);
}

type_init(atsame70_soc_register_types)
