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
#include "target/arm/cpu.h"
#include "chardev/char-fe.h"
#include "qom/object.h"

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

    /* PRCCU */
    uint32_t bootcr;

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

    /* EIC */
    uint32_t eic_icr;
    uint32_t eic_ier;
    uint32_t eic_ipr;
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

    /* I2C0 */
    uint16_t i2c0_dr;

    /* CAN */
    uint16_t can_cr;
    uint16_t can_testr;

    /* USB */
    uint16_t usb_cntr;
};

#endif
