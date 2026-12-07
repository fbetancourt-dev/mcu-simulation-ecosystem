/*
 * Microchip SAM UART / USART Controller Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAM_UART_H
#define HW_ARM_SAM_UART_H

#include "hw/core/sysbus.h"
#include "chardev/char-fe.h"
#include "qom/object.h"

#define TYPE_SAM_UART "sam-uart"
OBJECT_DECLARE_SIMPLE_TYPE(SamUartState, SAM_UART)

/* USART Mode Register (US_MR) Mode Definitions */
#define US_MR_MODE_MASK      0x0F
#define US_MR_MODE_NORMAL    0x00
#define US_MR_MODE_RS485     0x01
#define US_MR_MODE_LIN_MSTR  0x0A
#define US_MR_MODE_LIN_SLV   0x0B

/* Control Register (US_CR) RTS & LIN Control */
#define US_CR_LINABT         (1U << 12)
#define US_CR_LINWKUP        (1U << 13)
#define US_CR_RTSEN          (1U << 18)
#define US_CR_RTSDIS         (1U << 19)

/* Channel Status Register (US_CSR) Status Images */
#define US_CSR_RTS_IMAGE     (1U << 22)
#define US_CSR_LINBK         (1U << 13)
#define US_CSR_LINID         (1U << 14)
#define US_CSR_LINTC         (1U << 15)

struct SamUartState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;
    CharFrontend chr;

    uint32_t cr;   /* Control Register */
    uint32_t mr;   /* Mode Register */
    uint32_t ier;  /* Interrupt Enable Register */
    uint32_t idr;  /* Interrupt Disable Register */
    uint32_t imr;  /* Interrupt Mask Register */
    uint32_t csr;  /* Channel Status Register */
    uint32_t rhr;  /* Receiver Holding Register */
    uint32_t thr;  /* Transmitter Holding Register */
    uint32_t brgr; /* Baud Rate Generator Register */
    uint32_t rtor; /* Receiver Time-out / UART_CMPR */
    uint32_t ttgr; /* Transmitter Timeguard */
    uint32_t fidi; /* FI DI Ratio */
    uint32_t if_reg; /* IrDA Filter */
    uint32_t man;    /* Manchester Configuration */
    uint32_t linmr;  /* LIN Mode Register */
    uint32_t linir;  /* LIN Identifier Register */
    uint32_t linbrr; /* LIN Baud Rate Register */
    uint32_t wpmr; /* Write Protection Mode Register */
    uint32_t wpsr; /* Write Protection Status Register */

    bool rx_data_valid;
    bool rts_level; /* RS-485 Driver Enable (DE) / RTS physical pin level */
    bool is_usart;
    char *name;
};

#endif

