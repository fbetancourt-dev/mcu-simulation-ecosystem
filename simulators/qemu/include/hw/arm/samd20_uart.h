/*
 * Microchip SAM D20 SERCOM UART Controller Model for QEMU
 *
 * Based on Antmicro Renode SAMD20_UART.cs implementation.
 * Production-hardened with VMStateDescription and strict register contract.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD20_UART_H
#define HW_ARM_SAMD20_UART_H

#include "hw/core/sysbus.h"
#include "chardev/char-fe.h"
#include "qom/object.h"

#define TYPE_SAMD20_UART "samd20-uart"
OBJECT_DECLARE_SIMPLE_TYPE(SAMD20UARTState, SAMD20_UART)

#define SAMD20_UART_FIFO_SIZE 128

struct SAMD20UARTState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;
    CharFrontend chr;

    uint32_t ctrla;
    uint32_t ctrlb;
    uint32_t dbgctrl;
    uint16_t baud;
    uint8_t  inten;
    uint8_t  intflag;
    uint16_t status;

    uint8_t  rx_fifo[SAMD20_UART_FIFO_SIZE];
    uint32_t rx_head;
    uint32_t rx_tail;
    uint32_t rx_count;

    char *name;
};

#endif /* HW_ARM_SAMD20_UART_H */
