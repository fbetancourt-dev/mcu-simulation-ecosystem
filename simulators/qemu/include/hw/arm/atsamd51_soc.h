/*
 * Microchip ATSAMD51 SoC Model for QEMU
 *
 * Production-hardened with DSU (DID), MCLK, NVMCTRL, 4-Port GPIO, and 4-line SERCOM vectoring.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_ATSAMD51_SOC_H
#define HW_ARM_ATSAMD51_SOC_H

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
#include "qom/object.h"

#define TYPE_ATSAMD51_SOC "atsamd51-soc"
OBJECT_DECLARE_SIMPLE_TYPE(ATSAMD51SoCState, ATSAMD51_SOC)

#define ATSAMD51_FLASH_BASE   0x00000000ULL
#define ATSAMD51_FLASH_SIZE   (512 * 1024)   /* 512 KB Flash for P19A */
#define ATSAMD51_SRAM_BASE    0x20000000ULL
#define ATSAMD51_SRAM_SIZE    (192 * 1024)   /* 192 KB SRAM for P19A */

#define ATSAMD51_PAC_BASE     0x40000000ULL
#define ATSAMD51_MCLK_BASE    0x40000800ULL
#define ATSAMD51_OSCCTRL_BASE 0x40001000ULL
#define ATSAMD51_GCLK_BASE    0x40001C00ULL
#define ATSAMD51_WDT_BASE     0x40002000ULL
#define ATSAMD51_WDT_IRQ      10
#define ATSAMD51_EIC_BASE     0x40002800ULL
#define ATSAMD51_EIC_IRQ_BASE 12
#define ATSAMD51_SERCOM0_BASE 0x40003000ULL
#define ATSAMD51_TC0_BASE     0x40003800ULL
#define ATSAMD51_TC0_IRQ      107
#define ATSAMD51_USB_BASE     0x41000000ULL
#define ATSAMD51_USB_IRQ0     80
#define ATSAMD51_USB_IRQ1     81
#define ATSAMD51_USB_IRQ2     82
#define ATSAMD51_USB_IRQ3     83
#define ATSAMD51_DSU_BASE     0x41002000ULL
#define ATSAMD51_NVMCTRL_BASE 0x41004000ULL
#define ATSAMD51_NVMCTRL_IRQ0 29
#define ATSAMD51_NVMCTRL_IRQ1 30
#define ATSAMD51_PORT_BASE    0x41008000ULL
#define ATSAMD51_DMAC_BASE    0x4100A000ULL
#define ATSAMD51_HMATRIX_BASE 0x4100C000ULL
#define ATSAMD51_EVSYS_BASE   0x4100E000ULL
#define ATSAMD51_EVSYS_IRQ0   36
#define ATSAMD51_SERCOM3_BASE 0x41014000ULL

/* TCC Instances on ATSAMD51 */
#define ATSAMD51_TCC0_BASE    0x41016000ULL
#define ATSAMD51_TCC0_IRQ_OVF 85
#define ATSAMD51_TCC0_IRQ_MC0 88
#define ATSAMD51_TCC0_IRQ_MC1 89
#define ATSAMD51_TCC0_IRQ_MC2 90
#define ATSAMD51_TCC0_IRQ_MC3 91

#define ATSAMD51_TCC1_BASE    0x41018000ULL
#define ATSAMD51_TCC1_IRQ_OVF 92
#define ATSAMD51_TCC1_IRQ_MC0 95
#define ATSAMD51_TCC1_IRQ_MC1 96

#define ATSAMD51_ADC0_BASE    0x43001C00ULL
#define ATSAMD51_ADC0_IRQ0    118
#define ATSAMD51_ADC0_IRQ1    119

#define ATSAMD51_ADC1_BASE    0x43002000ULL
#define ATSAMD51_ADC1_IRQ0    120
#define ATSAMD51_ADC1_IRQ1    121

#define ATSAMD51_DAC_BASE     0x43002400ULL
#define ATSAMD51_DAC_IRQ_OTHER   123
#define ATSAMD51_DAC_IRQ_EMPTY0  124
#define ATSAMD51_DAC_IRQ_EMPTY1  125
#define ATSAMD51_DAC_IRQ_RESRDY0 126
#define ATSAMD51_DAC_IRQ_RESRDY1 127

#define ATSAMD51_TRNG_BASE    0x42002800ULL
#define ATSAMD51_TRNG_IRQ     131

#define ATSAMD51_AES_BASE     0x42002400ULL
#define ATSAMD51_AES_IRQ      130

#define ATSAMD51_QSPI_BASE      0x42003400ULL
#define ATSAMD51_QSPI_AHB_BASE  0x04000000ULL
#define ATSAMD51_QSPI_AHB_SIZE  (16 * 1024 * 1024)
#define ATSAMD51_QSPI_IRQ       134

/* ATSAMD51P19A Silicon Device Identification */
#define ATSAMD51P19A_DSU_DID  0x60060005U

struct ATSAMD51SoCState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    ARMv7MState armv7m;
    Clock *sysclk;

    MemoryRegion sram;
    MemoryRegion flash;

    MemoryRegion pac_iomem;
    MemoryRegion mclk_iomem;
    MemoryRegion oscctrl_iomem;
    MemoryRegion dsu_iomem;
    MemoryRegion port_iomem;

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

    /* MCLK Mask registers */
    uint32_t mclk_cpudiv;
    uint32_t mclk_ahbmask;
    uint32_t mclk_apbamask;
    uint32_t mclk_apbbmask;
    uint32_t mclk_apbcmask;
    uint32_t mclk_apbdmask;

    /* PORT Registers for Ports A, B, C, D (P19A 120/128-pin package) */
    uint32_t port_dir[4];
    uint32_t port_out[4];

    SAMD5UARTState sercom3;
    SAMDSercomState sercom0;

    /* PAC (Peripheral Access Controller @ 0x40000000) */
    uint32_t pac_wrctrl;
    uint32_t pac_evctrl;
    uint32_t pac_intflagahb;
    uint32_t pac_status[4]; /* STATUSA, B, C, D */
    uint32_t pac_locked[4]; /* Permanent lock mask until hardware reset */
};

#endif /* HW_ARM_ATSAMD51_SOC_H */
