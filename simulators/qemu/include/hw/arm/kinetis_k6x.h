/*
 * NXP Kinetis K64 / K65 / K66 SoC Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_KINETIS_K6X_H
#define HW_ARM_KINETIS_K6X_H

#include "hw/core/sysbus.h"
#include "hw/arm/armv7m.h"
#include "hw/arm/kinetis_port.h"
#include "hw/arm/kinetis_gpio.h"
#include "hw/arm/kinetis_uart.h"
#include "hw/arm/kinetis_ftm.h"
#include "hw/arm/kinetis_spi.h"
#include "hw/arm/kinetis_i2c.h"
#include "hw/arm/kinetis_flexcan.h"
#include "hw/arm/kinetis_edma.h"
#include "hw/arm/kinetis_adc.h"
#include "hw/arm/kinetis_crypto.h"
#include "hw/arm/kinetis_ewm.h"
#include "hw/arm/kinetis_axbs.h"
#include "hw/arm/kinetis_ftfe.h"
#include "hw/arm/kinetis_mpu.h"
#include "hw/arm/kinetis_sdhc.h"
#include "hw/arm/kinetis_usb.h"
#include "hw/net/imx_fec.h"
#include "qom/object.h"

#define TYPE_KINETIS_K6X_SOC "kinetis-k6x-soc"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisK6xSoCState, KINETIS_K6X_SOC)

/* Memory Map */
#define KINETIS_FLASH_BASE     0x00000000
#define KINETIS_SRAM_L_BASE    0x1FFF0000
#define KINETIS_SRAM_L_SIZE    (64 * 1024)   /* 64 KB */
#define KINETIS_SRAM_U_BASE    0x20000000

/* Peripherals */
#define KINETIS_AXBS_BASE      0x40004000
#define KINETIS_EDMA_BASE      0x40008000
#define KINETIS_MPU_BASE       0x4000D000
#define KINETIS_FTFE_BASE      0x40020000
#define KINETIS_FLEXCAN0_BASE  0x40024000
#define KINETIS_RNGA_BASE      0x40029000
#define KINETIS_SPI0_BASE      0x4002C000
#define KINETIS_CRC_BASE       0x40032000
#define KINETIS_FTM0_BASE      0x40038000
#define KINETIS_PDB0_BASE      0x40036000
#define KINETIS_ADC0_BASE      0x4003B000
#define KINETIS_RTC_BASE       0x4003D000
#define KINETIS_ADC1_BASE      0x400BB000
#define KINETIS_LPTMR0_BASE    0x40040000
#define KINETIS_SIM_BASE       0x40047000
#define KINETIS_PORTA_BASE     0x40049000
#define KINETIS_PORTB_BASE     0x4004A000
#define KINETIS_PORTC_BASE     0x4004B000
#define KINETIS_PORTD_BASE     0x4004C000
#define KINETIS_PORTE_BASE     0x4004D000
#define KINETIS_WDOG_BASE      0x40052000
#define KINETIS_EWM_BASE       0x40061000
#define KINETIS_MCG_BASE       0x40064000
#define KINETIS_I2C0_BASE      0x40066000
#define KINETIS_UART0_BASE     0x4006A000
#define KINETIS_LLWU_BASE      0x4007C000
#define KINETIS_SMC_BASE       0x4007E000
#define KINETIS_RCM_BASE       0x4007F000
#define KINETIS_USB0_BASE      0x40072000
#define KINETIS_SDHC_BASE      0x400B1000
#define KINETIS_ENET_BASE      0x400C0000

#define KINETIS_GPIOA_BASE     0x400FF000
#define KINETIS_GPIOB_BASE     0x400FF040
#define KINETIS_GPIOC_BASE     0x400FF080
#define KINETIS_GPIOD_BASE     0x400FF0C0
#define KINETIS_GPIOE_BASE     0x400FF100

