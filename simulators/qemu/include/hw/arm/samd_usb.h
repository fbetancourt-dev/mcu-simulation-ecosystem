/*
 * Microchip SAMD USB Full-Speed Controller (Device Mode) Model for QEMU
 *
 * Implements ATSAMD51 USB Full-Speed Device Controller (Base 0x41000000)
 * with in-SRAM descriptor tables (DESCADD), 8 endpoints, EP0 SETUP DMA,
 * sub-word byte lanes, bus reset simulation, and 4 discrete vector IRQs (NVIC 80..83).
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD_USB_H
#define HW_ARM_SAMD_USB_H

#include "hw/core/sysbus.h"
#include "system/dma.h"
#include "qom/object.h"

#define TYPE_SAMD_USB "samd-usb"
OBJECT_DECLARE_SIMPLE_TYPE(SAMDUsbState, SAMD_USB)

#define SAMD_USB_MAX_ENDPOINTS 8

typedef struct SAMDUsbEndpoint {
    uint8_t epcfg;
    uint8_t epstatus;
    uint8_t epintflag;
    uint8_t epinten;
} SAMDUsbEndpoint;

struct SAMDUsbState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    AddressSpace *dma_as;

    /* 4 discrete IRQs: 0=OTHER, 1=SOF, 2=TRCPT0, 3=TRCPT1 */
    qemu_irq irq[4];

    uint8_t  ctrla;
    uint8_t  syncbusy;
    uint8_t  qosctrl;
    uint16_t ctrlb;
    uint8_t  dadd;
    uint8_t  status;
    uint8_t  fsmstatus;
    uint16_t fnum;
    uint16_t inten;
    uint16_t intflag;
    uint32_t descadd;
    uint16_t padcal;

    SAMDUsbEndpoint ep[SAMD_USB_MAX_ENDPOINTS];
};

/* Injects an 8-byte SETUP packet into EP0 Bank 0 with strict DMA validation */
bool samd_usb_inject_setup(SAMDUsbState *s, const uint8_t *packet, size_t len);

/* Simulates the hardware end-of-reset sequence (SE0 >= 10ms released) */
void samd_usb_bus_reset(SAMDUsbState *s);

#endif /* HW_ARM_SAMD_USB_H */
