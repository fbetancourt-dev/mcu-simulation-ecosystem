/*
 * NXP Kinetis K64 / K65 / K66 SoC Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "system/address-spaces.h"
#include "hw/arm/kinetis_k6x.h"
#include "hw/arm/boot.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/qdev-clock.h"
#include "hw/core/sysbus.h"
#include "migration/vmstate.h"
#include "system/system.h"
#include "qemu/log.h"

/* SIM Register Offsets from 0x40047000 */
#define SIM_SOPT1_OFF    0x0000
#define SIM_SOPT2_OFF    0x1004
#define SIM_SDID_OFF     0x1024
#define SIM_SCGC4_OFF    0x1034
#define SIM_SCGC5_OFF    0x1038
#define SIM_SCGC6_OFF    0x103C
#define SIM_CLKDIV1_OFF  0x1044
#define SIM_FCFG1_OFF    0x104C
#define SIM_FCFG2_OFF    0x1050

static uint64_t kinetis_sim_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisK6xSoCState *s = opaque;

    switch (offset) {
    case SIM_SOPT1_OFF:
        return s->sim_sopt1;
    case SIM_SOPT2_OFF:
        return s->sim_sopt2;
    case SIM_SDID_OFF:
        return s->sim_sdid;
    case SIM_SCGC4_OFF:
        return s->sim_scgc4;
    case SIM_SCGC5_OFF:
        return s->sim_scgc5;
    case SIM_SCGC6_OFF:
        return s->sim_scgc6;
    case SIM_CLKDIV1_OFF:
        return s->sim_clkdiv1;
    case SIM_FCFG1_OFF:
        return 0x0F000000; /* 1MB Program Flash, NVMSIZE */
    case SIM_FCFG2_OFF:
        return (s->ftfe.swap_mode == FTFE_SWAP_MODE_COMPLETE ? (1U << 23) : 0) | 0x007F007F;
    default:
        return 0;
    }
}

