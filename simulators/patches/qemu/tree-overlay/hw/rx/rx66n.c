/*
 * Renesas RX66N Microcontroller Model
 *
 * Datasheet: RX66N Group User's Manual: Hardware (R01UH0852EJ)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/arm/virtual_sd_spi.h"
#include "qemu/log.h"
#include "qapi/error.h"
#include "qemu/error-report.h"
#include "qemu/units.h"
#include "hw/rx/rx66n.h"
#include "hw/core/loader.h"
#include "hw/core/sysbus.h"
#include "hw/core/qdev-properties.h"
#include "system/system.h"
#include "qobject/qlist.h"
#include "qom/object.h"

#define RX66N_IRAM_BASE     0x00000000
#define RX66N_DFLASH_BASE   0x00100000
#define RX66N_CFLASH_BASE   0xffe00000  /* 2 MB Flash */
#define RX66N_PORT_BASE     0x0008c000

#define RX66N_ICU_BASE  0x00087000
#define RX66N_TMR_BASE  0x00088200
#define RX66N_CMT_BASE  0x00088000
#define RX66N_SCI_BASE  0x00088240
#define RX66N_DMACA_BASE 0x00082000
#define RX66N_MTU3_BASE  0x00088600
#define RX66N_POE3_BASE  0x0008c4c0
#define RX66N_EDMAC_BASE 0x000c0000
#define RX66N_DAC_BASE   0x000880c0
#define RX66N_S12AD_BASE 0x00089000
#define RX66N_ELC_BASE   0x0008b100
#define RX66N_DTC_BASE   0x00082400
#define RX66N_USB0_BASE  0x000a0000
#define RX66N_MPU_BASE   0x00086400
#define RX66N_FACI_BASE  0x007e0000


#define RX66N_TMR_IRQ   174
#define RX66N_CMT_IRQ   28
#define RX66N_SCI_IRQ   214
#define RX66N_DMACA_IRQ 198
#define RX66N_EDMAC_IRQ 122
#define RX66N_S12AD_IRQ 102
#define RX66N_POE3_IRQ  162
#define RX66N_USB0_IRQ  185

#define RX66N_XTAL_MIN_HZ  (8 * 1000 * 1000)
#define RX66N_XTAL_MAX_HZ (24 * 1000 * 1000)
#define RX66N_PCLK_MAX_HZ (60 * 1000 * 1000)

/* Default interrupt priority mapping table */
static const uint8_t ipr_table[NR_IRQS] = {
    [0 ... NR_IRQS - 1] = 0xff,
    [16] = 0x00, [21] = 0x01, [23] = 0x02, [27] = 0x03,
    [28] = 0x04, [29] = 0x05, [30] = 0x06, [31] = 0x07,
    [32] = 0x08, [33] = 0x09, [34] = 0x0a, [35] = 0x0b,
    [36] = 0x0c, [37] = 0x0d, [38] = 0x0e, [39] = 0x0f,
    [40] = 0x10, [41] = 0x11, [42] = 0x12, [43] = 0x13,
    [56 ... 60] = 0x18, [61] = 0x1d, [62] = 0x1e, [63] = 0x1f,
    [102] = 0x38,
    [122] = 0x48,
    [162] = 0x40,
    [174 ... 181] = 0x60,
    [185] = 0x58,
    [198 ... 205] = 0x50,
    [214 ... 221] = 0x70,
};

#define RX66N_SYSTEM_BASE   0x00080000
#define RX66N_SYSTEM_SIZE   0x00000400

#define SYSTEM_MSTPCRA      0x10
#define SYSTEM_MSTPCRB      0x14
#define SYSTEM_MSTPCRC      0x18
#define SYSTEM_MSTPCRD      0x1C
#define SYSTEM_OSCOVFSR     0x3C
#define SYSTEM_PRCR         0x3FE

