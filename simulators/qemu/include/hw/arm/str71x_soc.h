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
#define STR71X_EMI_MEM_BASE     0x60000000
#define STR71X_EMI_BANK_SIZE    (16 * 1024 * 1024)
#define STR71X_EMI_BANK_STRIDE  (32 * 1024 * 1024)
#define STR71X_EMI_NUM_BANKS    4
#define STR71X_EMI_MEM_SIZE     STR71X_EMI_BANK_SIZE
#define STR71X_EMI_BOOT_SIZE    (2 * 1024 * 1024)
#define STR71X_EMI_BASE         0x6C000000
#define STR71X_APB1_BASE        0xC0000000
#define STR71X_APB2_BASE        0xE0000000
#define STR71X_EIC_ALIAS_BASE   0xFFFFF800

/* Peripheral counts in STR710RZ / STR710FZ2 silicon (RM0002) */
#define STR71X_NUM_UART         4
#define STR71X_NUM_I2C          2
#define STR71X_NUM_BSPI         2
#define STR71X_NUM_TIM          4
#define STR71X_NUM_IOPORT       3
#define STR71X_NUM_EIC_IRQS     32

/* APB1_CKDIS / APB1_SWRES bitmasks (offset 0x10 / 0x14) */
#define STR71X_APB1_CK_I2C0     (1U << 0)
#define STR71X_APB1_CK_I2C1     (1U << 1)
#define STR71X_APB1_CK_UART0    (1U << 3)
#define STR71X_APB1_CK_UART1    (1U << 4)
#define STR71X_APB1_CK_UART2    (1U << 5)
#define STR71X_APB1_CK_UART3    (1U << 6)
#define STR71X_APB1_CK_USB      (1U << 7)
#define STR71X_APB1_CK_CAN      (1U << 8)
#define STR71X_APB1_CK_BSPI0    (1U << 9)
#define STR71X_APB1_CK_BSPI1    (1U << 10)
#define STR71X_APB1_CK_HDLC     (1U << 13)

/* APB2_CKDIS / APB2_SWRES bitmasks (offset 0x10 / 0x14) */
#define STR71X_APB2_CK_XTI      (1U << 0)
#define STR71X_APB2_CK_IOPORT0  (1U << 2)
#define STR71X_APB2_CK_IOPORT1  (1U << 3)
#define STR71X_APB2_CK_IOPORT2  (1U << 4)
#define STR71X_APB2_CK_ADC      (1U << 6)
#define STR71X_APB2_CK_CKOUT    (1U << 7)
#define STR71X_APB2_CK_TIM0     (1U << 8)
#define STR71X_APB2_CK_TIM1     (1U << 9)
#define STR71X_APB2_CK_TIM2     (1U << 10)
#define STR71X_APB2_CK_TIM3     (1U << 11)
#define STR71X_APB2_CK_RTC      (1U << 12)
#define STR71X_APB2_CK_EIC      (1U << 14)

/* EIC IRQ Channel Assignments (RM0002 Section 5) */
#define STR71X_IRQ_T0TIMI       0
#define STR71X_IRQ_FLASH        1
#define STR71X_IRQ_RCCU         2
#define STR71X_IRQ_RTC          3
#define STR71X_IRQ_WDG          4
#define STR71X_IRQ_XTI          5
#define STR71X_IRQ_USBHP        6
#define STR71X_IRQ_I2C0ITERR    7
#define STR71X_IRQ_I2C1ITERR    8
#define STR71X_IRQ_UART0        9
#define STR71X_IRQ_UART1        10
#define STR71X_IRQ_UART2        11
#define STR71X_IRQ_UART3        12
#define STR71X_IRQ_BSPI0        13
#define STR71X_IRQ_BSPI1        14
#define STR71X_IRQ_I2C0         15
#define STR71X_IRQ_I2C1         16
#define STR71X_IRQ_CAN          17
#define STR71X_IRQ_ADC          18
#define STR71X_IRQ_T1TIMI       19
#define STR71X_IRQ_T2TIMI       20
#define STR71X_IRQ_T3TIMI       21
#define STR71X_IRQ_HDLC         25
#define STR71X_IRQ_USBLP        26
#define STR71X_IRQ_T0TOI        29
#define STR71X_IRQ_T0OC1        30
#define STR71X_IRQ_T0OC2        31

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
    uint16_t crr;
    uint16_t cmr;
    uint16_t msk1;
    uint16_t msk2;
    uint16_t arb1;
    uint16_t arb2;
    uint16_t mcr;
    uint16_t da1;
    uint16_t da2;
    uint16_t db1;
    uint16_t db2;
} CCanIF;