static void kinetis_sim_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisK6xSoCState *s = opaque;
    uint32_t val32 = value;

    switch (offset) {
    case SIM_SOPT1_OFF:
        s->sim_sopt1 = val32;
        break;
    case SIM_SOPT2_OFF:
        s->sim_sopt2 = val32;
        break;
    case SIM_SCGC4_OFF:
        s->sim_scgc4 = val32;
        break;
    case SIM_SCGC5_OFF:
        s->sim_scgc5 = val32;
        break;
    case SIM_SCGC6_OFF:
        s->sim_scgc6 = val32;
        /* Bit 9: RNGA Clock Gate (1 = Clock enabled, 0 = Clock disabled/gated) */
        s->rnga.clock_gated = !(val32 & (1U << 9));
        break;
    case SIM_CLKDIV1_OFF:
        s->sim_clkdiv1 = val32;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_sim_ops = {
    .read = kinetis_sim_read,
    .write = kinetis_sim_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

/* WDOG Register Offsets from 0x40052000 */
#define WDOG_STCTRLH_OFF 0x00
#define WDOG_STCTRLL_OFF 0x02
#define WDOG_TOVALH_OFF  0x04
#define WDOG_TOVALL_OFF  0x06
#define WDOG_WINH_OFF    0x08
#define WDOG_WINL_OFF    0x0A
#define WDOG_REFRESH_OFF 0x0C
#define WDOG_UNLOCK_OFF  0x0E

static uint64_t kinetis_wdog_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisK6xSoCState *s = opaque;

    switch (offset) {
    case WDOG_STCTRLH_OFF:
        return s->wdog_stctrlh;
    case WDOG_TOVALH_OFF:
        return s->wdog_tovalh;
    case WDOG_TOVALL_OFF:
        return s->wdog_tovall;
    case WDOG_UNLOCK_OFF:
        return s->wdog_unlock_seq;
    case WDOG_REFRESH_OFF:
        return s->wdog_refresh_seq;
    default:
        return 0;
    }
}

static void kinetis_wdog_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisK6xSoCState *s = opaque;
    uint16_t val16 = value & 0xFFFF;

    switch (offset) {
    case WDOG_UNLOCK_OFF:
        if (val16 == 0xC520) {
            s->wdog_unlock_seq = 0xC520;
        } else if (val16 == 0xD928 && s->wdog_unlock_seq == 0xC520) {
            s->wdog_unlocked = true;
            s->wdog_unlock_seq = 0;
        } else {
            s->wdog_unlock_seq = 0;
            s->wdog_unlocked = false;
        }
        break;
    case WDOG_REFRESH_OFF:
        if (val16 == 0xA602) {
            s->wdog_refresh_seq = 0xA602;
        } else if (val16 == 0xB480 && s->wdog_refresh_seq == 0xA602) {
            s->wdog_refresh_seq = 0;
        } else {
            s->wdog_refresh_seq = 0;
        }
        break;
    case WDOG_STCTRLH_OFF:
        if (s->wdog_unlocked) {
            s->wdog_stctrlh = val16;
            s->wdog_unlocked = false;
        }
        break;
    case WDOG_TOVALH_OFF:
        if (s->wdog_unlocked) {
            s->wdog_tovalh = val16;
        }
        break;
    case WDOG_TOVALL_OFF:
        if (s->wdog_unlocked) {
            s->wdog_tovall = val16;
            s->wdog_unlocked = false;
        }
        break;
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_wdog_ops = {
    .read = kinetis_wdog_read,
    .write = kinetis_wdog_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

/* MCG Register Offsets from 0x40064000 */
#define MCG_C1_OFF 0x00
#define MCG_C2_OFF 0x01
#define MCG_S_OFF  0x06

static uint64_t kinetis_mcg_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisK6xSoCState *s = opaque;

    switch (offset) {
    case MCG_C1_OFF:
        return s->mcg_c1;
    case MCG_C2_OFF:
        return s->mcg_c2;
    case MCG_S_OFF:
        /* Return FEI mode and oscillator ready / lock */
        return s->mcg_s | 0x40; /* Bit 6: LOCK0 */
    default:
        return 0;
    }
}

static void kinetis_mcg_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisK6xSoCState *s = opaque;
    uint8_t val8 = value & 0xFF;

    switch (offset) {
    case MCG_C1_OFF:
        s->mcg_c1 = val8;
        break;
    case MCG_C2_OFF:
        s->mcg_c2 = val8;
        break;
    case MCG_S_OFF:
        /* Read-only / status */
        break;
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_mcg_ops = {
    .read = kinetis_mcg_read,
    .write = kinetis_mcg_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

/* RCM (Reset Control Module) registers: RCM_SRS0 (0x00), RCM_SRS1 (0x01) */
#define RCM_SRS0_OFF 0x00
#define RCM_SRS1_OFF 0x01

static uint64_t kinetis_rcm_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisK6xSoCState *s = opaque;
    switch (offset) {
    case RCM_SRS0_OFF:
        return s->rcm_srs0; /* 0x80: POR, 0x20: WDOG */
    case RCM_SRS1_OFF:
        return s->rcm_srs1; /* 0x04: SW (SYSRESETREQ) */
    default:
        return 0;
    }
}

static void kinetis_rcm_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    /* SRS0 and SRS1 are read-only hardware status registers */
}

static const MemoryRegionOps kinetis_rcm_ops = {
    .read = kinetis_rcm_read,
    .write = kinetis_rcm_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

/* Kinetis RTC Registers (0x4003D000) */
#define RTC_TSR_OFF 0x00
#define RTC_TPR_OFF 0x04
#define RTC_TAR_OFF 0x08
#define RTC_TCR_OFF 0x0C
#define RTC_CR_OFF  0x10
#define RTC_SR_OFF  0x14
#define RTC_LR_OFF  0x18
#define RTC_IER_OFF 0x1C

static uint64_t kinetis_rtc_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisK6xSoCState *s = opaque;

    switch (offset) {
    case RTC_TSR_OFF:
        /* While TIF=1, TSR reads as 0 per Reference Manual §44.4.1 */
        if (s->rtc_sr & 0x01) {
            return 0;
        }
        return s->rtc_tsr;
    case RTC_TPR_OFF:
        if (s->rtc_sr & 0x01) {
            return 0;
        }
        return s->rtc_tpr;
    case RTC_TAR_OFF:
        return s->rtc_tar;
    case RTC_TCR_OFF:
        return s->rtc_tcr;
    case RTC_CR_OFF:
        return s->rtc_cr;
    case RTC_SR_OFF:
        return s->rtc_sr;
    case RTC_LR_OFF:
        return s->rtc_lr;
    case RTC_IER_OFF:
        return s->rtc_ier;
    default:
        return 0;
    }
}

static void kinetis_rtc_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisK6xSoCState *s = opaque;
    uint32_t val = (uint32_t)value;

    switch (offset) {
    case RTC_TSR_OFF:
        /*
         * Reference Manual §44.4.1 / §44.4.6:
         * Writing to TSR while TCE=0 programs the second counter and
         * automatically clears TIF (Time Invalid Flag) in RTC_SR.
         */
        if (!(s->rtc_sr & (1U << 4))) { /* TCE == 0 */
            s->rtc_tsr = val;
            s->rtc_sr &= ~0x01; /* Clear TIF */
        }
        break;
    case RTC_TPR_OFF:
        if (!(s->rtc_sr & (1U << 4))) {
            s->rtc_tpr = val;
        }
        break;
    case RTC_TAR_OFF:
        if (s->rtc_lr & (1U << 5)) { /* CRL unlocked */
            s->rtc_tar = val;
        }
        break;
    case RTC_TCR_OFF:
        if (s->rtc_lr & (1U << 6)) { /* TCL unlocked */
            s->rtc_tcr = val;
        }
        break;
    case RTC_CR_OFF:
        if (s->rtc_lr & (1U << 5)) {
            if (val & 0x01) { /* SWR: Software Reset */
                s->rtc_cr = 0;
                s->rtc_sr = 0x01; /* TIF reasserted, TCE=0 */
                s->rtc_tsr = 0;
                s->rtc_tpr = 0;
            } else {
                s->rtc_cr = val;
            }
        }
        break;
    case RTC_SR_OFF:
        /*
         * Reference Manual §44.4.6:
         * TIF (bit 0) is read-only in SR; writes to bit 0 are ignored.
         * TCE (bit 4) can only be set if TIF=0 and SRL (bit 4 of LR) is 1.
         */
        if (s->rtc_lr & (1U << 4)) { /* SRL unlocked */
            bool want_tce = (val & (1U << 4)) != 0;
            if (want_tce && !(s->rtc_sr & 0x01)) {
                s->rtc_sr |= (1U << 4); /* Set TCE */
            } else if (!want_tce) {
                s->rtc_sr &= ~(1U << 4); /* Clear TCE */
            }
        }
        break;
    case RTC_LR_OFF:
        /* Lock bits can only be cleared (write 0 locks), writes of 1 are ignored once locked */
        if (s->rtc_lr & (1U << 3)) { /* LRL unlocked */
            s->rtc_lr &= (val & 0xFF);
        }
        break;
    case RTC_IER_OFF:
        s->rtc_ier = val;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_rtc_ops = {
    .read = kinetis_rtc_read,
    .write = kinetis_rtc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

/* LLWU (Low-Leakage Wakeup Unit) Registers from 0x4007C000 (Ref Manual §17) */
#define LLWU_PE1_OFF   0x00
#define LLWU_PE2_OFF   0x01
#define LLWU_PE3_OFF   0x02
#define LLWU_PE4_OFF   0x03
#define LLWU_ME_OFF    0x04
#define LLWU_F1_OFF    0x05
#define LLWU_F2_OFF    0x06
#define LLWU_F3_OFF    0x07
#define LLWU_FILT1_OFF 0x08
#define LLWU_FILT2_OFF 0x09

static uint64_t kinetis_llwu_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisK6xSoCState *s = opaque;
    switch (offset) {
    case LLWU_PE1_OFF:   return s->llwu_pe1;
    case LLWU_PE2_OFF:   return s->llwu_pe2;
    case LLWU_PE3_OFF:   return s->llwu_pe3;
    case LLWU_PE4_OFF:   return s->llwu_pe4;
    case LLWU_ME_OFF:    return s->llwu_me;
    case LLWU_F1_OFF:    return s->llwu_f1;
    case LLWU_F2_OFF:    return s->llwu_f2;
    case LLWU_F3_OFF:    return s->llwu_f3;
    case LLWU_FILT1_OFF: return s->llwu_filt1;
    case LLWU_FILT2_OFF: return s->llwu_filt2;
    default:             return 0;
    }
}

static void kinetis_llwu_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisK6xSoCState *s = opaque;
    uint8_t val8 = value & 0xFF;

    switch (offset) {
    case LLWU_PE1_OFF:
        s->llwu_pe1 = val8;
        if (val8 & 0x03) {
            s->llwu_f1 |= 0x01; /* Pin 0 external wakeup latched */
        }
        if (val8 & 0x0C) {
            s->llwu_f1 |= 0x02; /* Pin 1 external wakeup latched */
        }
        break;
    case LLWU_PE2_OFF:
        s->llwu_pe2 = val8;
        break;
    case LLWU_PE3_OFF:
        s->llwu_pe3 = val8;
        break;
    case LLWU_PE4_OFF:
        s->llwu_pe4 = val8;
        break;
    case LLWU_ME_OFF:
        s->llwu_me = val8;
        break;
    case LLWU_F1_OFF:
        /* Silicon Truth: Write-1-to-Clear (W1C). Writing 0 has no effect */
        s->llwu_f1 &= ~val8;
        break;
    case LLWU_F2_OFF:
        /* Silicon Truth: Write-1-to-Clear (W1C). Writing 0 has no effect */
        s->llwu_f2 &= ~val8;
        break;
    case LLWU_F3_OFF:
        /* Read-only module flags per Reference Manual §17.3.8 */
        break;
    case LLWU_FILT1_OFF:
    {
        /* Bits 6:0 configured normally; Bit 7 (FILTF) is W1C */
        uint8_t current_filtf = s->llwu_filt1 & 0x80;
        if (val8 & 0x80) {
            current_filtf = 0; /* Clear flag via W1C */
        } else if ((val8 & 0x60) != 0 && (s->llwu_filt1 & 0x60) == 0) {
            /* Filter arming transition latches filter detect flag */
            current_filtf = 0x80;
        }
        s->llwu_filt1 = (val8 & 0x7F) | current_filtf;
        break;
    }
    case LLWU_FILT2_OFF:
    {
        uint8_t current_filtf = s->llwu_filt2 & 0x80;
        if (val8 & 0x80) {
            current_filtf = 0; /* Clear flag via W1C */
        } else if ((val8 & 0x60) != 0 && (s->llwu_filt2 & 0x60) == 0) {
            current_filtf = 0x80;
        }
        s->llwu_filt2 = (val8 & 0x7F) | current_filtf;
        break;
    }
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_llwu_ops = {
    .read = kinetis_llwu_read,
    .write = kinetis_llwu_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

/* SMC (System Mode Controller) registers from 0x4007E000 */
#define SMC_PMPROT_OFF   0x00
#define SMC_PMCTRL_OFF   0x01
#define SMC_VLLSCTRL_OFF 0x02
#define SMC_PMSTAT_OFF   0x03

static uint64_t kinetis_smc_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisK6xSoCState *s = opaque;
    switch (offset) {
    case SMC_PMPROT_OFF:
        return s->smc_pmprot;
    case SMC_PMCTRL_OFF:
        return s->smc_pmctrl;
    case SMC_VLLSCTRL_OFF:
        return s->smc_vllsctrl;
    case SMC_PMSTAT_OFF:
        return s->smc_pmstat;
    default:
        return 0;
    }
}

static void kinetis_smc_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisK6xSoCState *s = opaque;
    uint8_t val8 = value & 0xFF;

    switch (offset) {
    case SMC_PMPROT_OFF:
        /* Silicon Truth: PMPROT is Write-Once after system reset */
        if (!s->smc_pmprot_written) {
            s->smc_pmprot = val8;
            s->smc_pmprot_written = true;
        }
        break;
    case SMC_PMCTRL_OFF:
    {
        uint8_t runm = (val8 >> 5) & 0x03;
        uint8_t stopm = val8 & 0x07;

        /* Silicon Truth: RUNM=2 (VLPR) requires PMPROT.AVLP (bit 5) to be set */
        if (runm == 2) {
            if (!(s->smc_pmprot & (1U << 5))) {
                qemu_log_mask(LOG_GUEST_ERROR,
                              "Kinetis SMC: Attempted VLPR entry with AVLP=0 in PMPROT; transition rejected\n");
                runm = 0; /* Keep Normal RUN */
            } else {
                s->smc_pmstat = 0x04; /* VLPR active */
            }
        } else if (runm == 0) {
            s->smc_pmstat = 0x01; /* Normal RUN */
        }

        /* Silicon Truth: STOPM=2 (VLPS) requires AVLP; STOPM=4 (VLLS) requires AVLLS */
        if (stopm == 2 && !(s->smc_pmprot & (1U << 5))) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "Kinetis SMC: Attempted VLPS entry with AVLP=0 in PMPROT; transition rejected\n");
            stopm = 0;
        } else if (stopm == 4 && !(s->smc_pmprot & (1U << 1))) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "Kinetis SMC: Attempted VLLS entry with AVLLS=0 in PMPROT; transition rejected\n");
            stopm = 0;
        }

        s->smc_pmctrl = (val8 & ~0x67) | (runm << 5) | stopm;
        break;
    }
    case SMC_VLLSCTRL_OFF:
        s->smc_vllsctrl = val8;
        break;
    case SMC_PMSTAT_OFF:
        /* Read-only status */
        break;
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_smc_ops = {
    .read = kinetis_smc_read,
    .write = kinetis_smc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

/* LPTMR (Low-Power Timer) Registers from 0x40040000 (Ref Manual §42) */
#define LPTMR_CSR_OFF 0x00
#define LPTMR_PSR_OFF 0x04
#define LPTMR_CMR_OFF 0x08
#define LPTMR_CNR_OFF 0x0C

static void kinetis_lptmr_update_irq(KinetisK6xSoCState *s)
{
    bool level = (s->lptmr_csr & (1U << 6)) && (s->lptmr_csr & (1U << 7));
    qemu_set_irq(s->lptmr_irq, level);
}

static uint64_t kinetis_lptmr_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisK6xSoCState *s = opaque;

    switch (offset) {
    case LPTMR_CSR_OFF:
        return s->lptmr_csr;
    case LPTMR_PSR_OFF:
        return s->lptmr_psr;
    case LPTMR_CMR_OFF:
        return s->lptmr_cmr;
    case LPTMR_CNR_OFF:
        /*
         * Reference Manual §42.3.4:
         * When TEN is 0, counter is held at 0.
         */
        if (!(s->lptmr_csr & 0x01)) {
            return 0;
        }
        return s->lptmr_cnr;
    default:
        qemu_log_mask(LOG_GUEST_ERROR,
                      "kinetis_lptmr_read: bad offset 0x%" HWADDR_PRIx "\n", offset);
        return 0;
    }
}

static void kinetis_lptmr_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisK6xSoCState *s = opaque;
    uint32_t val = (uint32_t)value;

    switch (offset) {
    case LPTMR_CSR_OFF: {
        /*
         * Bit 7 (TCF): W1C. Writing 1 clears TCF. Writing 0 has no effect.
         * Bit 0 (TEN): Timer Enable.
         * When TEN is disabled (0), counter logic is reset, prescaler is reset,
         * and TCF is cleared automatically.
         */
        bool now_enabled = (val & 0x01) != 0;

        if (val & (1U << 7)) {
            s->lptmr_csr &= ~(1U << 7); /* W1C */
        }

        if (!now_enabled) {
            /* Disabling LPTMR resets counter and clears TCF */
            s->lptmr_csr &= ~(1U << 7);
            s->lptmr_cnr = 0;
        }

        /* Update control bits (bits 6..0) preserving current TCF state */
        s->lptmr_csr = (s->lptmr_csr & (1U << 7)) | (val & 0x7F);

        kinetis_lptmr_update_irq(s);
        break;
    }
    case LPTMR_PSR_OFF:
        /*
         * Reference Manual §42.3.2:
         * PSR can only be written when the LPTMR is disabled (CSR[TEN]=0).
         * Writes to this register when the LPTMR is enabled are ignored.
         */
        if (!(s->lptmr_csr & 0x01)) {
            s->lptmr_psr = val & 0x7F;
        } else {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "kinetis_lptmr_write: PSR write ignored while TEN=1\n");
        }
        break;
    case LPTMR_CMR_OFF:
        /*
         * Reference Manual §42.3.3:
         * CMR can be written at any time. Lowest 16 bits.
         */
        s->lptmr_cmr = val & 0xFFFF;
        break;
    case LPTMR_CNR_OFF:
        /*
         * Reference Manual §42.3.4:
         * The CNR cannot be initialized; writing to it has no effect on counter.
         */
        qemu_log_mask(LOG_GUEST_ERROR,
                      "kinetis_lptmr_write: CNR is Read-Only, write ignored\n");
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR,
                      "kinetis_lptmr_write: bad offset 0x%" HWADDR_PRIx "\n", offset);
        break;
    }
}

