/*
 * Microchip ATSAME70Q21B SoC
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_ATSAME70_SOC_H
#define HW_ARM_ATSAME70_SOC_H

#include "hw/core/sysbus.h"
#include "qemu/timer.h"
#include "hw/arm/armv7m.h"
#include "hw/arm/sam_pio.h"
#include "hw/arm/sam_uart.h"
#include "hw/arm/sam_pwm.h"
#include "hw/arm/sam_afec.h"
#include "hw/arm/sam_xdmac.h"
#include "hw/arm/sam_mcan.h"
#include "hw/arm/sam_crypto.h"
#include "hw/arm/sam_icm.h"
#include "hw/arm/sam_spi.h"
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
#define ATSAME70_BOOT_ROM_BASE    0x00800000
#define ATSAME70_BOOT_ROM_SIZE    (16 * 1024)       /* 16 KB Boot ROM */
#define ATSAME70_EBI_CS0_BASE     0x60000000
#define ATSAME70_EBI_CS0_SIZE     (16 * 1024 * 1024) /* 16 MB */
#define ATSAME70_EBI_CS1_BASE     0x61000000
#define ATSAME70_EBI_CS2_BASE     0x62000000
#define ATSAME70_EBI_CS3_BASE     0x63000000
#define ATSAME70_SDRAM_BASE       0x70000000
#define ATSAME70_SDRAM_SIZE       (2 * 1024 * 1024)  /* 2 MB */
#define ATSAME70_USBHS_DPRAM_BASE 0xA0100000
#define ATSAME70_USBHS_DPRAM_SIZE (64 * 1024)        /* 64 KB USBHS DPRAM */

#define ATSAME70_PMC_BASE     0x400E0600
#define ATSAME70_UART0_BASE   0x400E0800
#define ATSAME70_UART1_BASE   0x400E0A00
#define ATSAME70_UART2_BASE   0x400E1A00
#define ATSAME70_UART3_BASE   0x400E1C00
#define ATSAME70_UART4_BASE   0x400E1E00
#define ATSAME70_USART0_BASE  0x40024000
#define ATSAME70_USART1_BASE  0x40028000
#define ATSAME70_USART2_BASE  0x4002C000
#define ATSAME70_PIOA_BASE    0x400E0E00
#define ATSAME70_PIOB_BASE    0x400E1000
#define ATSAME70_PIOC_BASE    0x400E1200
#define ATSAME70_PIOD_BASE    0x400E1400
#define ATSAME70_PIOE_BASE    0x400E1600
#define ATSAME70_TWIHS0_BASE  0x40018000
#define ATSAME70_TWIHS0_IRQ   19
#define ATSAME70_TWIHS1_BASE  0x4001C000
#define ATSAME70_TWIHS1_IRQ   20
#define ATSAME70_TWIHS2_BASE  0x40060000
#define ATSAME70_TWIHS2_IRQ   41
#define ATSAME70_TC0_BASE     0x4000C000
#define ATSAME70_TC0_CH0_IRQ  23
#define ATSAME70_TC0_CH1_IRQ  24
#define ATSAME70_TC0_CH2_IRQ  25
#define ATSAME70_TC1_BASE     0x40010000
#define ATSAME70_TC1_CH0_IRQ  26
#define ATSAME70_TC1_CH1_IRQ  27
#define ATSAME70_TC1_CH2_IRQ  28
#define ATSAME70_TC2_BASE     0x40014000
#define ATSAME70_TC2_CH0_IRQ  47
#define ATSAME70_TC2_CH1_IRQ  48
#define ATSAME70_TC2_CH2_IRQ  49
#define ATSAME70_TC3_BASE     0x40054000
#define ATSAME70_TC3_CH0_IRQ  50
#define ATSAME70_TC3_CH1_IRQ  51
#define ATSAME70_TC3_CH2_IRQ  52
#define ATSAME70_SMC_BASE     0x40080000
#define ATSAME70_SSC_BASE     0x40004000
#define ATSAME70_ISI_BASE     0x4004C000
#define ATSAME70_SDRAMC_BASE  0x40084000
#define ATSAME70_I2SC0_BASE   0x4008C000
#define ATSAME70_I2SC1_BASE   0x40090000
#define ATSAME70_WDT_BASE     0x400E1850
#define ATSAME70_RSWDT_BASE   0x400E1900
#define ATSAME70_PWM0_BASE    0x40020000
#define ATSAME70_PWM1_BASE    0x4005C000
#define ATSAME70_MCAN0_BASE   0x40030000
#define ATSAME70_MCAN1_BASE   0x40034000
#define ATSAME70_USBHS_BASE   0x40038000
#define ATSAME70_USBHS_IRQ    34
#define ATSAME70_AFEC0_BASE   0x4003C000
#define ATSAME70_AFEC1_BASE   0x40064000
#define ATSAME70_ACC_BASE     0x40044000
#define ATSAME70_ACC_IRQ      33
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
#define ATSAME70_EEFC_BASE    0x400E0C00
#define ATSAME70_QSPI_BASE    0x4007C000
#define ATSAME70_QSPI_XIP_BASE 0x80000000
#define ATSAME70_QSPI_IRQ     43
#define ATSAME70_DACC_BASE    0x40040000
#define ATSAME70_DACC_IRQ     30
#define ATSAME70_MATRIX_BASE  0x40088000
#define ATSAME70_RSTC_BASE    0x400E1800
#define ATSAME70_SUPC_BASE    0x400E1810
#define ATSAME70_RTT_BASE     0x400E1830
#define ATSAME70_RTC_BASE     0x400E1860
#define ATSAME70_RTC_IRQ      2
#define ATSAME70_SPI0_BASE    0x40008000
#define ATSAME70_SPI0_IRQ     21
#define ATSAME70_SPI1_BASE    0x40058000
#define ATSAME70_SPI1_IRQ     42
#define ATSAME70_UTMI_BASE    0x400E0400
#define ATSAME70_GPBR_BASE    0x400E1890


