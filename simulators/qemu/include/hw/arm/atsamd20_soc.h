/*
 * Microchip ATSAMD20 SoC Model for QEMU
 *
 * Production-hardened with DSU (DID), NVMCTRL (INTFLAG), and PORT GPIO.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_ATSAMD20_SOC_H
#define HW_ARM_ATSAMD20_SOC_H

#include "hw/arm/armv7m.h"
#include "hw/arm/samd_sercom.h"
#include "hw/arm/samd_gclk.h"
#include "hw/arm/samd_tc.h"
#include "hw/arm/samd_evsys.h"
#include "hw/arm/samd_adc.h"
#include "hw/arm/samd_dac.h"
#include "hw/arm/samd_nvmctrl.h"
#include "hw/arm/samd_eic.h"
#include "hw/arm/samd_wdt.h"
#include "hw/arm/samd_rtc.h"
#include "hw/arm/samd_pm.h"
#include "hw/arm/samd_sysctrl.h"
#include "hw/arm/samd_port.h"
#include "hw/arm/samd_dsu.h"
#include "qom/object.h"

#define TYPE_ATSAMD20_SOC "atsamd20-soc"
OBJECT_DECLARE_SIMPLE_TYPE(ATSAMD20SoCState, ATSAMD20_SOC)

#define ATSAMD20_FLASH_BASE   0x00000000ULL
#define ATSAMD20_FLASH_SIZE   (256 * 1024)   /* 256 KB Flash for E18A */
#define ATSAMD20_SRAM_BASE    0x20000000ULL
#define ATSAMD20_SRAM_SIZE    (32 * 1024)    /* 32 KB SRAM for E18A */

#define ATSAMD20_PM_BASE      0x40000400ULL
#define ATSAMD20_PM_IRQ       0
#define ATSAMD20_SYSCTRL_BASE 0x40000800ULL
#define ATSAMD20_SYSCTRL_IRQ  1
#define ATSAMD20_GCLK_BASE    0x40000C00ULL
#define ATSAMD20_WDT_BASE     0x40001000ULL
#define ATSAMD20_WDT_IRQ      2
#define ATSAMD20_RTC_BASE     0x40001400ULL
#define ATSAMD20_RTC_IRQ      3
#define ATSAMD20_EIC_BASE     0x40001800ULL
#define ATSAMD20_EIC_IRQ      4
#define ATSAMD20_DSU_BASE     0x41002000ULL
#define ATSAMD20_NVMCTRL_BASE 0x41004000ULL
#define ATSAMD20_NVMCTRL_IRQ  5
#define ATSAMD20_PORT_BASE    0x41004400ULL
#define ATSAMD20_EVSYS_BASE   0x42000400ULL
#define ATSAMD20_EVSYS_IRQ    8
#define ATSAMD20_SERCOM0_BASE 0x42000800ULL
#define ATSAMD20_SERCOM1_BASE 0x42000C00ULL
#define ATSAMD20_TC0_BASE     0x42002000ULL
#define ATSAMD20_TC0_IRQ      15
#define ATSAMD20_ADC_BASE     0x42004000ULL
#define ATSAMD20_ADC_IRQ      23
#define ATSAMD20_DAC_BASE     0x42004800ULL
#define ATSAMD20_DAC_IRQ      25

/* ATSAMD20E18A Silicon Device Identification */
#define ATSAMD20E18A_DSU_DID  0x10001400U

struct ATSAMD20SoCState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    ARMv7MState armv7m;
    Clock *sysclk;

    MemoryRegion sram;
    MemoryRegion flash;

    SAMDDSUState dsu;
    SAMDSysctrlState sysctrl;
    SAMDPMState pm;
    SAMDPortState port;
    SAMDNVMCtrlState nvmctrl;

    SAMD20GCLKState gclk;
    SAMD20TCState tc0;
    SAMDEvsysState evsys;
    SAMDAdcState adc;
    SAMDDacState dac;
    SAMDEICState eic;
    SAMDWDTState wdt;
    SAMDRTCState rtc;
    SAMDSercomState sercom0;
    SAMDSercomState sercom1;
};

#endif /* HW_ARM_ATSAMD20_SOC_H */
