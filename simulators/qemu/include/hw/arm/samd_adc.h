/*
 * Microchip SAMD Analog-to-Digital Converter (ADC) Model for QEMU
 *
 * Implements ADC v1 (ATSAMD20, 12-bit, single instance)
 * and Dual ADC v2 (ATSAMD51, ADC0 & ADC1, 1 MSPS, 12-bit up to 16-bit oversampled).
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#ifndef HW_ARM_SAMD_ADC_H
#define HW_ARM_SAMD_ADC_H

#include "hw/core/sysbus.h"
#include "qom/object.h"

#define TYPE_SAMD_ADC "samd-adc"
OBJECT_DECLARE_SIMPLE_TYPE(SAMDAdcState, SAMD_ADC)

struct SAMDAdcState {
    /*< private >*/
    SysBusDevice parent_obj;

    /*< public >*/
    MemoryRegion iomem;
    qemu_irq irq[2]; /* v1: irq[0]; v2: 0=OTHER, 1=RESRDY */
    qemu_irq resrdy_event_out;

    uint16_t ctrla;
    uint8_t  evctrl;
    uint8_t  dbgctrl;
    uint32_t inputctrl;
    uint16_t ctrlb;
    uint8_t  refctrl;
    uint8_t  avgctrl;
    uint8_t  sampctrl;
    uint8_t  winmode;
    uint16_t winlt;
    uint16_t winut;
    uint8_t  swtrig;
    uint8_t  inten;
    uint8_t  intflag;
    uint8_t  status;
    uint32_t syncbusy;
    uint16_t result;
    uint16_t calib;
    uint16_t gaincorr;
    uint16_t offsetcorr;

    /* Test/Simulation inject registers */
    uint16_t analog_input_mv;
    bool is_v2;
    bool result_unread;
};

void samd_adc_start_conversion(SAMDAdcState *s);

#endif /* HW_ARM_SAMD_ADC_H */