typedef struct SamTwihsState {
    uint32_t mmr;
    uint32_t smr;
    uint32_t iadr;
    uint32_t cwgr;
    uint32_t sr;
    uint32_t imr;
    uint8_t  rhr;
    uint8_t  thr;
    uint8_t  reg_ptr;
    bool     reg_latched;
    bool     has_fxos8700;
    uint32_t wpmr;
    uint32_t wpsr;
    uint32_t smbtr;
    uint32_t filtr;
    uint32_t swmr;
    qemu_irq irq;
} SamTwihsState;

typedef struct SamTcState SamTcState;

typedef struct SamTcChanCtx {
    SamTcState *tc;
    uint32_t ch;
} SamTcChanCtx;

struct SamTcState {
    uint32_t cmr[3];
    uint32_t smmr[3];
    uint32_t cv[3];
    uint32_t ra[3];
    uint32_t rb[3];
    uint32_t rc[3];
    uint32_t sr[3];
    uint32_t imr[3];
    uint32_t bmr;
    uint32_t qimr;
    uint32_t qisr;
    uint32_t fmr;
    uint32_t wpmr;
    uint32_t wpsr;
    uint32_t emr[3];
    qemu_irq irq[3];
    QEMUTimer *timer[3];
    SamTcChanCtx chan_ctx[3];
};