static uint64_t rx_system_read(void *opaque, hwaddr offset, unsigned size)
{
    RX66NState *s = opaque;
    switch (offset) {
    case SYSTEM_MSTPCRA:
        return s->mstpcra;
    case SYSTEM_MSTPCRB:
        return s->mstpcrb;
    case SYSTEM_MSTPCRC:
        return s->mstpcrc;
    case SYSTEM_MSTPCRD:
        return s->mstpcrd;
    case SYSTEM_OSCOVFSR:
        /* Silicon Truth: Main Clock, Sub-Clock, PLL, HOCO and ILOCO are all stabilized */
        return 0x1F;
    case SYSTEM_PRCR:
        return s->prcr;
    default:
        return 0;
    }
}

static void rx_system_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    RX66NState *s = opaque;
    uint32_t val32 = value;

    if (offset == SYSTEM_PRCR) {
        /* KEY = 0xA5 in upper byte (bits 15:8) enables write to protect register */
        if ((val32 >> 8) == 0xA5) {
            s->prcr = val32 & 0x00FF;
        }
    } else if (offset == SYSTEM_MSTPCRA) {
        if (s->prcr & (1U << 1)) { /* PRC1 allows MSTPCRA update */
            s->mstpcra = val32;
        }
    } else if (offset == SYSTEM_MSTPCRB) {
        if (s->prcr & (1U << 1)) { /* PRC1 allows MSTPCRB update */
            s->mstpcrb = val32;
        }
    } else if (offset == SYSTEM_MSTPCRC) {
        if (s->prcr & (1U << 1)) { /* PRC1 allows MSTPCRC update */
            s->mstpcrc = val32;
        }
    } else if (offset == SYSTEM_MSTPCRD) {
        if (s->prcr & (1U << 1)) { /* PRC1 allows MSTPCRD update */
            s->mstpcrd = val32;
        }
    }
}

