/*
 * Microchip SAM D5x / E5x SERCOM UART Controller Model for QEMU
 *
 * Based on Antmicro Renode SAMD5_UART.cs implementation.
 * Production-hardened with 4 vector IRQ lines and VMStateDescription.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD5_UART_H
#define HW_ARM_SAMD5_UART_H

#include "hw/core/sysbus.h"
#include "chardev/char-fe.h"
#include "qom/object.h"

#define TYPE_SAMD5_UART "samd5-uart"
OBJECT_DECLARE_SIMPLE_TYPE(SAMD5UARTState, SAMD5_UART)

#define SAMD5_UART_FIFO_SIZE 128

struct SAMD5UARTState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq[4]; /* 0: DRE, 1: TXC, 2: RXC/RXS, 3: ERROR */
    CharFrontend chr;

    uint32_t ctrla;
    uint32_t ctrlb;
    uint32_t ctrlc;
    uint16_t baud;
    uint8_t  rxpl;
    uint8_t  inten;
    uint8_t  intflag;
    uint16_t status;
    uint32_t syncbusy;
    uint8_t  dbgctrl;

    uint8_t  rx_fifo[SAMD5_UART_FIFO_SIZE];
    uint32_t rx_head;
    uint32_t rx_tail;
    uint32_t rx_count;

    char *name;
};

#endif /* HW_ARM_SAMD5_UART_H */
