/*
 * Microchip SAMD Unified SERCOM Controller Model for QEMU
 *
 * Supports USART, SPI Master/Slave, and I2C Master modes.
 * Compatible with both ATSAMD20 (Cortex-M0+) and ATSAMD51 (Cortex-M4F).
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD_SERCOM_H
#define HW_ARM_SAMD_SERCOM_H

#include "hw/core/sysbus.h"
#include "chardev/char-fe.h"
#include "hw/ssi/ssi.h"
#include "hw/arm/virtual_sd_spi.h"
#include "qom/object.h"

#define TYPE_SAMD_SERCOM "samd-sercom"
OBJECT_DECLARE_SIMPLE_TYPE(SAMDSercomState, SAMD_SERCOM)

#define SAMD_SERCOM_FIFO_SIZE 128

/* Modes */
#define SERCOM_MODE_USART_EXT 0x0
#define SERCOM_MODE_USART_INT 0x1
#define SERCOM_MODE_SPI_SLAVE 0x2
#define SERCOM_MODE_SPI_MASTER 0x3
#define SERCOM_MODE_I2C_SLAVE 0x4
#define SERCOM_MODE_I2C_MASTER 0x5

/* Register Offsets */
#define SERCOM_CTRLA     0x00
#define SERCOM_CTRLB     0x04
#define SERCOM_CTRLC     0x08
#define SERCOM_BAUD      0x0C
#define SERCOM_INTENCLR  0x14
#define SERCOM_INTENSET  0x16
#define SERCOM_INTFLAG   0x18
#define SERCOM_STATUS    0x1A
#define SERCOM_SYNCBUSY  0x1C
#define SERCOM_ADDR      0x24
#define SERCOM_DATA      0x28
#define SERCOM_DBGCTRL   0x30

/* CTRLA Bits */
#define SERCOM_CTRLA_SWRST   (1U << 0)
#define SERCOM_CTRLA_ENABLE  (1U << 1)
#define SERCOM_CTRLA_MODE_SHIFT 2
#define SERCOM_CTRLA_MODE_MASK  (7U << 2)

/* CTRLB Bits */
#define SERCOM_CTRLB_TXEN    (1U << 16)
#define SERCOM_CTRLB_RXEN    (1U << 17)

/* INTFLAG Bits (USART & SPI) */
#define SERCOM_INT_DRE       (1U << 0)
#define SERCOM_INT_TXC       (1U << 1)
#define SERCOM_INT_RXC       (1U << 2)
#define SERCOM_INT_SSL       (1U << 3)
#define SERCOM_INT_ERROR     (1U << 7)

/* INTFLAG Bits (I2C Master) */
#define SERCOM_I2C_INT_MB    (1U << 0)
#define SERCOM_I2C_INT_SB    (1U << 1)

/* I2C STATUS Bus States */
#define I2C_BUSSTATE_UNKNOWN 0x00
#define I2C_BUSSTATE_IDLE    0x01
#define I2C_BUSSTATE_OWNER   0x02
#define I2C_BUSSTATE_BUSY    0x03

struct SAMDSercomState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq[4]; /* 4 vector IRQs on SAMD51; irq[0] is shared on SAMD20 */
    qemu_irq dma_rx_trig;
    qemu_irq dma_tx_trig;

    CharFrontend chr;
    SSIBus *ssi;

    /* Registers */
    uint32_t ctrla;
    uint32_t ctrlb;
    uint32_t ctrlc;
    uint32_t baud;
    uint8_t  inten;
    uint8_t  intflag;
    uint16_t status;
    uint32_t syncbusy;
    uint32_t addr;
    uint32_t data;
    uint8_t  dbgctrl;

    /* Internal buffers / FIFO */
    uint8_t  rx_fifo[SAMD_SERCOM_FIFO_SIZE];
    uint32_t rx_head;
    uint32_t rx_tail;
    uint32_t rx_count;

    /* SPI loopback and shift registers */
    uint32_t spi_shift_reg;

    /* Configuration flags */
    bool is_samd51;
    bool spi_loopback_enabled;
    VirtualSdSpiState sd_spi;
};

#endif /* HW_ARM_SAMD_SERCOM_H */