static const MemoryRegionOps rx_system_ops = {
    .read = rx_system_read,
    .write = rx_system_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

/* WDT (Watchdog Timer) Registers from 0x00088020 */
#define WDT_WDTCR_OFF 0x02
#define WDT_WDTRR_OFF 0x04
#define WDT_WDTSR_OFF 0x06

static uint64_t rx_wdt_read(void *opaque, hwaddr offset, unsigned size)
{
    RX66NState *s = opaque;
    switch (offset) {
    case WDT_WDTCR_OFF:
        return s->wdt_wdtcr;
    case WDT_WDTSR_OFF:
        return s->wdt_wdtsr;
    default:
        return 0;
    }
}

static void rx_wdt_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    RX66NState *s = opaque;
    switch (offset) {
    case WDT_WDTCR_OFF:
        s->wdt_wdtcr = (uint16_t)value;
        s->wdt_wdtsr = 0x3FFF; /* Counter armed to maximum 16384 */
        break;
    case WDT_WDTRR_OFF:
    {
        uint8_t val8 = value & 0xFF;
        if (s->wdt_wdtrr_step == 0) {
            if (val8 == 0x00) {
                s->wdt_wdtrr_step = 1;
            } else {
                s->wdt_wdtrr_step = 0;
            }
        } else if (s->wdt_wdtrr_step == 1) {
            if (val8 == 0xFF) {
                /* Silicon Truth: Valid refresh sequence (0x00 -> 0xFF) */
                s->wdt_wdtsr = (s->wdt_wdtsr & 0xC000) | 0x3FFF;
                s->wdt_wdtrr_step = 0;
            } else {
                /* Silicon Truth: Invalid second byte -> REFE error latched (bit 15) */
                s->wdt_wdtsr |= (1U << 15); /* REFE = 1 */
                s->wdt_wdtrr_step = 0;
                qemu_log_mask(LOG_GUEST_ERROR,
                              "RX66N WDT: Invalid refresh byte 0x%02x (expected 0xFF after 0x00); REFE latched\n",
                              val8);
            }
        }
        break;
    }
    case WDT_WDTSR_OFF:
        /* Silicon Truth: Writing 0 clears error flags (W0C) */
        s->wdt_wdtsr &= (uint16_t)value;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps rx_wdt_ops = {
    .read = rx_wdt_read,
    .write = rx_wdt_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 2 },
};

/* IWDT (Independent Watchdog Timer) Registers from 0x00088030 (R01UH0824EJ §30) */
#define IWDT_IWDTRR_OFF  0x00
#define IWDT_IWDTCR_OFF  0x02
#define IWDT_IWDTSR_OFF  0x04
#define IWDT_IWDTRCR_OFF 0x06
#define IWDT_IWDTCSR_OFF 0x08

static uint64_t rx_iwdt_read(void *opaque, hwaddr offset, unsigned size)
{
    RX66NState *s = opaque;
    switch (offset) {
    case IWDT_IWDTRR_OFF:
        return 0; /* Write-only in silicon, reading returns 0 */
    case IWDT_IWDTCR_OFF:
        return s->iwdt_iwdtcr;
    case IWDT_IWDTSR_OFF:
        return s->iwdt_iwdtsr;
    case IWDT_IWDTRCR_OFF:
        return s->iwdt_iwdtrcr;
    case IWDT_IWDTCSR_OFF:
        return s->iwdt_iwdtdcsr;
    default:
        return 0;
    }
}

static void rx_iwdt_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    RX66NState *s = opaque;
    switch (offset) {
    case IWDT_IWDTRR_OFF:
    {
        uint8_t val8 = value & 0xFF;
        if (s->iwdt_iwdtrr_step == 0) {
            if (val8 == 0x00) {
                s->iwdt_iwdtrr_step = 1;
            } else {
                s->iwdt_iwdtrr_step = 0;
            }
        } else if (s->iwdt_iwdtrr_step == 1) {
            if (val8 == 0xFF) {
                /* Silicon Truth: Valid refresh sequence (0x00 -> 0xFF) */
                s->iwdt_iwdtsr = (s->iwdt_iwdtsr & 0xC000) | 0x3FFF;
                s->iwdt_iwdtrr_step = 0;
            } else {
                /* Silicon Truth: Invalid second byte -> REFE error latched (bit 15) */
                s->iwdt_iwdtsr |= (1U << 15); /* REFE = 1 */
                s->iwdt_iwdtrr_step = 0;
                qemu_log_mask(LOG_GUEST_ERROR,
                              "RX66N IWDT: Invalid refresh byte 0x%02x (expected 0xFF after 0x00); REFE latched\n",
                              val8);
            }
        }
        break;
    }
    case IWDT_IWDTCR_OFF:
        s->iwdt_iwdtcr = (uint16_t)value;
        s->iwdt_iwdtsr = 0x3FFF; /* Counter armed to maximum */
        break;
    case IWDT_IWDTSR_OFF:
        /* Silicon Truth: Writing 0 clears error flags (W0C) */
        s->iwdt_iwdtsr &= (uint16_t)value;
        break;
    case IWDT_IWDTRCR_OFF:
        s->iwdt_iwdtrcr = (uint8_t)value;
        break;
    case IWDT_IWDTCSR_OFF:
        s->iwdt_iwdtdcsr = (uint16_t)value;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps rx_iwdt_ops = {
    .read = rx_iwdt_read,
    .write = rx_iwdt_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 2 },
};

static void register_icu(RX66NState *s)
{
    SysBusDevice *icu;
    QList *ipr_map, *trigger_level;
    int i;

    object_initialize_child(OBJECT(s), "icu", &s->icu, TYPE_RX_ICU);
    icu = SYS_BUS_DEVICE(&s->icu);

    ipr_map = qlist_new();
    for (i = 0; i < NR_IRQS; i++) {
        qlist_append_int(ipr_map, ipr_table[i]);
    }
    qdev_prop_set_array(DEVICE(icu), "ipr-map", ipr_map);

    trigger_level = qlist_new();
    for (i = 0; i < NR_IRQS; i++) {
        qlist_append_int(trigger_level, 0xff);
    }
    qdev_prop_set_array(DEVICE(icu), "trigger-level", trigger_level);
    sysbus_realize(icu, &error_abort);

    sysbus_connect_irq(icu, 0, qdev_get_gpio_in(DEVICE(&s->cpu), RX_CPU_IRQ));
    sysbus_connect_irq(icu, 1, qdev_get_gpio_in(DEVICE(&s->cpu), RX_CPU_FIR));
    sysbus_connect_irq(icu, 2, qdev_get_gpio_in(DEVICE(&s->icu), SWI));
    sysbus_mmio_map(icu, 0, RX66N_ICU_BASE);
}

static void register_port(RX66NState *s)
{
    SysBusDevice *port;

    object_initialize_child(OBJECT(s), "port", &s->port, TYPE_RX_PORT);
    port = SYS_BUS_DEVICE(&s->port);
    sysbus_realize(port, &error_abort);
    sysbus_mmio_map(port, 0, RX66N_PORT_BASE);
}

static void register_cmt(RX66NState *s, int unit)
{
    SysBusDevice *cmt;
    int i, irqbase;

    object_initialize_child(OBJECT(s), "cmt[*]",
                            &s->cmt[unit], TYPE_RENESAS_CMT);
    cmt = SYS_BUS_DEVICE(&s->cmt[unit]);
    qdev_prop_set_uint64(DEVICE(cmt), "input-freq", s->pclk_freq_hz);
    sysbus_realize(cmt, &error_abort);

    irqbase = RX66N_CMT_IRQ + CMT_NR_IRQ * unit;
    for (i = 0; i < CMT_NR_IRQ; i++) {
        sysbus_connect_irq(cmt, i,
                           qdev_get_gpio_in(DEVICE(&s->icu), irqbase + i));
    }
    sysbus_mmio_map(cmt, 0, RX66N_CMT_BASE + unit * 0x10);
}

static void register_sci(RX66NState *s, int unit)
{
    SysBusDevice *sci;
    int i, irqbase;

    object_initialize_child(OBJECT(s), "sci[*]",
                            &s->sci[unit], TYPE_RENESAS_SCI);
    sci = SYS_BUS_DEVICE(&s->sci[unit]);
    qdev_prop_set_chr(DEVICE(sci), "chardev", serial_hd(unit));
    qdev_prop_set_uint64(DEVICE(sci), "input-freq", s->pclk_freq_hz);
    sysbus_realize(sci, &error_abort);

    irqbase = RX66N_SCI_IRQ + SCI_NR_IRQ * unit;
    for (i = 0; i < SCI_NR_IRQ; i++) {
        sysbus_connect_irq(sci, i,
                           qdev_get_gpio_in(DEVICE(&s->icu), irqbase + i));
    }
    sysbus_mmio_map(sci, 0, RX66N_SCI_BASE + unit * 0x08);
}

static void register_dmaca(RX66NState *s)
{
    SysBusDevice *dmaca;
    int i;

    object_initialize_child(OBJECT(s), "dmaca", &s->dmaca, TYPE_RX_DMACA);
    dmaca = SYS_BUS_DEVICE(&s->dmaca);
    sysbus_realize(dmaca, &error_abort);

    for (i = 0; i < RX_DMACA_NUM_CHANNELS; i++) {
        sysbus_connect_irq(dmaca, i,
                           qdev_get_gpio_in(DEVICE(&s->icu), RX66N_DMACA_IRQ + i));
    }
    sysbus_mmio_map(dmaca, 0, RX66N_DMACA_BASE);
}

static void register_mtu3(RX66NState *s)
{
    SysBusDevice *mtu3;

    object_initialize_child(OBJECT(s), "mtu3", &s->mtu3, TYPE_RX_MTU3);
    mtu3 = SYS_BUS_DEVICE(&s->mtu3);
    sysbus_realize(mtu3, &error_abort);
    sysbus_mmio_map(mtu3, 0, RX66N_MTU3_BASE);
}

static void register_poe3(RX66NState *s)
{
    SysBusDevice *poe3;

    object_initialize_child(OBJECT(s), "poe3", &s->poe3, TYPE_RX_POE3);
    poe3 = SYS_BUS_DEVICE(&s->poe3);
    sysbus_realize(poe3, &error_abort);
    sysbus_connect_irq(poe3, 0,
                       qdev_get_gpio_in(DEVICE(&s->icu), RX66N_POE3_IRQ));
    sysbus_mmio_map(poe3, 0, RX66N_POE3_BASE);
}

static void register_edmac(RX66NState *s)
{
    SysBusDevice *edmac;

    object_initialize_child(OBJECT(s), "edmac", &s->edmac, TYPE_RX_EDMAC);
    edmac = SYS_BUS_DEVICE(&s->edmac);
    sysbus_realize(edmac, &error_abort);
    sysbus_connect_irq(edmac, 0,
                       qdev_get_gpio_in(DEVICE(&s->icu), RX66N_EDMAC_IRQ));
    sysbus_mmio_map(edmac, 0, RX66N_EDMAC_BASE);
}

static void register_dac(RX66NState *s)
{
    SysBusDevice *dac;

    object_initialize_child(OBJECT(s), "dac", &s->dac, TYPE_RX_DAC);
    dac = SYS_BUS_DEVICE(&s->dac);
    sysbus_realize(dac, &error_abort);
    sysbus_mmio_map(dac, 0, RX66N_DAC_BASE);
}

static void register_s12ad(RX66NState *s)
{
    SysBusDevice *s12ad;

    object_initialize_child(OBJECT(s), "s12ad", &s->s12ad, TYPE_RX_S12AD);
    s12ad = SYS_BUS_DEVICE(&s->s12ad);
    sysbus_realize(s12ad, &error_abort);
    sysbus_connect_irq(s12ad, 0,
                       qdev_get_gpio_in(DEVICE(&s->icu), RX66N_S12AD_IRQ));
    sysbus_mmio_map(s12ad, 0, RX66N_S12AD_BASE);
}

static void register_elc(RX66NState *s)
{
    SysBusDevice *elc;

    object_initialize_child(OBJECT(s), "elc", &s->elc, TYPE_RX_ELC);
    elc = SYS_BUS_DEVICE(&s->elc);
    sysbus_realize(elc, &error_abort);
    sysbus_mmio_map(elc, 0, RX66N_ELC_BASE);
}

static void register_dtc(RX66NState *s)
{
    SysBusDevice *dtc;

    object_initialize_child(OBJECT(s), "dtc", &s->dtc, TYPE_RX_DTC);
    dtc = SYS_BUS_DEVICE(&s->dtc);
    sysbus_realize(dtc, &error_abort);
    sysbus_mmio_map(dtc, 0, RX66N_DTC_BASE);
}

static void register_usbf(RX66NState *s)
{
    SysBusDevice *usbf;

    object_initialize_child(OBJECT(s), "usbf", &s->usbf, TYPE_RX_USBF);
    usbf = SYS_BUS_DEVICE(&s->usbf);
    sysbus_realize(usbf, &error_abort);
    sysbus_connect_irq(usbf, 0,
                       qdev_get_gpio_in(DEVICE(&s->icu), RX66N_USB0_IRQ));
    sysbus_mmio_map(usbf, 0, RX66N_USB0_BASE);
}

static void register_mpu(RX66NState *s)
{
    SysBusDevice *mpu;
    object_initialize_child(OBJECT(s), "mpu", &s->mpu, TYPE_RX_MPU);
    mpu = SYS_BUS_DEVICE(&s->mpu);
    sysbus_realize(mpu, &error_abort);
    sysbus_mmio_map(mpu, 0, RX66N_MPU_BASE);
}

static void register_faci(RX66NState *s)
{
    SysBusDevice *faci;
    object_initialize_child(OBJECT(s), "faci", &s->faci, TYPE_RX_FACI);
    s->faci.dflash_data = memory_region_get_ram_ptr(&s->d_flash);
    s->faci.dflash_size = RX66N_MCU_GET_CLASS(s)->data_flash_size;
    faci = SYS_BUS_DEVICE(&s->faci);
    sysbus_realize(faci, &error_abort);
    sysbus_mmio_map(faci, 0, RX66N_FACI_BASE);
}

/* QSPI Controller (@ 0x00090000) & XIP Window (@ 0x60000000) per R01UH0825EJ §40 */
static struct {
    uint8_t  spcr;
    uint8_t  sslp;
    uint8_t  sppcr;
    uint8_t  spsr;
    uint16_t spcmd0;
    uint8_t  spbfcr;
    uint32_t rx_fifo[4];
    uint8_t  rx_idx;
    uint8_t  rx_len;
    uint8_t  xip_buf[4096];
    uint16_t bsc_buspri;
    uint8_t  bsc_errstat;
    MemoryRegion qspi_iomem;
    MemoryRegion qspi_xip_iomem;
    MemoryRegion bsc_iomem;
    VirtualSdSpiState sd_spi;
} rx66n_ext;

static uint64_t rx_qspi_read(void *opaque, hwaddr offset, unsigned size)
{
    switch (offset) {
    case 0x00: return rx66n_ext.spcr;
    case 0x01: return rx66n_ext.sslp;
    case 0x02: return rx66n_ext.sppcr;
    case 0x03: return rx66n_ext.spsr | 0x20U | (rx66n_ext.rx_idx < rx66n_ext.rx_len ? 0x80U : 0x00U);
    case 0x04:
        if (rx66n_ext.rx_idx < rx66n_ext.rx_len) {
            return rx66n_ext.rx_fifo[rx66n_ext.rx_idx++];
        }
        return 0;
    case 0x10: return rx66n_ext.spcmd0;
    case 0x18: return rx66n_ext.spbfcr;
    case 0x1C: return (rx66n_ext.rx_len > rx66n_ext.rx_idx) ? (rx66n_ext.rx_len - rx66n_ext.rx_idx) : 0;
    default: return 0;
    }
}

static void rx_qspi_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    uint32_t v = (uint32_t)val;
    switch (offset) {
    case 0x00:
        rx66n_ext.spcr = (uint8_t)v;
        if (!(rx66n_ext.spcr & (1U << 6))) {
            rx66n_ext.rx_idx = 0;
            rx66n_ext.rx_len = 0;
        }
        break;
    case 0x01: rx66n_ext.sslp = (uint8_t)v; break;
    case 0x02: rx66n_ext.sppcr = (uint8_t)v; break;
    case 0x04:
        if (!(rx66n_ext.spcr & (1U << 6))) {
            qemu_log_mask(LOG_GUEST_ERROR, "rx66n.qspi: SPDR write while SPE=0 rejected\n");
            return;
        }
        rx66n_ext.rx_idx = 0;
        if ((v & 0xFFU) == 0x9FU) {
            rx66n_ext.rx_fifo[0] = 0xEFU;
            rx66n_ext.rx_fifo[1] = 0x40U;
            rx66n_ext.rx_fifo[2] = 0x18U;
            rx66n_ext.rx_len = 3;
        } else if (rx66n_ext.sppcr & 0x01U) {
            rx66n_ext.rx_fifo[0] = v & 0xFFU;
            rx66n_ext.rx_len = 1;
        } else {
            bool sd_handled = false;
            uint8_t sd_rx = virtual_sd_spi_transfer(&rx66n_ext.sd_spi, (uint8_t)v, &sd_handled);
            rx66n_ext.rx_fifo[0] = sd_rx;
            rx66n_ext.rx_len = 1;
        }
        break;
    case 0x10: rx66n_ext.spcmd0 = (uint16_t)v; break;
    case 0x18: rx66n_ext.spbfcr = (uint8_t)v; break;
    default: break;
    }
}

