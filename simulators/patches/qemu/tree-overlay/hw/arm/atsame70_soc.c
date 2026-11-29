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
#define PMC_MCKR   0x0030 /* Master Clock Register */
#define PMC_WPMR   0x00E4 /* Write Protection Mode Register */
#define PMC_WPSR   0x00E8 /* Write Protection Status Register */
#define PMC_PCER1  0x0100 /* Peripheral Clock Enable Register 1 */
#define PMC_PCDR1  0x0104 /* Peripheral Clock Disable Register 1 */
#define PMC_PCSR1  0x0108 /* Peripheral Clock Status Register 1 */

#define PMC_WPMR_WPKEY 0x504D4300 /* "PMC" in bits [31:8] */
#define PMC_WPMR_WPEN  (1U << 0)

static uint64_t sam_pmc_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    switch (offset) {
    case PMC_PCSR0:
        return s->pmc_pcsr0;
    case PMC_PCSR1:
        return s->pmc_pcsr1;
    case PMC_MCKR:
        return s->pmc_mckr;
    case PMC_WPMR:
        return s->pmc_wpmr & PMC_WPMR_WPEN; /* WPKEY reads as 0 */
    case PMC_WPSR:
    {
        uint32_t val = s->pmc_wpsr;
        /* Silicon Truth: Read-to-Clear (RC) */
        s->pmc_wpsr = 0;
        return val;
    }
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
        }
        return;
    }

    /* Check Write-Protection */
    if (s->pmc_wpmr & PMC_WPMR_WPEN) {
        /* Protected registers: PCER0, PCDR0, PCER1, PCDR1, MCKR, SCER, SCDR */
        if (offset == PMC_PCER0 || offset == PMC_PCDR0 ||
            offset == PMC_PCER1 || offset == PMC_PCDR1 ||
            offset == PMC_MCKR  || offset == PMC_SCER  || offset == PMC_SCDR) {
            s->pmc_wpsr = (1U << 0) | (((uint32_t)offset & 0xFFFF) << 8);
            qemu_log_mask(LOG_GUEST_ERROR,
                          "ATSAME70 PMC: Write Protect violation at offset 0x%04x\n", (uint32_t)offset);
            return;
        }
    }

    switch (offset) {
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
    case PMC_MCKR:
        s->pmc_mckr = val32;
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

static uint64_t sam_wdt_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    switch (offset) {
    case WDT_MR:
        return s->wdt_mr;
    case WDT_SR:
        return 0; /* Clean state / no timeout */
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
        }
    } else if (offset == WDT_CR) {
        uint32_t val32 = value;
        /* KEY = 0xA5 in bits [31:24] required for Watchdog Counter Reload */
        if ((val32 >> 24) == 0xA5) {
            /* Counter reloaded */
        }
    }
}

static const MemoryRegionOps sam_wdt_ops = {
    .read = sam_wdt_read,
    .write = sam_wdt_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

/* EEFC (Embedded Flash Controller) registers: EEFC_FMR (0x00), EEFC_FCR (0x04), EEFC_FSR (0x08), EEFC_FRR (0x0C) */
#define EEFC_FMR 0x00
#define EEFC_FCR 0x04
#define EEFC_FSR 0x08
#define EEFC_FRR 0x0C

static uint64_t sam_eefc_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    switch (offset) {
    case EEFC_FSR:
    {
        uint32_t val = s->eefc_fsr;
        /* Silicon Truth: FCMDE (bit 1) and FLERR/FLOCKE are cleared on read (Read-to-Clear) */
        s->eefc_fsr &= ~((1U << 1) | (1U << 2) | (1U << 3));
        return val;
    }
    case EEFC_FRR:
        return s->gpnvm;   /* Return GPNVM bits on GGPB command result */
    default:
        return 0;
    }
}

static void sam_eefc_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    if (offset == EEFC_FCR) {
        uint32_t val32 = value;
        uint8_t fcmd = val32 & 0xFF;
        uint8_t farg = (val32 >> 8) & 0xFF;
        uint8_t fkey = (val32 >> 24) & 0xFF;

        /* Silicon Truth: FKEY MUST be 0x5A. Any other key rejects command and latches FCMDE (bit 1) */
        if (fkey != 0x5A) {
            s->eefc_fsr |= (1U << 1); /* FCMDE = 1 (Flash Command Error) */
            qemu_log_mask(LOG_GUEST_ERROR,
                          "ATSAME70 EEFC: Invalid FKEY 0x%02x (expected 0x5A), FCMDE set\n", fkey);
            return;
        }

        switch (fcmd) {
        case 0x0B: /* SGPB: Set GPNVM bit */
            if (farg < 32) s->gpnvm |= (1U << farg);
            break;
        case 0x0C: /* CGPB: Clear GPNVM bit */
            if (farg < 32) s->gpnvm &= ~(1U << farg);
            break;
        case 0x0D: /* GGPB: Get GPNVM bits -> result in FRR */
            break;
        default:
            s->eefc_fsr |= (1U << 1); /* Invalid command code -> FCMDE */
            break;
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
        /* Bit [10:8] RSTTYP: 0=General/POR, 1=Backup, 2=Watchdog, 3=Software, 4=User */
        return s->rstc_sr;
    case RSTC_MR:
        return 0x01;
    default:
        return 0;
    }
}