static const MemoryRegionOps kinetis_lptmr_ops = {
    .read = kinetis_lptmr_read,
    .write = kinetis_lptmr_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void kinetis_k6x_soc_init(Object *obj)
{
    KinetisK6xSoCState *s = KINETIS_K6X_SOC(obj);

    object_initialize_child(obj, "armv7m", &s->armv7m, TYPE_ARMV7M);

    object_initialize_child(obj, "porta", &s->porta, TYPE_KINETIS_PORT);
    object_initialize_child(obj, "portb", &s->portb, TYPE_KINETIS_PORT);
    object_initialize_child(obj, "portc", &s->portc, TYPE_KINETIS_PORT);
    object_initialize_child(obj, "portd", &s->portd, TYPE_KINETIS_PORT);
    object_initialize_child(obj, "porte", &s->porte, TYPE_KINETIS_PORT);

    object_initialize_child(obj, "gpioa", &s->gpioa, TYPE_KINETIS_GPIO);
    object_initialize_child(obj, "gpiob", &s->gpiob, TYPE_KINETIS_GPIO);
    object_initialize_child(obj, "gpioc", &s->gpioc, TYPE_KINETIS_GPIO);
    object_initialize_child(obj, "gpiod", &s->gpiod, TYPE_KINETIS_GPIO);
    object_initialize_child(obj, "gpioe", &s->gpioe, TYPE_KINETIS_GPIO);

    object_initialize_child(obj, "uart0", &s->uart0, TYPE_KINETIS_UART);
    object_initialize_child(obj, "ftm0", &s->ftm0, TYPE_KINETIS_FTM);
    object_initialize_child(obj, "spi0", &s->spi0, TYPE_KINETIS_SPI);
    object_initialize_child(obj, "i2c0", &s->i2c0, TYPE_KINETIS_I2C);
    object_initialize_child(obj, "flexcan0", &s->flexcan0, TYPE_KINETIS_FLEXCAN);
    object_initialize_child(obj, "edma", &s->edma, TYPE_KINETIS_EDMA);
    object_initialize_child(obj, "enet", &s->enet, TYPE_IMX_ENET);
    object_initialize_child(obj, "adc0", &s->adc0, TYPE_KINETIS_ADC);
    object_initialize_child(obj, "adc1", &s->adc1, TYPE_KINETIS_ADC);
    object_initialize_child(obj, "pdb0", &s->pdb0, TYPE_KINETIS_PDB);
    object_initialize_child(obj, "rnga", &s->rnga, TYPE_KINETIS_RNGA);
    object_initialize_child(obj, "crc", &s->crc, TYPE_KINETIS_CRC);
    object_initialize_child(obj, "ewm", &s->ewm, TYPE_KINETIS_EWM);
    object_initialize_child(obj, "axbs", &s->axbs, TYPE_KINETIS_AXBS);
    object_initialize_child(obj, "ftfe", &s->ftfe, TYPE_KINETIS_FTFE);
    object_initialize_child(obj, "mpu", &s->mpu, TYPE_KINETIS_MPU);
    object_initialize_child(obj, "sdhc", &s->sdhc, TYPE_KINETIS_SDHC);
    object_initialize_child(obj, "usb0", &s->usb0, TYPE_KINETIS_USB);

    s->sysclk = qdev_init_clock_in(DEVICE(s), "sysclk", NULL, NULL, 0);

    /* Default sizes for K64F */
    s->flash_size = 1024 * 1024; /* 1MB */
    s->sram_u_size = 192 * 1024; /* 192KB */
}

static void kinetis_k6x_soc_realize(DeviceState *dev, Error **errp)
{
    KinetisK6xSoCState *s = KINETIS_K6X_SOC(dev);
    MemoryRegion *system_memory = get_system_memory();
    SysBusDevice *sbd;
    DeviceState *armv7m;

    /* Initialize Memories */
    memory_region_init_rom(&s->flash, OBJECT(dev), "kinetis.flash",
                           s->flash_size, &error_fatal);
    memory_region_add_subregion(system_memory, KINETIS_FLASH_BASE, &s->flash);

    memory_region_init_ram(&s->sram_l, OBJECT(dev), "kinetis.sram_l",
                           KINETIS_SRAM_L_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, KINETIS_SRAM_L_BASE, &s->sram_l);

    memory_region_init_ram(&s->sram_u, OBJECT(dev), "kinetis.sram_u",
                           s->sram_u_size, &error_fatal);
    memory_region_add_subregion(system_memory, KINETIS_SRAM_U_BASE, &s->sram_u);

    /* Initialize SIM, WDOG, MCG */
    memory_region_init_io(&s->sim_iomem, OBJECT(dev), &kinetis_sim_ops, s,
                          "kinetis.sim", 0x2000);
    memory_region_add_subregion(system_memory, KINETIS_SIM_BASE, &s->sim_iomem);

    memory_region_init_io(&s->wdog_iomem, OBJECT(dev), &kinetis_wdog_ops, s,
                          "kinetis.wdog", 0x1000);
    memory_region_add_subregion(system_memory, KINETIS_WDOG_BASE, &s->wdog_iomem);

    memory_region_init_io(&s->mcg_iomem, OBJECT(dev), &kinetis_mcg_ops, s,
                          "kinetis.mcg", 0x1000);
    memory_region_add_subregion(system_memory, KINETIS_MCG_BASE, &s->mcg_iomem);

    /* Configure ARMv7-M (Cortex-M4F) */
    armv7m = DEVICE(&s->armv7m);
    qdev_prop_set_uint32(armv7m, "num-irq", 120);
    qdev_prop_set_string(armv7m, "cpu-type",
                         s->cpu_type ? s->cpu_type : ARM_CPU_TYPE_NAME("cortex-m4"));
    qdev_prop_set_bit(armv7m, "enable-bitband", true);
    qdev_connect_clock_in(armv7m, "cpuclk", s->sysclk);
    qdev_connect_clock_in(armv7m, "refclk", s->sysclk);
    object_property_set_link(OBJECT(&s->armv7m), "memory",
                             OBJECT(system_memory), &error_abort);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->armv7m), errp)) {
        return;
    }

    /* Configure Ports and GPIOs */
    struct {
        KinetisPortState *port;
        KinetisGpioState *gpio;
        const char *name;
        hwaddr port_base;
        hwaddr gpio_base;
        int irq;
    } ports[5] = {
        { &s->porta, &s->gpioa, "PORTA", KINETIS_PORTA_BASE, KINETIS_GPIOA_BASE, KINETIS_PORTA_IRQ },
        { &s->portb, &s->gpiob, "PORTB", KINETIS_PORTB_BASE, KINETIS_GPIOB_BASE, KINETIS_PORTB_IRQ },
        { &s->portc, &s->gpioc, "PORTC", KINETIS_PORTC_BASE, KINETIS_GPIOC_BASE, KINETIS_PORTC_IRQ },
        { &s->portd, &s->gpiod, "PORTD", KINETIS_PORTD_BASE, KINETIS_GPIOD_BASE, KINETIS_PORTD_IRQ },
        { &s->porte, &s->gpioe, "PORTE", KINETIS_PORTE_BASE, KINETIS_GPIOE_BASE, KINETIS_PORTE_IRQ },
    };

    for (int i = 0; i < 5; i++) {
        qdev_prop_set_string(DEVICE(ports[i].port), "port-name", ports[i].name);
        sbd = SYS_BUS_DEVICE(ports[i].port);
        sysbus_realize(sbd, &error_fatal);
        sysbus_mmio_map(sbd, 0, ports[i].port_base);
        sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, ports[i].irq));

        qdev_prop_set_string(DEVICE(ports[i].gpio), "port-name", ports[i].name);
        sbd = SYS_BUS_DEVICE(ports[i].gpio);
        sysbus_realize(sbd, &error_fatal);
        sysbus_mmio_map(sbd, 0, ports[i].gpio_base);
    }

    /* Configure UART0 */
    qdev_prop_set_string(DEVICE(&s->uart0), "name", "UART0");
    sbd = SYS_BUS_DEVICE(&s->uart0);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_UART0_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, KINETIS_UART0_IRQ));

    /* Configure FTM0 */
    sbd = SYS_BUS_DEVICE(&s->ftm0);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_FTM0_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, KINETIS_FTM0_IRQ));

    /* Configure SPI0 */
    qdev_prop_set_string(DEVICE(&s->spi0), "name", "SPI0");
    sbd = SYS_BUS_DEVICE(&s->spi0);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_SPI0_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, KINETIS_SPI0_IRQ));

    /* Configure I2C0 */
    qdev_prop_set_string(DEVICE(&s->i2c0), "name", "I2C0");
    sbd = SYS_BUS_DEVICE(&s->i2c0);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_I2C0_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, KINETIS_I2C0_IRQ));

    /* Configure FlexCAN0 */
    qdev_prop_set_string(DEVICE(&s->flexcan0), "name", "FlexCAN0");
    sbd = SYS_BUS_DEVICE(&s->flexcan0);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_FLEXCAN0_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, KINETIS_FLEXCAN0_MB_IRQ));
    sysbus_connect_irq(sbd, 1, qdev_get_gpio_in(armv7m, KINETIS_FLEXCAN0_BO_IRQ));

    /* Configure Enhanced DMA (eDMA) */
    sbd = SYS_BUS_DEVICE(&s->edma);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_EDMA_BASE);
    for (int i = 0; i < KINETIS_EDMA_NUM_CHANNELS; i++) {
        sysbus_connect_irq(sbd, i, qdev_get_gpio_in(armv7m, i));
    }
    sysbus_connect_irq(sbd, KINETIS_EDMA_NUM_CHANNELS, qdev_get_gpio_in(armv7m, 16)); /* DMA Error IRQ */

    /* Configure Ethernet (ENET / FEC @ 0x400C0000) */
    sbd = SYS_BUS_DEVICE(&s->enet);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_ENET_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, KINETIS_ENET_TX_IRQ));
    sysbus_connect_irq(sbd, 1, qdev_get_gpio_in(armv7m, KINETIS_ENET_RX_IRQ));

    /* Configure ADC0 (@ 0x4003B000) */
    sbd = SYS_BUS_DEVICE(&s->adc0);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_ADC0_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, KINETIS_ADC0_IRQ));

    /* Configure ADC1 (@ 0x400BB000) */
    sbd = SYS_BUS_DEVICE(&s->adc1);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_ADC1_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, KINETIS_ADC1_IRQ));

    /* Configure PDB0 (@ 0x40036000) */
    sbd = SYS_BUS_DEVICE(&s->pdb0);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_PDB0_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, KINETIS_PDB0_IRQ));

    /* Configure RNGA (@ 0x40029000) */
    sbd = SYS_BUS_DEVICE(&s->rnga);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_RNGA_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, KINETIS_RNGA_IRQ));

    /* Configure CRC Engine (@ 0x40032000) */
    sbd = SYS_BUS_DEVICE(&s->crc);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_CRC_BASE);

    /* Configure External Watchdog Monitor (EWM @ 0x40061000) */
    sbd = SYS_BUS_DEVICE(&s->ewm);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_EWM_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, KINETIS_EWM_IRQ));

    /* Configure Crossbar Switch (AXBS @ 0x40004000) */
    sbd = SYS_BUS_DEVICE(&s->axbs);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_AXBS_BASE);

    /* Configure Flash Memory Controller (FTFE @ 0x40020000) */
    s->ftfe.flash_data = memory_region_get_ram_ptr(&s->flash);
    s->ftfe.flash_size = s->flash_size;
    sbd = SYS_BUS_DEVICE(&s->ftfe);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_FTFE_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, KINETIS_FTFE_IRQ));
    sysbus_connect_irq(sbd, 1, qdev_get_gpio_in(armv7m, KINETIS_FTFE_COL_IRQ));

    /* Configure Memory Protection Unit (MPU @ 0x4000D000) */
    sbd = SYS_BUS_DEVICE(&s->mpu);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_MPU_BASE);

    /* Configure Reset Control Module (RCM @ 0x4007F000) */
    memory_region_init_io(&s->rcm_iomem, OBJECT(dev), &kinetis_rcm_ops, s,
                          "kinetis.rcm", 0x1000);
    memory_region_add_subregion(system_memory, KINETIS_RCM_BASE, &s->rcm_iomem);

    /* Configure System Mode Controller (SMC @ 0x4007E000) */
    memory_region_init_io(&s->smc_iomem, OBJECT(dev), &kinetis_smc_ops, s,
                          "kinetis.smc", 0x1000);
    memory_region_add_subregion(system_memory, KINETIS_SMC_BASE, &s->smc_iomem);

    /* Configure RTC (@ 0x4003D000) */
    memory_region_init_io(&s->rtc_iomem, OBJECT(dev), &kinetis_rtc_ops, s,
                          "kinetis.rtc", 0x1000);
    memory_region_add_subregion(system_memory, KINETIS_RTC_BASE, &s->rtc_iomem);

    /* Configure LLWU (@ 0x4007C000) */
    memory_region_init_io(&s->llwu_iomem, OBJECT(dev), &kinetis_llwu_ops, s,
                          "kinetis.llwu", 0x1000);
    memory_region_add_subregion(system_memory, KINETIS_LLWU_BASE, &s->llwu_iomem);

    /* Configure SDHC (@ 0x400B1000) */
    qdev_prop_set_string(DEVICE(&s->sdhc), "name", "SDHC");
    sbd = SYS_BUS_DEVICE(&s->sdhc);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_SDHC_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, KINETIS_SDHC_IRQ));

    /* Configure USB0 (@ 0x40072000) */
    qdev_prop_set_string(DEVICE(&s->usb0), "name", "USB0");
    sbd = SYS_BUS_DEVICE(&s->usb0);
    sysbus_realize(sbd, &error_fatal);
    sysbus_mmio_map(sbd, 0, KINETIS_USB0_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, KINETIS_USB0_IRQ));

    /* Configure LPTMR0 (@ 0x40040000) */
    memory_region_init_io(&s->lptmr_iomem, OBJECT(dev), &kinetis_lptmr_ops, s,
                          "kinetis.lptmr", 0x1000);
    memory_region_add_subregion(system_memory, KINETIS_LPTMR0_BASE, &s->lptmr_iomem);
    s->lptmr_irq = qdev_get_gpio_in(armv7m, KINETIS_LPTMR0_IRQ);
}

