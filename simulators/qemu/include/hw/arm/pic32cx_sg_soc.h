/*
 * Microchip PIC32CX-SG SoC (Cortex-M4F)
 *
 * Target: PIC32CX1025SG41128T-I/Z2X (DS60001715)
 * Silicon Truth:
 *   - Cortex-M4F @ 120 MHz with FPU
 *   - 1024 KB Dual-Panel Flash (2x 512KB) at 0x00000000
 *   - 256 KB ECC SRAM at 0x20000000 (0x20000000 - 0x20040000)
 *   - DSU DID at 0x41002018 = 0x61870005 (Rev B1)
 *
 * Copyright (c) 2026 Francisco Betancourt / Antigravity
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_ARM_PIC32CX_SG_SOC_H
#define HW_ARM_PIC32CX_SG_SOC_H

#include "hw/core/sysbus.h"
#include "hw/arm/armv7m.h"
#include "hw/arm/samd5_uart.h"
#include "hw/arm/samd_sercom.h"
#include "hw/arm/samd51_dmac.h"
#include "hw/arm/samd_gclk.h"
#include "hw/arm/samd_tc.h"
#include "hw/arm/samd_tcc.h"
#include "hw/arm/samd_evsys.h"
#include "hw/arm/samd_adc.h"
#include "hw/arm/samd_dac.h"
#include "hw/arm/samd_usb.h"
#include "hw/arm/samd_nvmctrl.h"
#include "hw/arm/samd_wdt.h"
#include "hw/arm/samd_trng.h"
#include "hw/arm/samd_eic.h"
#include "hw/arm/samd_qspi.h"
#include "hw/arm/samd_aes.h"
#include "hw/arm/sam_matrix.h"
#include "hw/net/cadence_gem.h"
#include "qom/object.h"

#define TYPE_PIC32CX_SG_SOC "pic32cx-sg-soc"
OBJECT_DECLARE_SIMPLE_TYPE(PIC32CXSGState, PIC32CX_SG_SOC)

/* Memory Geometry */
#define PIC32CX_FLASH_BASE          0x00000000ULL
#define PIC32CX_FLASH_SIZE          (1024 * 1024)   /* 1024 KB Dual-Panel Flash */
#define PIC32CX_SRAM_BASE           0x20000000ULL
#define PIC32CX_SRAM_SIZE           (256 * 1024)    /* 256 KB ECC SRAM */

/* Silicon Truth Identifiers */
#define PIC32CX1025SG41128_DID      0x61870005U     /* Rev B1 */
#define PIC32CX_NUM_IRQS            138

/* Peripheral Base Addresses */
#define PIC32CX_PAC_BASE            0x40000000ULL
#define PIC32CX_MCLK_BASE           0x40000800ULL
#define PIC32CX_OSCCTRL_BASE        0x40001000ULL
#define PIC32CX_OSC32K_BASE         0x40001400ULL
#define PIC32CX_GCLK_BASE           0x40001C00ULL
#define PIC32CX_WDT_BASE            0x40002000ULL
#define PIC32CX_RTC_BASE            0x40002400ULL
#define PIC32CX_EIC_BASE            0x40002800ULL
#define PIC32CX_SERCOM0_BASE        0x40003000ULL
#define PIC32CX_TC0_BASE            0x40003800ULL
#define PIC32CX_USB_BASE            0x41000000ULL
#define PIC32CX_DSU_BASE            0x41002000ULL
#define PIC32CX_NVMCTRL_BASE        0x41004000ULL
#define PIC32CX_PORT_BASE           0x41008000ULL
#define PIC32CX_DMAC_BASE           0x4100A000ULL
#define PIC32CX_HMATRIX_BASE        0x4100C000ULL
#define PIC32CX_EVSYS_BASE          0x4100E000ULL
#define PIC32CX_SERCOM3_BASE        0x41014000ULL
#define PIC32CX_TCC0_BASE           0x41016000ULL
#define PIC32CX_TCC1_BASE           0x41018000ULL
#define PIC32CX_MCAN0_BASE          0x42000000ULL
#define PIC32CX_MCAN1_BASE          0x42000400ULL
#define PIC32CX_GMAC_BASE           0x42000800ULL
#define PIC32CX_TRNG_BASE           0x42002800ULL
#define PIC32CX_QSPI_BASE           0x42003400ULL
#define PIC32CX_QSPI_AHB_BASE       0x04000000ULL
#define PIC32CX_QSPI_AHB_SIZE       (16 * 1024 * 1024)
#define PIC32CX_ADC0_BASE           0x43001C00ULL
#define PIC32CX_ADC1_BASE           0x43002000ULL
#define PIC32CX_DAC_BASE            0x43002400ULL
#define PIC32CX_AES_BASE            0x42002400ULL

/* NVIC IRQ Line Definitions */
#define PIC32CX_IRQ_WDT             10
#define PIC32CX_IRQ_RTC             11
#define PIC32CX_IRQ_EIC_0           12
#define PIC32CX_IRQ_NVMCTRL_0       29
#define PIC32CX_IRQ_NVMCTRL_1       30
#define PIC32CX_IRQ_DMAC_0          31
#define PIC32CX_IRQ_EVSYS_0         36
#define PIC32CX_IRQ_SERCOM0_0       46
#define PIC32CX_IRQ_SERCOM3_0       58
#define PIC32CX_IRQ_USB_0           80
#define PIC32CX_IRQ_GMAC            84
#define PIC32CX_IRQ_MCAN0_0         85
#define PIC32CX_IRQ_MCAN1_0         87
#define PIC32CX_IRQ_TC0             107
#define PIC32CX_IRQ_TCC0_0          110
#define PIC32CX_IRQ_TCC1_0          115
#define PIC32CX_IRQ_ADC0_RESRDY     118
#define PIC32CX_IRQ_ADC0_OTHER      119
#define PIC32CX_IRQ_ADC1_RESRDY     120
#define PIC32CX_IRQ_ADC1_OTHER      121
#define PIC32CX_IRQ_DAC_UNDERRUN0   123
#define PIC32CX_IRQ_AES             130
#define PIC32CX_IRQ_TRNG            131
#define PIC32CX_IRQ_QSPI            134

struct PIC32CXSGState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    ARMv7MState armv7m;
    Clock *sysclk;

    MemoryRegion flash;
    MemoryRegion sram;
    MemoryRegion dsu_mem;
    MemoryRegion pac_mem;
    MemoryRegion qspi_ctrl_mem;
    MemoryRegion qspi_xip_mem;

    /* PAC (Peripheral Access Controller @ 0x40000000) */
    uint32_t pac_wrctrl;
    uint32_t pac_evctrl;
    uint32_t pac_intflagahb;
    uint32_t pac_status[4];
    uint32_t pac_locked[4];

    SAMD51GCLKState gclk;
    SAMD51TCState tc0;
    SAMDTCCState tcc0;
    SAMDTCCState tcc1;
    SAMD51DmacState dmac;
    SAMDEvsysState evsys;
    SAMDAdcState adc0;
    SAMDAdcState adc1;
    SAMDDacState dac;
    SAMDUsbState usb;
    SAMDNVMCtrlState nvmctrl;
    SAMDWDTState wdt;
    SAMDTrngState trng;
    SAMDEICState eic;
    SAMDQspiState qspi;
    SamdAESState aes;
    SamMatrixState hmatrix;
    SAMDSercomState sercom0;
    SAMD5UARTState sercom3;
    CadenceGEMState gmac;

    char *cpu_type;
    uint32_t dsu_did;
};

#endif /* HW_ARM_PIC32CX_SG_SOC_H */