static void sam_rstc_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAME70SoCState *s = opaque;
    if (offset == RSTC_CR) {
        uint32_t val32 = value;
        /* KEY = 0xA5 in bits [31:24] */
        if ((val32 >> 24) == 0xA5) {
            if (val32 & (1U << 0)) { /* PROCRST */
                s->rstc_sr = (3U << 8); /* RSTTYP = 3 (Software Reset) */
            }
        }
    }
}

static const MemoryRegionOps sam_rstc_ops = {
    .read = sam_rstc_read,
    .write = sam_rstc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

/* RTT (Real-Time Timer @ 0x400E1830) registers: RTT_MR (0x00), RTT_AR (0x04), RTT_VR (0x08), RTT_SR (0x0C) */
#define RTT_MR 0x00
#define RTT_AR 0x04
#define RTT_VR 0x08
#define RTT_SR 0x0C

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
        s->rtt_mr = val32 & ~(1U << 18);
        break;
    case RTT_AR:
        s->rtt_ar = val32;
        /* Check if matching existing VR */
        if (s->rtt_vr == (s->rtt_ar + 1) || s->rtt_vr == s->rtt_ar) {
            s->rtt_sr |= (1U << 0); /* ALMS */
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

    if (cent_u > 9 || cent_t > 9) return false;
    if (yr_u > 9 || yr_t > 9) return false;
    if (mo_u > 9 || mo_t > 1) return false;
    if (dt_u > 9 || dt_t > 3) return false;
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
        s->rtc_cr = val32;
        /* Silicon Truth: UPDTIM (bit 0) or UPDCAL (bit 1) asserts ACKUPD in RTC_SR */
        if (val32 & 0x03) {
            s->rtc_sr |= (1U << 0); /* ACKUPD = 1 */
        }
        break;
    case RTC_MR:
        s->rtc_mr = val32;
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
        s->rtc_timalr = val32;
        break;
    case RTC_CALALR:
        s->rtc_calalr = val32;
        break;
    case RTC_SR:
        /* Strictly Read-Only in silicon: writes discarded */
        break;
    case RTC_SCCR:
        /* Status Clear Command Register clears RTC_SR flags */
        s->rtc_sr &= ~(val32 & 0x3F);
        break;
    case RTC_IER:
        s->rtc_imr |= (val32 & 0x3F);
        break;
    case RTC_IDR:
        s->rtc_imr &= ~(val32 & 0x3F);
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

static void atsame70_soc_init(Object *obj)
{
    ATSAME70SoCState *s = ATSAME70_SOC(obj);

    object_initialize_child(obj, "armv7m", &s->armv7m, TYPE_ARMV7M);
    object_initialize_child(obj, "pioa", &s->pioa, TYPE_SAM_PIO);
    object_initialize_child(obj, "uart0", &s->uart0, TYPE_SAM_UART);
    object_initialize_child(obj, "usart1", &s->usart1, TYPE_SAM_UART);
    object_initialize_child(obj, "pwm0", &s->pwm0, TYPE_SAM_PWM);
    object_initialize_child(obj, "afec0", &s->afec0, TYPE_SAM_AFEC);
    object_initialize_child(obj, "xdmac", &s->xdmac, TYPE_SAM_XDMAC);
    object_initialize_child(obj, "gmac", &s->gmac, TYPE_CADENCE_GEM);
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

    /* 5. Cortex-M7 Core (ARMv7M) */
    armv7m = DEVICE(&s->armv7m);
    qdev_prop_set_uint32(armv7m, "num-irq", 96);
    qdev_prop_set_string(armv7m, "cpu-type", ARM_CPU_TYPE_NAME("cortex-m7"));
    qdev_prop_set_bit(armv7m, "enable-bitband", true);
    qdev_connect_clock_in(armv7m, "cpuclk", s->sysclk);
    object_property_set_link(OBJECT(&s->armv7m), "memory",
                             OBJECT(system_memory), &error_abort);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->armv7m), errp)) {
        return;
    }

    /* 6. PMC Peripheral (0x400E0600) */
    memory_region_init_io(&s->pmc_iomem, OBJECT(dev), &sam_pmc_ops, s,
                          "atsame70.pmc", 0x200);
    memory_region_add_subregion(system_memory, ATSAME70_PMC_BASE, &s->pmc_iomem);

    /* 7. WDT Peripheral (0x400E1850) */
    memory_region_init_io(&s->wdt_iomem, OBJECT(dev), &sam_wdt_ops, s,
                          "atsame70.wdt", 0x20);
    memory_region_add_subregion(system_memory, ATSAME70_WDT_BASE, &s->wdt_iomem);

    /* 8. PIOA Peripheral (0x400E0E00) -> IRQ 10 */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->pioa), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->pioa), 0, ATSAME70_PIOA_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->pioa), 0,
                       qdev_get_gpio_in(armv7m, 10));

    /* 9. UART0 Peripheral (0x400E0800) -> IRQ 7 */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->uart0), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->uart0), 0, ATSAME70_UART0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->uart0), 0,
                       qdev_get_gpio_in(armv7m, 7));

    /* 10. USART1 Peripheral (0x40028000) -> IRQ 14 (EDBG Virtual COM) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->usart1), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->usart1), 0, ATSAME70_USART1_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->usart1), 0,
                       qdev_get_gpio_in(armv7m, 14));

    /* 11. PWM0 Peripheral (0x40020000) -> IRQ 31 */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->pwm0), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->pwm0), 0, ATSAME70_PWM0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->pwm0), 0,
                       qdev_get_gpio_in(armv7m, 31));

    /* 12. AFEC0 Peripheral (0x4003C000) -> IRQ 29 */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->afec0), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->afec0), 0, ATSAME70_AFEC0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->afec0), 0,
                       qdev_get_gpio_in(armv7m, 29));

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

    /* 14. GMAC Peripheral (Cadence GEM @ 0x40050000) -> IRQ 39 (Queue 0), IRQ 40 (Queue 1) */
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
                       qdev_get_gpio_in(armv7m, 40));

    /* 15. MCAN0 Peripheral (Bosch M_CAN @ 0x40034000) -> IRQ 35 (Line 0), IRQ 36 (Line 1) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->mcan0), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->mcan0), 0, ATSAME70_MCAN0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->mcan0), 0,
                       qdev_get_gpio_in(armv7m, 35));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->mcan0), 1,
                       qdev_get_gpio_in(armv7m, 36));

    /* 16. MCAN1 Peripheral (Bosch M_CAN @ 0x40030000) -> IRQ 37 (Line 0), IRQ 38 (Line 1) */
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

    /* 18. AES Peripheral (0x4006C000) -> IRQ 33 */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->aes), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->aes), 0, ATSAME70_AES_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->aes), 0,
                       qdev_get_gpio_in(armv7m, 33));

    /* 19. ICM Peripheral (0x40048000) -> IRQ 32 */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->icm), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->icm), 0, ATSAME70_ICM_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->icm), 0,
                       qdev_get_gpio_in(armv7m, 32));

    /* 20. EEFC Flash Controller (0x400E0A00) */
    memory_region_init_io(&s->eefc_iomem, OBJECT(dev), &sam_eefc_ops, s,
                          "atsame70.eefc", 0x200);
    memory_region_add_subregion(system_memory, ATSAME70_EEFC_BASE, &s->eefc_iomem);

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

    /* 24. RSTC Reset Controller (0x400E1800, size 0x30) */
    memory_region_init_io(&s->rstc_iomem, OBJECT(dev), &sam_rstc_ops, s,
                          "atsame70.rstc", 0x30);
    memory_region_add_subregion(system_memory, ATSAME70_RSTC_BASE, &s->rstc_iomem);

    /* 25. RTT Real-Time Timer (0x400E1830, size 0x20) */
    memory_region_init_io(&s->rtt_iomem, OBJECT(dev), &sam_rtt_ops, s,
                          "atsame70.rtt", 0x20);
    memory_region_add_subregion(system_memory, ATSAME70_RTT_BASE, &s->rtt_iomem);

    /* 26. RTC Real-Time Clock (0x400E1860, size 0x30) */
    memory_region_init_io(&s->rtc_iomem, OBJECT(dev), &sam_rtc_ops, s,
                          "atsame70.rtc", 0x30);
    memory_region_add_subregion(system_memory, ATSAME70_RTC_BASE, &s->rtc_iomem);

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
}