/* IRQ Numbers */
#define KINETIS_FTFE_IRQ       18
#define KINETIS_FTFE_COL_IRQ   19
#define KINETIS_EWM_IRQ        21
#define KINETIS_RNGA_IRQ       23
#define KINETIS_I2C0_IRQ       24
#define KINETIS_SPI0_IRQ       26
#define KINETIS_FLEXCAN0_MB_IRQ 29
#define KINETIS_FLEXCAN0_BO_IRQ 30
#define KINETIS_UART0_IRQ      31
#define KINETIS_ADC0_IRQ       39
#define KINETIS_FTM0_IRQ       42
#define KINETIS_LPTMR0_IRQ     58
#define KINETIS_PORTA_IRQ      59
#define KINETIS_PORTB_IRQ      60
#define KINETIS_PORTC_IRQ      61
#define KINETIS_PORTD_IRQ      62
#define KINETIS_PORTE_IRQ      63
#define KINETIS_PDB0_IRQ       72
#define KINETIS_ADC1_IRQ       73
#define KINETIS_USB0_IRQ       75
#define KINETIS_SDHC_IRQ       80
#define KINETIS_ENET_TX_IRQ    83
#define KINETIS_ENET_RX_IRQ    84
#define KINETIS_ENET_ERR_IRQ   85

struct KinetisK6xSoCState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    ARMv7MState armv7m;

    MemoryRegion flash;
    MemoryRegion sram_l;
    MemoryRegion sram_u;

    MemoryRegion sim_iomem;
    MemoryRegion wdog_iomem;
    MemoryRegion mcg_iomem;

    KinetisPortState porta;
    KinetisPortState portb;
    KinetisPortState portc;
    KinetisPortState portd;
    KinetisPortState porte;

    KinetisGpioState gpioa;
    KinetisGpioState gpiob;
    KinetisGpioState gpioc;
    KinetisGpioState gpiod;
    KinetisGpioState gpioe;

    KinetisUartState uart0;
    KinetisFtmState ftm0;
    KinetisSpiState spi0;
    KinetisI2cState i2c0;
    KinetisFlexcanState flexcan0;
    KinetisEDMAState edma;
    IMXFECState enet;
    KinetisAdcState adc0;
    KinetisAdcState adc1;
    KinetisPdbState pdb0;
    KinetisRngaState rnga;
    KinetisCrcState crc;
    KinetisEwmState ewm;
    KinetisAXBSState axbs;
    KinetisFTFEState ftfe;
    KinetisMPUState mpu;
    KinetisSDHCState sdhc;
    KinetisUSBState usb0;

    MemoryRegion rcm_iomem;
    uint8_t rcm_srs0;
    uint8_t rcm_srs1;

    MemoryRegion smc_iomem;
    uint8_t smc_pmprot;
    uint8_t smc_pmctrl;
    uint8_t smc_vllsctrl;
    uint8_t smc_pmstat;
    bool smc_pmprot_written;

    Clock *sysclk;

    /* Configuration */
    uint32_t flash_size;
    uint32_t sram_u_size;
    char *cpu_type;

    /* SIM Registers */
    uint32_t sim_sopt1;
    uint32_t sim_sopt2;
    uint32_t sim_sdid;
    uint32_t sim_scgc4;
    uint32_t sim_scgc5;
    uint32_t sim_scgc6;
    uint32_t sim_clkdiv1;

    /* WDOG Registers */
    uint16_t wdog_stctrlh;
    uint16_t wdog_tovalh;
    uint16_t wdog_tovall;
    uint16_t wdog_unlock_seq;
    uint16_t wdog_refresh_seq;
    bool wdog_unlocked;

    /* MCG Registers */
    uint8_t mcg_c1;
    uint8_t mcg_c2;
    uint8_t mcg_s;

    /* RTC Registers (0x4003D000) */
    MemoryRegion rtc_iomem;
    uint32_t rtc_tsr;
    uint32_t rtc_tpr;
    uint32_t rtc_tar;
    uint32_t rtc_tcr;
    uint32_t rtc_cr;
    uint32_t rtc_sr;
    uint32_t rtc_lr;
    uint32_t rtc_ier;

    /* LLWU Registers (0x4007C000) */
    MemoryRegion llwu_iomem;
    uint8_t llwu_pe1;
    uint8_t llwu_pe2;
    uint8_t llwu_pe3;
    uint8_t llwu_pe4;
    uint8_t llwu_me;
    uint8_t llwu_f1;
    uint8_t llwu_f2;
    uint8_t llwu_f3;
    uint8_t llwu_filt1;
    uint8_t llwu_filt2;

    /* LPTMR0 Registers (0x40040000) */
    MemoryRegion lptmr_iomem;
    qemu_irq lptmr_irq;
    uint32_t lptmr_csr;
    uint32_t lptmr_psr;
    uint32_t lptmr_cmr;
    uint32_t lptmr_cnr;
};

#endif
