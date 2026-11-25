/*
 * STMicroelectronics STR71x SoC Model Header
 *
 * Copyright (c) 2026 Francisco Betancourt
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_ARM_STR71X_SOC_H
#define HW_ARM_STR71X_SOC_H

#include "qemu/osdep.h"
#include "hw/core/sysbus.h"
#include "hw/arm/virtual_sd_spi.h"
#include "target/arm/cpu.h"
#include "chardev/char-fe.h"
#include "qom/object.h"

#include "qemu/timer.h"

#define TYPE_STR71X_SOC "str71x-soc"
OBJECT_DECLARE_SIMPLE_TYPE(STR71xSoCState, STR71X_SOC)

#define STR71X_FLASH_BASE       0x40000000
#define STR71X_FLASH_BOOT_BASE  0x00000000
#define STR71X_FLASH_SIZE       (256 * 1024)

#define STR71X_SRAM_BASE        0x20000000
#define STR71X_SRAM_SIZE        (64 * 1024)

#define STR71X_PRCCU_BASE       0xA0000000
#define STR71X_APB1_BASE        0xC0000000
#define STR71X_APB2_BASE        0xE0000000
#define STR71X_EIC_ALIAS_BASE   0xFFFFF800

/* Bosch C_CAN Message Object definition */
typedef struct {
    uint32_t id;         /* 11-bit standard or 29-bit extended ID */
    uint32_t mask;       /* Acceptance mask */
    uint16_t mcr;        /* Message Control: DLC[3:0], EoB, TxRqst, RmtEn, RxIE, TxIE, IntPnd, NewDat */
    uint8_t  data[8];    /* Data bytes */
    bool     valid;      /* MsgVal bit in Arb2 */
    bool     xtd;        /* Extended identifier flag */
    bool     dir;        /* Direction: 1 = TX, 0 = RX */
} CCanMsgObj;

/* Bosch C_CAN Interface Register Set (IF1 and IF2) */
typedef struct {
    uint16_t crr;        /* Command Request: Busy, MsgNum[5:0] */
    uint16_t cmr;        /* Command Mask: WR/RD, Mask, Arb, Control, ClrIntPnd, TxRqst/NewDat, DataA, DataB */
    uint16_t msk1;       /* Mask 1 (bits 15-0) */
    uint16_t msk2;       /* Mask 2 (bits 28-16, MDir, MXtd) */
    uint16_t arb1;       /* Arb 1 (bits 15-0) */
    uint16_t arb2;       /* Arb 2 (bits 28-16, Dir, Xtd, MsgVal) */
    uint16_t mcr;        /* Message Control */
    uint16_t da1;        /* Data A1 (bytes 0, 1) */
    uint16_t da2;        /* Data A2 (bytes 2, 3) */
    uint16_t db1;        /* Data B1 (bytes 4, 5) */
    uint16_t db2;        /* Data B2 (bytes 6, 7) */
} CCanIF;

struct STR71xSoCState {
    SysBusDevice parent_obj;

    ARMCPU cpu;
    MemoryRegion flash;
    MemoryRegion flash_alias;
    MemoryRegion sram;

    MemoryRegion prccu_iomem;
    MemoryRegion apb1_iomem;
    MemoryRegion apb2_iomem;
    MemoryRegion eic_alias_iomem;

    CharFrontend chr_uart0;

    /* PRCCU @ 0xA0000000 */
    uint32_t bootcr;
    uint32_t rccu_ccr;
    uint32_t rccu_cfr;
    uint32_t rccu_pll1cr;
    uint32_t rccu_per;
    uint32_t rccu_smr;
    uint32_t pcu_pdivr;
    uint32_t pcu_pwrcr;

    /* APB Bridge Clock Gating Registers */
    uint32_t apb1_ckdis; /* @ 0xC0000000 */
    uint32_t apb2_ckdis; /* @ 0xE0000000 (Bit 0: TIM0) */

    /* IOPORT0 (GPIO) */
    uint32_t ioport0_pc0;
    uint32_t ioport0_pc1;
    uint32_t ioport0_pc2;
    uint32_t ioport0_pd;