struct ATSAME70SoCState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    ARMv7MState armv7m;

    MemoryRegion flash;
    MemoryRegion flash_alias;
    MemoryRegion sram;
    MemoryRegion sram_alias;
    MemoryRegion boot_rom;
    MemoryRegion ebi_cs0;
    MemoryRegion ebi_cs1;
    MemoryRegion ebi_cs2;
    MemoryRegion ebi_cs3;
    MemoryRegion sdram;
    MemoryRegion usbhs_dpram;

    MemoryRegion pmc_iomem;
    MemoryRegion wdt_iomem;
    MemoryRegion rswdt_iomem;
    MemoryRegion eefc_iomem;
    MemoryRegion rstc_iomem;
    MemoryRegion supc_iomem;
    MemoryRegion rtt_iomem;
    MemoryRegion rtc_iomem;
    MemoryRegion chipid_iomem;
    MemoryRegion utmi_iomem;
    MemoryRegion gpbr_iomem;
    MemoryRegion twihs0_iomem;
    MemoryRegion twihs1_iomem;
    MemoryRegion twihs2_iomem;
    MemoryRegion tc0_iomem;
    MemoryRegion tc1_iomem;
    MemoryRegion tc2_iomem;
    MemoryRegion tc3_iomem;
    MemoryRegion acc_iomem;
    MemoryRegion smc_iomem;
    MemoryRegion ssc_iomem;
    MemoryRegion isi_iomem;
    MemoryRegion sdramc_iomem;
    MemoryRegion i2sc0_iomem;
    MemoryRegion i2sc1_iomem;
    MemoryRegion dwt_iomem;

    SamPioState pioa;
    SamPioState piob;
    SamPioState pioc;
    SamPioState piod;
    SamPioState pioe;
    SamUartState uart0;
    SamUartState uart1;
    SamUartState uart2;
    SamUartState uart3;
    SamUartState uart4;
    SamUartState usart0;
    SamUartState usart1;
    SamUartState usart2;
    SamPwmState pwm0;
    SamPwmState pwm1;
    SamAFECState afec0;
    SamAFECState afec1;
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
    SamSpiState spi0;
    SamSpiState spi1;

    Clock *sysclk;

    uint32_t pmc_scsr;
    uint32_t pmc_pcsr0;
    uint32_t pmc_pcsr1;
    uint32_t pmc_ckgr_mor;
    uint32_t pmc_ckgr_pllar;
    uint32_t pmc_mckr;
    uint32_t pmc_usb;
    uint32_t pmc_pck[8];
    uint32_t pmc_fsmr;
    uint32_t pmc_fspr;
    uint32_t pmc_slpwk_sr0;
    uint32_t pmc_slpwk_asr0;
    uint32_t pmc_slpwk_sr1;
    uint32_t pmc_slpwk_asr1;
    uint32_t pmc_slpwk_aipr;
    uint32_t pmc_sr;
    uint32_t pmc_imr;
    uint32_t pmc_ocr;
    uint32_t rstc_mr;
    uint32_t supc_smmr;
    uint32_t supc_mr;
    uint32_t supc_wumr;
    uint32_t supc_wuir;
    uint32_t supc_sr;
    uint32_t pmc_wpmr;
    uint32_t pmc_wpsr;
    uint32_t pmc_uckr;
    uint32_t pmc_pcr;
    uint32_t pmc_pcr_pid[64];
    uint32_t wdt_mr;
    uint32_t wdt_sr;
    bool wdt_mr_written;
    QEMUTimer *wdt_timer;
    int64_t wdt_deadline_ns;
    uint64_t wdt_period_ns;
    uint32_t rswdt_mr;
    uint32_t rswdt_sr;
    bool rswdt_mr_written;
    QEMUTimer *rswdt_timer;
    int64_t rswdt_deadline_ns;
    uint64_t rswdt_period_ns;
    uint32_t gpnvm;
    uint32_t rstc_sr;
    uint32_t eefc_fmr;
    uint32_t eefc_fsr;
    uint32_t eefc_wpmr;
    uint32_t eefc_wpsr;
    uint32_t eefc_lock_bits[4];
    uint32_t eefc_frr_buf[8];
    uint32_t eefc_frr_idx;
    uint32_t eefc_frr_len;
    qemu_irq eefc_irq;
    qemu_irq pmc_irq;
    /* TWIHS0..2 state */
    SamTwihsState twihs[3];
    /* TC0..3 state (3 channels + QDEC block each) */
    SamTcState tc[4];
    uint32_t rtt_mr;
    uint32_t rtt_ar;
    uint32_t rtt_vr;
    uint32_t rtt_sr;
    QEMUTimer *rtt_timer;
    uint32_t rtc_cr;
    uint32_t rtc_mr;
    uint32_t rtc_timr;
    uint32_t rtc_calr;
    uint32_t rtc_timalr;
    uint32_t rtc_calalr;
    uint32_t rtc_sr;
    uint32_t rtc_imr;
    uint32_t rtc_ver;
    uint32_t rtc_wpmr;
    uint32_t utmi_ohciicr;
    uint32_t utmi_cktrim;
    uint32_t gpbr[8];
    uint32_t acc_mr;
    uint32_t acc_imr;
    uint32_t acc_isr;
    uint32_t acc_acr;
    uint32_t acc_wpmr;
    uint32_t acc_wpsr;
    qemu_irq acc_irq;
    qemu_irq rtc_irq;
    qemu_irq rtt_irq;
    qemu_irq wdt_irq;
    qemu_irq rswdt_irq;
    qemu_irq supc_irq;
    qemu_irq rstc_irq;
    struct {
        uint8_t kind;
        uint32_t wpkey;
        uint32_t version;
        uint32_t wpmr;
        uint32_t wpsr;
        uint32_t sr;
        uint32_t imr;
        uint32_t regs[64];
    } sys_blocks[6];
    uint32_t dwt_ctrl;
    uint32_t dwt_cyccnt_offset;
    uint32_t dwt_last_cyc;
    int64_t  dwt_base_ns;
};

#endif