/* Parameterized UART instance (UART0..3) */
typedef struct STR71xUARTState {
    struct STR71xSoCState *soc;
    uint8_t  index;
    CharFrontend chr;
    uint16_t br;
    uint16_t cr;
    uint16_t ier;
    uint16_t sr;
    uint16_t gtr;
    uint16_t tor;
    uint8_t  rx_buf[16];
    uint8_t  rx_head;
    uint8_t  rx_tail;
    uint8_t  rx_count;
    uint8_t  tx_buf[16];
    uint8_t  tx_head;
    uint8_t  tx_tail;
    uint8_t  tx_count;
    QEMUTimer *tx_timer;
    QEMUTimer *rx_timeout_timer;
    bool rx_timeout_expired; /* 8-bit TOR counter reached zero (RM0002 §11.3.3) */
} STR71xUARTState;

/* Parameterized TIM instance (TIM0..3) */
typedef struct STR71xTIMState {
    struct STR71xSoCState *soc;
    uint8_t   index;
    uint16_t  icar;
    uint16_t  icbr;
    uint16_t  cr1;
    uint16_t  cr2;
    uint16_t  sr;
    uint16_t  ocar;
    uint16_t  ocbr;
    QEMUTimer *timer;
    int64_t   epoch_ns;
    uint16_t  epoch_val;
} STR71xTIMState;

/* Parameterized BSPI instance (BSPI0..1) */
typedef struct STR71xBSPIState {
    uint16_t csr1;
    uint16_t csr2;
    uint16_t clk;
    uint16_t rx_fifo[10];
    uint8_t  rx_count;
    uint8_t  rx_head;
    uint8_t  rx_tail;
    uint16_t tx_fifo[10];
    uint8_t  tx_count;
    int      jedec_idx;
    bool     csr2_read_latched;
    VirtualSdSpiState sd_spi;
} STR71xBSPIState;

/* Parameterized I2C instance (I2C0..1) */
typedef struct STR71xI2CState {
    uint16_t cr;
    uint16_t sr1;
    uint16_t sr2;
    uint16_t ccr;
    uint16_t dr;
    uint16_t oar1;
    uint16_t oar2;
    uint16_t eccr;
    bool     sr1_read_latched;
    bool     sr2_read_latched;
} STR71xI2CState;

/* Parameterized IOPORT / GPIO instance (IOPORT0..2) */
typedef struct STR71xIOPortState {
    uint32_t pc0;
    uint32_t pc1;
    uint32_t pc2;
    uint32_t pd;
} STR71xIOPortState;

/* HDLC Controller (APB1 @ 0xC000E000) */
typedef struct STR71xHDLCState {
    uint16_t ccr;
    uint16_t csr;
    uint16_t ier;
    uint16_t isr;
    uint16_t oar;
    uint16_t txr;
    uint16_t rxr;
} STR71xHDLCState;

struct STR71xSoCState {
    SysBusDevice parent_obj;

    ARMCPU cpu;
    bool has_internal_flash;
    MemoryRegion flash;
    MemoryRegion flash_alias;
    MemoryRegion sram;
    MemoryRegion sram_alias;
    MemoryRegion emi_boot_mem;
    MemoryRegion emi_boot_alias;
    MemoryRegion emi_bank_iomem[STR71X_EMI_NUM_BANKS - 1];
    uint8_t     *emi_bank_data[STR71X_EMI_NUM_BANKS - 1];

    MemoryRegion prccu_iomem;
    MemoryRegion emi_iomem;
    MemoryRegion apb1_iomem;
    MemoryRegion apb2_iomem;
    MemoryRegion eic_alias_iomem;

    /* PRCCU @ 0xA0000000 */
    uint32_t bootcr;
    uint32_t rccu_ccr;
    uint32_t rccu_cfr;
    uint32_t rccu_pll1cr;
    uint32_t rccu_per;
    uint32_t rccu_smr;
    uint32_t pcu_mdivr;
    uint32_t pcu_pdivr;
    uint32_t pcu_rstr;
    uint32_t pcu_pll2cr;
    uint32_t pcu_pwrcr;
    bool standby_pending;
    QEMUTimer *pcu_wren_timer;
    QEMUTimer *pll2_lock_timer;