    /* UART0 */
    uint16_t uart0_br;
    uint16_t uart0_cr;
    uint16_t uart0_ier;
    uint16_t uart0_sr;
    uint8_t  uart0_rx_buf[64];
    uint8_t  uart0_rx_head;
    uint8_t  uart0_rx_tail;

    /* TIM0 */
    uint16_t tim0_cr1;
    uint16_t tim0_cr2;
    uint16_t tim0_sr;
    uint16_t tim0_cntr;
    uint16_t tim0_ocar;
    uint16_t tim0_ocbr;
    QEMUTimer *tim0_timer;
    int64_t  tim0_epoch_ns;
    uint16_t tim0_epoch_val;

    /* EIC & XTI */
    uint32_t eic_icr;
    uint32_t eic_cicr;
    uint32_t eic_cipr;
    uint32_t eic_ivr;
    uint32_t eic_fir;
    uint32_t eic_ier;
    uint32_t eic_ipr;
    uint32_t eic_sir[32];
    uint8_t  xti_sr;
    qemu_irq irq;

    /* BSPI0 (10-word TX/RX FIFOs) */
    uint16_t bspi0_csr1;
    uint16_t bspi0_csr2;
    uint16_t bspi0_clk;
    uint16_t bspi0_rx_fifo[10];
    uint8_t  bspi0_rx_count;
    uint8_t  bspi0_rx_head;
    uint8_t  bspi0_rx_tail;
    uint16_t bspi0_tx_fifo[10];
    uint8_t  bspi0_tx_count;
    int      bspi0_jedec_idx;
    bool     bspi0_csr2_read_latched;
    VirtualSdSpiState bspi0_sd_spi;

    /* I2C0 */
    uint16_t i2c0_cr;
    uint16_t i2c0_sr1;
    uint16_t i2c0_sr2;
    uint16_t i2c0_ccr;
    uint16_t i2c0_dr;

    /* Bosch C_CAN */
    uint16_t can_cr;
    uint16_t can_sr;
    uint16_t can_err;
    uint16_t can_btr;
    uint16_t can_testr;
    uint16_t can_brpe;
    CCanIF   can_if[2];          /* IF1 (index 0) and IF2 (index 1) */
    CCanMsgObj can_msg_ram[32];   /* 32 Internal Message Objects */

    /* USB @ 0xC0008800 */
    uint16_t usb_cntr;
    uint16_t usb_istr;
    uint16_t usb_fnr;
    uint16_t usb_daddr;
    uint16_t usb_btable;
    uint16_t usb_epr[8];

    /* RTC @ 0xE0006000 */
    uint16_t rtc_crh;
    uint16_t rtc_crl;
    uint16_t rtc_prlh;
    uint16_t rtc_prll;
    uint16_t rtc_divh;
    uint16_t rtc_divl;
    uint16_t rtc_cnth;
    uint16_t rtc_cntl;
    uint16_t rtc_alrh;
    uint16_t rtc_alrl;
    QEMUTimer *rtc_timer;
    int64_t  rtc_epoch_ns;
    uint32_t rtc_epoch_cnt;

    /* WDG @ 0xE0007000 */
    uint16_t wdg_cr;
    uint16_t wdg_pr;
    uint16_t wdg_vr;
    uint16_t wdg_cnt;
    uint16_t wdg_sr;

    /* ADC @ 0xE000B000 */
    uint16_t adc_csr;
    uint16_t adc_cpr;
    uint16_t adc_data0;
    uint16_t adc_data1;
    uint16_t adc_data2;
    uint16_t adc_data3;

    /* Bank 1 Data Flash (16 KB @ 0x400C0000) & Flash Controller (@ 0x40100000) */
    MemoryRegion dflash;
    MemoryRegion flash_regs;
    uint32_t flash_cr0;
    uint32_t flash_cr1;
    uint32_t flash_dr0;
    uint32_t flash_dr1;
    uint32_t flash_ar;
    uint32_t flash_er;
    uint8_t *dflash_data;
    const char *nvm_backing_path;
    uint32_t nvm_write_op_count;
    uint32_t nvm_fault_write_n;
    uint32_t nvm_fault_tear_bytes;
};

#endif

