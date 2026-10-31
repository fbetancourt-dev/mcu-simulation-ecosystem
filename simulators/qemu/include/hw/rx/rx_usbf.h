/*
 * Renesas RX66N USB 2.0 Full-Speed Module (USBF / USB0)
 *
 * Hardware Manual: RX66N Group User's Manual: Hardware (R01UH0852EJ)
 * Chapter 39: USB 2.0 Full-Speed Module (USB)
 *
 * Base Address: 0x000A0000
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_RX_RX_USBF_H
#define HW_RX_RX_USBF_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_RX_USBF "rx-usbf"
OBJECT_DECLARE_SIMPLE_TYPE(RxUSBFState, RX_USBF)

/* USB0 Register Offsets (16-bit granularity) */
#define USB_SYSCFG      0x0000  /* System Configuration */
#define USB_SYSSTS0     0x0004  /* System Status 0 */
#define USB_DVSTCTR0    0x0008  /* Device State Control 0 */
#define USB_CFIFOSEL    0x0020  /* CFIFO Port Select */
#define USB_CFIFOCTR    0x0022  /* CFIFO Port Control */
#define USB_CFIFO       0x0014  /* CFIFO Port Register (16-bit) */
#define USB_D0FIFOSEL   0x0028  /* D0FIFO Port Select */
#define USB_D0FIFOCTR   0x002A  /* D0FIFO Port Control */
#define USB_D0FIFO      0x0018  /* D0FIFO Port Register */
#define USB_D1FIFOSEL   0x002C  /* D1FIFO Port Select */
#define USB_D1FIFOCTR   0x002E  /* D1FIFO Port Control */
#define USB_D1FIFO      0x001C  /* D1FIFO Port Register */
#define USB_INTENB0     0x0030  /* Interrupt Enable 0 */
#define USB_INTSTS0     0x0040  /* Interrupt Status 0 */
#define USB_BRDYENB     0x0036  /* Buffer Ready Interrupt Enable */
#define USB_BRDYSTS     0x0046  /* Buffer Ready Interrupt Status */
#define USB_NRDYENB     0x0038  /* Buffer Not Ready Interrupt Enable */
#define USB_NRDYSTS     0x0048  /* Buffer Not Ready Interrupt Status */
#define USB_BEMPENB     0x003A  /* Buffer Empty Interrupt Enable */
#define USB_BEMPSTS     0x004A  /* Buffer Empty Interrupt Status */

/* Control Pipe & Endpoint 0 Registers */
#define USB_DCPCFG      0x005C  /* DCP Configuration */
#define USB_DCPMAXP     0x005E  /* DCP Max Packet Size */
#define USB_DCPCTR      0x0060  /* DCP Control Register */

/* Auxiliary Pipes 1-9 Registers */
#define USB_PIPESEL     0x0064  /* Pipe Window Select */
#define USB_PIPECFG     0x0068  /* Selected Pipe Configuration */
#define USB_PIPEMAXP    0x006C  /* Selected Pipe Max Packet Size */
#define USB_PIPEPERI    0x006E  /* Selected Pipe Cycle */
#define USB_PIPE1CTR    0x0070  /* Pipe 1 Control */
#define USB_PIPE2CTR    0x0072  /* Pipe 2 Control */
#define USB_PIPE3CTR    0x0074  /* Pipe 3 Control */
#define USB_PIPE4CTR    0x0076  /* Pipe 4 Control */
#define USB_PIPE5CTR    0x0078  /* Pipe 5 Control */
#define USB_PIPE6CTR    0x007A  /* Pipe 6 Control */
#define USB_PIPE7CTR    0x007C  /* Pipe 7 Control */
#define USB_PIPE8CTR    0x007E  /* Pipe 8 Control */
#define USB_PIPE9CTR    0x0080  /* Pipe 9 Control */

/* Device Status & Setup Registers */
#define USB_USBADDR     0x000A  /* USB Address */
#define USB_USBREQ      0x0054  /* USB Request Type & Request */
#define USB_USBVAL      0x0056  /* USB Value (wValue) */
#define USB_USBINDX     0x0058  /* USB Index (wIndex) */
#define USB_USBLENG     0x005A  /* USB Length (wLength) */

/* FIFO Buffer Capacities */
#define USB_DCP_FIFO_SIZE       64
#define USB_PIPE_MAX            10      /* Pipe 0 (DCP) + Pipes 1-9 */
#define USB_PIPE_FIFO_MAX_SIZE  256

/* Pipe Transfer Types */
#define USB_TYP_NONE            0x00
#define USB_TYP_BULK            0x01
#define USB_TYP_INT             0x02
#define USB_TYP_ISO             0x03

/* Pipe Capabilities Structure (Hardware Fixed) */
typedef struct {
    uint8_t pipe_num;
    uint8_t allowed_types_mask; /* Bit 1: Bulk, Bit 2: Interrupt, Bit 3: Isochronous */
    uint16_t max_capacity;      /* Max hardware packet buffer capacity in bytes */
    bool double_buffer_allowed;
} RxUSBFPipeCap;

/* State for each Pipe */
typedef struct {
    uint16_t cfg;
    uint16_t maxp;
    uint16_t peri;
    uint16_t ctr;
    uint8_t fifo[USB_PIPE_FIFO_MAX_SIZE];
    uint16_t fifo_head;
    uint16_t fifo_tail;
    uint16_t fifo_count;
} RxUSBFPipe;

struct RxUSBFState {
    SysBusDevice parent_obj;

    MemoryRegion mmio;
    qemu_irq irq;

    /* Registers */
    uint16_t syscfg;
    uint16_t syssts0;
    uint16_t dvstctr0;
    uint16_t cfifosel;
    uint16_t cfifoctr;
    uint16_t d0fifosel;
    uint16_t d0fifoctr;
    uint16_t d1fifosel;
    uint16_t d1fifoctr;
    uint16_t intenb0;
    uint16_t intsts0;
    uint16_t brdyenb;
    uint16_t brdysts;
    uint16_t nrdyenb;
    uint16_t nrdysts;
    uint16_t bempenb;
    uint16_t bempsts;
    uint16_t usbaddr;

    /* Control Pipe & Setup */
    uint16_t dcpcfg;
    uint16_t dcpmaxp;
    uint16_t dcpctr;
    uint16_t usbreq;
    uint16_t usbval;
    uint16_t usbindx;
    uint16_t usbleng;

    /* Pipe Selection Window */
    uint16_t pipesel;

    /* Pipes 0 through 9 (0 = DCP) */
    RxUSBFPipe pipes[USB_PIPE_MAX];
};

#endif