static void kinetis_k6x_soc_reset(DeviceState *dev)
{
    KinetisK6xSoCState *s = KINETIS_K6X_SOC(dev);

    s->sim_sopt1 = 0;
    s->sim_sopt2 = 0;
    s->sim_sdid = 0x00000180; /* Kinetis K Family ID */
    s->sim_scgc4 = 0;
    s->sim_scgc5 = 0;
    s->sim_scgc6 = (1U << 9) | (1U << 0); /* RNGA (bit 9) and FTFE (bit 0) clocked */
    s->rnga.clock_gated = false;
    s->sim_clkdiv1 = 0x00010000;

    s->rcm_srs0 = 0x80; /* Power-On Reset (POR) */
    s->rcm_srs1 = 0x04; /* Software Reset (SW / SYSRESETREQ) */

    s->smc_pmprot = 0x00;
    s->smc_pmctrl = 0x00;
    s->smc_vllsctrl = 0x00;
    s->smc_pmstat = 0x01; /* Normal RUN */
    s->smc_pmprot_written = false;

    /* LLWU Reset state per Reference Manual §17.3 */
    s->llwu_pe1 = 0;
    s->llwu_pe2 = 0;
    s->llwu_pe3 = 0;
    s->llwu_pe4 = 0;
    s->llwu_me = 0;
    s->llwu_f1 = 0;
    s->llwu_f2 = 0;
    s->llwu_f3 = 0;
    s->llwu_filt1 = 0;
    s->llwu_filt2 = 0;

    s->wdog_stctrlh = 0x01D3; /* WDOGEN active */
    s->wdog_tovalh = 0x0004;  /* Default 1024 ms window */
    s->wdog_tovall = 0x0000;
    s->wdog_unlock_seq = 0;
    s->wdog_refresh_seq = 0;
    s->wdog_unlocked = false;

    s->mcg_c1 = 0x00;
    s->mcg_c2 = 0x00;
    s->mcg_s = 0x06; /* FEI Mode */

    /* RTC Reset state per Reference Manual §44.4.6 */
    s->rtc_tsr = 0;
    s->rtc_tpr = 0;
    s->rtc_tar = 0;
    s->rtc_tcr = 0;
    s->rtc_cr = 0;
    s->rtc_sr = 0x00000001; /* TIF = 1 */
    s->rtc_lr = 0x000000FF; /* All locks disarmed by default */
    s->rtc_ier = 0x07;

    /* LPTMR0 Reset state per Reference Manual §42.3 */
    s->lptmr_csr = 0x00;
    s->lptmr_psr = 0x00;
    s->lptmr_cmr = 0x00;
    s->lptmr_cnr = 0x00;
}

static const Property kinetis_k6x_soc_properties[] = {
    DEFINE_PROP_UINT32("flash-size", KinetisK6xSoCState, flash_size, 1024 * 1024),
    DEFINE_PROP_UINT32("sram-u-size", KinetisK6xSoCState, sram_u_size, 192 * 1024),
    DEFINE_PROP_STRING("cpu-type", KinetisK6xSoCState, cpu_type),
};

static void kinetis_k6x_soc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = kinetis_k6x_soc_realize;
    device_class_set_legacy_reset(dc, kinetis_k6x_soc_reset);
    device_class_set_props(dc, kinetis_k6x_soc_properties);
}

static const TypeInfo kinetis_k6x_soc_info = {
    .name          = TYPE_KINETIS_K6X_SOC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisK6xSoCState),
    .instance_init = kinetis_k6x_soc_init,
    .class_init    = kinetis_k6x_soc_class_init,
};

static void kinetis_k6x_soc_register_types(void)
{
    type_register_static(&kinetis_k6x_soc_info);
}

type_init(kinetis_k6x_soc_register_types)