static const MemoryRegionOps rx_qspi_ops = {
    .read = rx_qspi_read,
    .write = rx_qspi_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

static uint64_t rx_qspi_xip_read(void *opaque, hwaddr offset, unsigned size)
{
    if (!(rx66n_ext.spcr & (1U << 6))) {
        qemu_log_mask(LOG_GUEST_ERROR, "rx66n.qspi: XIP read while SPE=0 rejected\n");
        return 0xFFFFFFFFULL;
    }
    if (offset + size <= sizeof(rx66n_ext.xip_buf)) {
        uint64_t v = 0;
        for (unsigned i = 0; i < size; i++) {
            v |= ((uint64_t)rx66n_ext.xip_buf[offset + i]) << (8 * i);
        }
        return v;
    }
    return 0xFFFFFFFFULL;
}

static void rx_qspi_xip_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    if (!(rx66n_ext.spcr & (1U << 6))) {
        qemu_log_mask(LOG_GUEST_ERROR, "rx66n.qspi: XIP write while SPE=0 rejected\n");
        return;
    }
    if (offset + size <= sizeof(rx66n_ext.xip_buf)) {
        for (unsigned i = 0; i < size; i++) {
            rx66n_ext.xip_buf[offset + i] = (uint8_t)((val >> (8 * i)) & 0xFFU);
        }
    }
}