static void atsame70_soc_reset(DeviceState *dev)
{
    ATSAME70SoCState *s = ATSAME70_SOC(dev);
    s->pmc_pcsr0 = 0;
    s->pmc_pcsr1 = 0;
    s->pmc_mckr = 0x01;     /* Main clock selected */
    s->pmc_wpmr = 0;        /* Write protection disabled */
    s->pmc_wpsr = 0;
    s->wdt_mr = 0x3FFF2FFF; /* Default reset value with WDDIS=0 */
    s->wdt_mr_written = false;
    s->gpnvm = 0x02;        /* GPNVM1 = 1 (Boot from Flash) */
    s->rstc_sr = (3U << 8); /* RSTTYP = 3 (Software Reset post-boot) */
    s->eefc_fsr = 0x01;     /* FRDY = 1, error flags = 0 */
    s->rtt_mr = 0x00008000; /* Default RTPRES = 0x8000 */
    s->rtt_ar = 0xFFFFFFFF;
    s->rtt_vr = 0x00000000;
    s->rtt_sr = 0x00000000;
    s->rtc_cr = 0x00000000;
    s->rtc_mr = 0x00000000;
    s->rtc_timr = 0x00000000;
    s->rtc_calr = 0x01E11220;
    s->rtc_timalr = 0x00000000;
    s->rtc_calalr = 0x01010000;
    s->rtc_sr = 0x00000000;
    s->rtc_imr = 0x00000000;
    s->rtc_ver = 0x00000000;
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