    /* APB Bridge Clock Gating & Software Reset Registers (@ +0x10 / +0x14) */
    uint32_t apb1_ckdis;
    uint32_t apb1_swres;
    uint32_t apb2_ckdis;
    uint32_t apb2_swres;

    /* Multi-instance Peripherals */
    STR71xIOPortState ioport[STR71X_NUM_IOPORT];
    STR71xUARTState   uart[STR71X_NUM_UART];
    STR71xTIMState    tim[STR71X_NUM_TIM];
    STR71xBSPIState   bspi[STR71X_NUM_BSPI];
    STR71xI2CState    i2c[STR71X_NUM_I2C];
    STR71xHDLCState   hdlc;
    uint8_t           hdlc_ram[0x800];

    /* EIC & XTI */
    uint32_t eic_icr;
    uint32_t eic_cicr;
    uint32_t eic_cipr;
    uint32_t eic_ivr;
    uint32_t eic_fir;
    uint32_t eic_ier;
    uint32_t eic_ipr;
    uint32_t eic_sir[STR71X_NUM_EIC_IRQS];
    uint8_t  eic_prio_stack[16];
    uint8_t  eic_cicr_stack[16];
    uint8_t  eic_sp;
    bool     eic_nirq_asserted;
    bool     ivr_read_since_pending;
    uint8_t  xti_sr;
    uint8_t  xti_ctrl;
    uint8_t  xti_stop_seq;
    uint16_t xti_mr;
    uint16_t xti_tr;
    uint16_t xti_pr;
    uint16_t xti_pin_state;
    qemu_irq irq;
    qemu_irq fiq;

    /* Bosch C_CAN */
    uint16_t can_cr;
    uint16_t can_sr;
    uint16_t can_err;
    uint16_t can_btr;
    uint16_t can_idr;
    uint16_t can_testr;
    uint16_t can_brpe;
    CCanIF   can_if[2];
    CCanMsgObj can_msg_ram[32];

    /* USB @ 0xC0008800 (regs) & 0xC0008000 (packet RAM 512B) */
    uint16_t usb_cntr;
    uint16_t usb_istr;
    uint16_t usb_fnr;
    uint16_t usb_daddr;
    uint16_t usb_btable;
    uint16_t usb_epr[16];
    uint16_t usb_packet_ram[256];

    /* RTC @ 0xE000D000 */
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

    /* EMI @ 0x6C000000 */
    uint16_t emi_bcon[4];

    /* CKOUT @ 0xE0008000 */
    uint32_t ckout_ctrl;

    /* WDG @ 0xE000E000 */
    uint16_t wdg_cr;
    uint16_t wdg_pr;
    uint16_t wdg_vr;
    uint16_t wdg_cnt;
    uint16_t wdg_sr;
    uint16_t wdg_mr;
    uint16_t wdg_kr;
    bool     wdg_armed;
    QEMUTimer *wdg_timer;
    int64_t  wdg_epoch_ns;
    uint16_t wdg_epoch_cnt;

    /* ADC @ 0xE0007000 */
    uint16_t adc_csr;
    uint16_t adc_cpr;
    uint16_t adc_data0;
    uint16_t adc_data1;
    uint16_t adc_data2;
    uint16_t adc_data3;
    QEMUTimer *adc_timer;
    uint8_t  adc_rr_ch;

    /* Bank 1 Data Flash (16 KB @ 0x400C0000) & Flash Controller (@ 0x40100000) */
    MemoryRegion dflash;
    MemoryRegion flash_regs;
    uint32_t flash_cr0;
    uint32_t flash_cr1;
    uint32_t flash_dr0;
    uint32_t flash_dr1;
    uint32_t flash_ar;
    uint32_t flash_er;
    uint32_t flash_nvwpr0;
    uint32_t flash_nvwpr1;
    uint32_t flash_nvapr0;
    uint32_t flash_nvapr1;
    uint8_t *dflash_data;
    const char *nvm_backing_path;
    uint32_t nvm_write_op_count;
    uint32_t nvm_fault_write_n;
    uint32_t nvm_fault_tear_bytes;
};

#endif