static const MemoryRegionOps rx_qspi_xip_ops = {
    .read = rx_qspi_xip_read,
    .write = rx_qspi_xip_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

static uint64_t rx_bsc_read(void *opaque, hwaddr offset, unsigned size)
{
    if (offset == 0x00) return rx66n_ext.bsc_buspri;
    return 0;
}

static void rx_bsc_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    if (offset == 0x00) {
        rx66n_ext.bsc_buspri = (uint16_t)(val & 0x5555U);
    }
}

static const MemoryRegionOps rx_bsc_ops = {
    .read = rx_bsc_read,
    .write = rx_bsc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

static void rx66n_realize(DeviceState *dev, Error **errp)
{
    RX66NState *s = RX66N_MCU(dev);
    RX66NClass *rxc = RX66N_MCU_GET_CLASS(dev);

    if (s->xtal_freq_hz == 0) {
        s->xtal_freq_hz = 12 * 1000 * 1000; /* Default 12 MHz XTAL */
    }
    s->pclk_freq_hz = 60 * 1000 * 1000;   /* 60 MHz PCLK */

    memory_region_init_ram(&s->iram, OBJECT(dev), "iram",
                           rxc->ram_size, &error_abort);
    memory_region_add_subregion(s->sysmem, RX66N_IRAM_BASE, &s->iram);
    memory_region_init_rom(&s->d_flash, OBJECT(dev), "flash-data",
                           rxc->data_flash_size, &error_abort);
    memory_region_add_subregion(s->sysmem, RX66N_DFLASH_BASE, &s->d_flash);
    memory_region_init_rom(&s->c_flash, OBJECT(dev), "flash-code",
                           rxc->rom_flash_size, &error_abort);
    memory_region_add_subregion(s->sysmem, RX66N_CFLASH_BASE, &s->c_flash);

    /* Initialize CPU */
    object_initialize_child(OBJECT(s), "cpu", &s->cpu, TYPE_RX62N_CPU);
    qdev_realize(DEVICE(&s->cpu), NULL, &error_abort);

    /* SYSTEM Peripheral Controller (0x00080000: MSTPCR, OSCOVFSR, PRCR) */
    s->mstpcra = 0xFFFFFFFF;
    s->mstpcrb = 0xFFFFFFFF;
    s->mstpcrc = 0xFFFFFFFF;
    s->mstpcrd = 0xFFFFFFFF;
    s->prcr = 0;
    memory_region_init_io(&s->system_iomem, OBJECT(dev), &rx_system_ops, s,
                          "rx66n.system", RX66N_SYSTEM_SIZE);
    memory_region_add_subregion(s->sysmem, RX66N_SYSTEM_BASE, &s->system_iomem);

    /* WDT Watchdog Timer (0x00088020) */
    s->wdt_wdtcr = 0x3300;
    s->wdt_wdtrr_step = 0;
    s->wdt_wdtsr = 0x3FFF;
    memory_region_init_io(&s->wdt_iomem, OBJECT(dev), &rx_wdt_ops, s,
                          "rx66n.wdt", RX66N_WDT_SIZE);
    memory_region_add_subregion(s->sysmem, RX66N_WDT_BASE, &s->wdt_iomem);

    /* IWDT Independent Watchdog Timer (0x00088030) */
    s->iwdt_iwdtcr = 0x3333;
    s->iwdt_iwdtrr_step = 0;
    s->iwdt_iwdtsr = 0x3FFF;
    s->iwdt_iwdtrcr = 0x00;
    s->iwdt_iwdtdcsr = 0x0000;
    memory_region_init_io(&s->iwdt_iomem, OBJECT(dev), &rx_iwdt_ops, s,
                          "rx66n.iwdt", RX66N_IWDT_SIZE);
    memory_region_add_subregion(s->sysmem, RX66N_IWDT_BASE, &s->iwdt_iomem);

    /* QSPI Controller (0x00090000), XIP Window (0x60000000) & BSC (0x00081300) */
    memset(&rx66n_ext, 0, sizeof(rx66n_ext));
    rx66n_ext.spsr = 0x20;
    memset(rx66n_ext.xip_buf, 0xFF, sizeof(rx66n_ext.xip_buf));
    memory_region_init_io(&rx66n_ext.qspi_iomem, OBJECT(dev), &rx_qspi_ops, s,
                          "rx66n.qspi", 0x40);
    memory_region_add_subregion(s->sysmem, 0x00090000, &rx66n_ext.qspi_iomem);
    memory_region_init_io(&rx66n_ext.qspi_xip_iomem, OBJECT(dev), &rx_qspi_xip_ops, s,
                          "rx66n.qspi_xip", 0x100000);
    memory_region_add_subregion(s->sysmem, 0x60000000, &rx66n_ext.qspi_xip_iomem);

    register_icu(s);
    register_port(s);
    register_cmt(s, 0);
    register_sci(s, 0);
    register_dmaca(s);
    register_mtu3(s);
    register_poe3(s);
    register_edmac(s);
    register_dac(s);
    register_s12ad(s);
    register_elc(s);
    register_dtc(s);
    register_usbf(s);
    register_mpu(s);
    register_faci(s);
    s->icu.dtc = &s->dtc;
    s->poe3.mtu3 = &s->mtu3;
    s->mtu3.poe3 = &s->poe3;


    /* Hardware Event Link Routing: MTU3 Compare Match (0x10) -> ELC -> S12AD ADC */
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->mtu3), 0,
                       qdev_get_gpio_in(DEVICE(&s->elc), 0x10));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->elc), 0,
                       qdev_get_gpio_in(DEVICE(&s->s12ad), 0));
}

