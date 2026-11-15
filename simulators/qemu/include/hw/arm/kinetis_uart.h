/*
 * NXP Kinetis Universal Asynchronous Receiver/Transmitter (UART) Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_KINETIS_UART_H
#define HW_ARM_KINETIS_UART_H

#include "hw/core/sysbus.h"
#include "chardev/char-fe.h"
#include "qom/object.h"

#define TYPE_KINETIS_UART "kinetis-uart"
OBJECT_DECLARE_SIMPLE_TYPE(KinetisUartState, KINETIS_UART)

#define UART_BDH_LBKDIE      (1U << 7)

#define UART_S2_LBKDE        (1U << 2)
#define UART_S2_LBKDIF       (1U << 1)

#define UART_C2_SBK          (1U << 0)

#define UART_MODEM_TXRTSE    (1U << 3)
#define UART_MODEM_TXRTSPOL  (1U << 2)
#define UART_MODEM_RXRTSE    (1U << 1)
#define UART_MODEM_TXCTSE    (1U << 0)

#define KINETIS_UART_RX_FIFO_SIZE 16


struct KinetisUartState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq;
    CharFrontend chr;

    uint8_t bdh;
    uint8_t bdl;
    uint8_t c1;
    uint8_t c2;
    uint8_t s1;
    uint8_t s2;
    uint8_t c3;
    uint8_t d;
    uint8_t c4;
    uint8_t modem;
    bool rts_pin;

    uint8_t rx_fifo[KINETIS_UART_RX_FIFO_SIZE];
    uint32_t rx_head;
    uint32_t rx_tail;
    uint32_t rx_count;

    char *name;
};

#endif
