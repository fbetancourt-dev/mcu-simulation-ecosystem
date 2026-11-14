/*
 * Renesas RX66N Microcontroller Definition
 *
 * Hardware Manual: RX66N Group User's Manual: Hardware (R01UH0852EJ)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_RX_RX66N_H
#define HW_RX_RX66N_H

#include "hw/core/sysbus.h"
#include "target/rx/cpu.h"
#include "hw/intc/rx_icu.h"
#include "hw/timer/renesas_tmr.h"
#include "hw/timer/renesas_cmt.h"
#include "hw/char/renesas_sci.h"
#include "hw/rx/rx_port.h"
#include "hw/rx/rx_dmaca.h"
#include "hw/timer/rx_mtu3.h"
#include "hw/rx/rx_edmac.h"
#include "hw/rx/rx_analog.h"
#include "hw/rx/rx_elc.h"
#include "hw/rx/rx_dtc.h"
#include "hw/rx/rx_usbf.h"
#include "hw/rx/rx_mpu.h"
#include "hw/rx/rx_faci.h"
#include "qom/object.h"

#define TYPE_RX66N_MCU "rx66n-mcu"
OBJECT_DECLARE_TYPE(RX66NState, RX66NClass, RX66N_MCU)

#define TYPE_R5F566ND_MCU "r5f566nd-mcu"

#define RX66N_WDT_BASE 0x00088020
#define RX66N_WDT_SIZE 0x10
#define RX66N_IWDT_BASE 0x00088030
#define RX66N_IWDT_SIZE 0x10

#define RX66N_NR_TMR 2
#define RX66N_NR_CMT 2
#define RX66N_NR_SCI 12

struct RX66NState {
    DeviceState parent_obj;

    RXCPU cpu;
    RXICUState icu;
    RTMRState tmr[RX66N_NR_TMR];
    RCMTState cmt[RX66N_NR_CMT];
    RSCIState sci[RX66N_NR_SCI];
    RXPortState port;
    RxDMACAState dmaca;
    RxMTU3State mtu3;
    RxPOE3State poe3;
    RxEDMACState edmac;
    RxDACState dac;
    RxS12ADState s12ad;
    RxELCState elc;
    RxDTCState dtc;
    RxUSBFState usbf;
    RXMPUState mpu;
    RXFACIState faci;


    MemoryRegion *sysmem;
    MemoryRegion iram;
    MemoryRegion d_flash;
    MemoryRegion c_flash;
    MemoryRegion system_iomem;
    MemoryRegion wdt_iomem;
    MemoryRegion iwdt_iomem;

    uint32_t mstpcra;
    uint32_t mstpcrb;
    uint32_t mstpcrc;
    uint32_t mstpcrd;
    uint16_t prcr;

    uint16_t wdt_wdtcr;
    uint8_t  wdt_wdtrr_step;
    uint16_t wdt_wdtsr;

    uint16_t iwdt_iwdtcr;
    uint8_t  iwdt_iwdtrr_step;
    uint16_t iwdt_iwdtsr;
    uint8_t  iwdt_iwdtrcr;
    uint16_t iwdt_iwdtdcsr;

    uint64_t xtal_freq_hz;
    uint64_t pclk_freq_hz;
};

struct RX66NClass {
    DeviceClass parent_class;
    const char *name;
    uint64_t ram_size;
    uint64_t rom_flash_size;
    uint64_t data_flash_size;
};

#endif
