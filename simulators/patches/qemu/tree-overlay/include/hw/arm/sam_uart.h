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

    bool rx_data_valid;
    char *name;
};

#endif
