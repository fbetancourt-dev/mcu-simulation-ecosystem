/*
 * Microchip ATSAME70Q21B SoC
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_ATSAME70_SOC_H
#define HW_ARM_ATSAME70_SOC_H

#include "hw/core/sysbus.h"
#include "hw/arm/armv7m.h"
#include "hw/arm/sam_pio.h"
#include "hw/arm/sam_uart.h"
#include "hw/arm/sam_pwm.h"
#include "hw/arm/sam_afec.h"
#include "hw/arm/sam_xdmac.h"
#include "hw/arm/sam_mcan.h"
#include "hw/arm/sam_crypto.h"
#include "hw/arm/sam_icm.h"
#include "hw/net/cadence_gem.h"
#include "qom/object.h"

#define TYPE_ATSAME70_SOC "atsame70-soc"
OBJECT_DECLARE_SIMPLE_TYPE(ATSAME70SoCState, ATSAME70_SOC)

#define ATSAME70_FLASH_SIZE   (2048 * 1024) /* 2048 KB */
#define ATSAME70_SRAM_SIZE    (384 * 1024)  /* 384 KB */

#define ATSAME70_FLASH_BASE   0x00400000
#define ATSAME70_BOOT_BASE    0x00000000
#define ATSAME70_SRAM_BASE    0x20000000
#define ATSAME70_SRAM_ALIAS   0x20400000

#define ATSAME70_PMC_BASE     0x400E0600
#define ATSAME70_UART0_BASE   0x400E0800
#define ATSAME70_USART1_BASE  0x40028000
#define ATSAME70_PIOA_BASE    0x400E0E00
#define ATSAME70_WDT_BASE     0x400E1850
#define ATSAME70_PWM0_BASE    0x40020000
#define ATSAME70_MCAN0_BASE   0x40034000
#define ATSAME70_MCAN1_BASE   0x40030000
#define ATSAME70_USBHS_BASE   0x40038000
#define ATSAME70_USBHS_IRQ    34
#define ATSAME70_AFEC0_BASE   0x4003C000
#define ATSAME70_XDMAC_BASE   0x40078000
#define ATSAME70_GMAC_BASE    0x40050000
#define ATSAME70_AES_BASE     0x4006C000
#define ATSAME70_TRNG_BASE    0x40070000
#define ATSAME70_ICM_BASE     0x40048000
#include "hw/arm/sam_cache.h"
#include "hw/arm/sam_qspi.h"
#include "hw/arm/sam_dacc.h"
#include "hw/arm/sam_matrix.h"
#include "hw/arm/sam_hsmci.h"
#include "hw/arm/sam_usbhs.h"
#define ATSAME70_HSMCI_BASE   0x40000000
#define ATSAME70_HSMCI_IRQ    18
#define ATSAME70_CACHE_BASE   0x40074000
#define ATSAME70_COHERENT_SRAM_BASE 0x20038000
#define ATSAME70_EEFC_BASE    0x400E0A00
#define ATSAME70_QSPI_BASE    0x4007C000
#define ATSAME70_QSPI_XIP_BASE 0x80000000
#define ATSAME70_QSPI_IRQ     43
#define ATSAME70_DACC_BASE    0x40040000
#define ATSAME70_DACC_IRQ     30
#define ATSAME70_MATRIX_BASE  0x40088000
#define ATSAME70_RSTC_BASE    0x400E1800
#define ATSAME70_RTT_BASE     0x400E1830
#define ATSAME70_RTC_BASE     0x400E1860
#define ATSAME70_RTC_IRQ      3


struct ATSAME70SoCState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    ARMv7MState armv7m;

    MemoryRegion flash;
    MemoryRegion flash_alias;
    MemoryRegion sram;
    MemoryRegion sram_alias;

    MemoryRegion pmc_iomem;
    MemoryRegion wdt_iomem;
    MemoryRegion eefc_iomem;
    MemoryRegion rstc_iomem;
    MemoryRegion rtt_iomem;
    MemoryRegion rtc_iomem;

    SamPioState pioa;
    SamUartState uart0;
    SamUartState usart1;
    SamPwmState pwm0;
    SamAFECState afec0;
    SamXDMACState xdmac;
    CadenceGEMState gmac;
    SamMCANState mcan0;
    SamMCANState mcan1;
    SamTRNGState trng;
    SamAESState aes;
    SamICMState icm;
    SamCacheState cache;
    SamQspiState qspi;
    SamDaccState dacc;
    SamMatrixState matrix;
    SamHsmciState hsmci;
    SamUSBHSState usbhs;

    Clock *sysclk;

    uint32_t pmc_pcsr0;
    uint32_t pmc_pcsr1;
    uint32_t pmc_mckr;
    uint32_t pmc_wpmr;
    uint32_t pmc_wpsr;
    uint32_t wdt_mr;
    bool wdt_mr_written;
    uint32_t gpnvm;
    uint32_t rstc_sr;
    uint32_t eefc_fsr;
    uint32_t rtt_mr;
    uint32_t rtt_ar;
    uint32_t rtt_vr;
    uint32_t rtt_sr;
    uint32_t rtc_cr;
    uint32_t rtc_mr;
    uint32_t rtc_timr;
    uint32_t rtc_calr;
    uint32_t rtc_timalr;
    uint32_t rtc_calalr;
    uint32_t rtc_sr;
    uint32_t rtc_imr;
    uint32_t rtc_ver;
};

#endif