static void rx66n_init(Object *obj)
{
    RX66NState *s = RX66N_MCU(obj);
    s->sysmem = get_system_memory();
}

static const Property rx66n_properties[] = {
    DEFINE_PROP_LINK("main-bus", RX66NState, sysmem, TYPE_MEMORY_REGION,
                     MemoryRegion *),
    DEFINE_PROP_UINT64("xtal-frequency-hz", RX66NState, xtal_freq_hz, 0),
};

static void rx66n_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->realize = rx66n_realize;
    device_class_set_props(dc, rx66n_properties);
}

static void r5f566nd_class_init(ObjectClass *oc, const void *data)
{
    RX66NClass *rxc = RX66N_MCU_CLASS(oc);
    rxc->ram_size = 1 * MiB;
    rxc->rom_flash_size = 2 * MiB;
    rxc->data_flash_size = 32 * KiB;
    rxc->name = TYPE_R5F566ND_MCU;
}

static const TypeInfo rx66n_types[] = {
    {
        .name = TYPE_R5F566ND_MCU,
        .parent = TYPE_RX66N_MCU,
        .class_init = r5f566nd_class_init,
    }, {
        .name = TYPE_RX66N_MCU,
        .parent = TYPE_DEVICE,
        .instance_size = sizeof(RX66NState),
        .instance_init = rx66n_init,
        .class_size = sizeof(RX66NClass),
        .class_init = rx66n_class_init,
        .abstract = true,
    }
};

DEFINE_TYPES(rx66n_types)
