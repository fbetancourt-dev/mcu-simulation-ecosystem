/*
 * Atmel / Microchip SAM E70 / S70 / V71 Quad SPI (QSPI) Controller Model
 *
 * Silicon Architecture per DS60001527 §42 and CMSIS component/qspi.h
 *
 * Base MMIO APB: 0x4007C000, Size 0x100 (256 bytes)
 * Base AHB Serial Memory (XIP): 0x80000000, Size 16 MB
 * NVIC Peripheral Interrupt ID: 43 (ID_QSPI)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/sam_qspi.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static void sam_qspi_update_irq(SamQspiState *s)
{
    bool level = (s->sr & s->imr & SAM_QSPI_INT_MASK) != 0;
    qemu_set_irq(s->irq, level);
}

static uint64_t sam_qspi_mmio_read(void *opaque, hwaddr offset, unsigned size)
{
    SamQspiState *s = SAM_QSPI(opaque);
    uint32_t val = 0;

    switch (offset) {
    case SAM_QSPI_MR:
        val = s->mr;
        break;
    case SAM_QSPI_RDR:
        val = s->rdr;
        /* Atomic side effect: reading RDR clears RDRF (NC-QSPI-E70-03) */
        s->sr &= ~SAM_QSPI_SR_RDRF;
        sam_qspi_update_irq(s);
        break;
    case SAM_QSPI_SR:
        val = s->sr;
        /* Atomic side effect: reading SR clears latched events (OVRES, CSR, INSTRE) */
        s->sr &= ~SAM_QSPI_SR_CLEAR_MASK;
        sam_qspi_update_irq(s);
        break;
    case SAM_QSPI_IMR:
        val = s->imr;
        break;
    case SAM_QSPI_SCR:
        val = s->scr;
        break;
    case SAM_QSPI_IAR:
        val = s->iar;
        break;
    case SAM_QSPI_ICR:
        val = s->icr;
        break;
    case SAM_QSPI_IFR:
        val = s->ifr;
        break;
    case SAM_QSPI_SMR:
        val = s->smr;
        break;
    case SAM_QSPI_WPMR:
        /* Password key reads as 0 */
        val = s->wpmr & SAM_QSPI_WPMR_WPEN;
        break;
    case SAM_QSPI_WPSR:
        val = s->wpsr;
        /* Reading WPSR clears violation status */
        s->wpsr = 0;
        break;
    case SAM_QSPI_VERSION:
        val = 0x00000110; /* Hardware module version 1.1.0 */
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "sam_qspi: Unhandled read at offset 0x%" HWADDR_PRIx "\n", offset);
        break;
    }

    return val;
}

static void sam_qspi_reset(DeviceState *dev);

static void sam_qspi_mmio_write(void *opaque, hwaddr offset, uint64_t val64, unsigned size)
{
    SamQspiState *s = SAM_QSPI(opaque);
    uint32_t val = (uint32_t)val64;

    /* Write Protection Enforcement (NC-QSPI-E70-01) */
    if ((s->wpmr & SAM_QSPI_WPMR_WPEN) &&
        (offset == SAM_QSPI_MR || offset == SAM_QSPI_SCR ||
         offset == SAM_QSPI_SMR || offset == SAM_QSPI_SKR)) {
        s->wpsr = SAM_QSPI_WPSR_WPVS | ((offset & 0xFF) << 8);
        return;
    }

    switch (offset) {
    case SAM_QSPI_CR:
        if (val & SAM_QSPI_CR_SWRST) {
            uint32_t saved_wpmr = s->wpmr;
            uint32_t saved_wpsr = s->wpsr;
            sam_qspi_reset(DEVICE(s));
            s->wpmr = saved_wpmr;
            s->wpsr = saved_wpsr;
            return;
        }
        if (val & SAM_QSPI_CR_QSPIEN) {
            s->sr |= SAM_QSPI_SR_QSPIENS | SAM_QSPI_SR_TDRE | SAM_QSPI_SR_TXEMPTY | SAM_QSPI_SR_CSS;
        }
        if (val & SAM_QSPI_CR_QSPIDIS) {
            s->sr &= ~(SAM_QSPI_SR_QSPIENS | SAM_QSPI_SR_TDRE | SAM_QSPI_SR_TXEMPTY);
        }
        if (val & SAM_QSPI_CR_LASTXFER) {
            if (s->sr & SAM_QSPI_SR_QSPIENS) {
                s->sr |= SAM_QSPI_SR_CSR | SAM_QSPI_SR_CSS;
            }
        }
        sam_qspi_update_irq(s);
        break;

    case SAM_QSPI_MR:
        s->mr = val & 0xFFFF0F37U;
        break;

    case SAM_QSPI_TDR:
        if (s->sr & SAM_QSPI_SR_QSPIENS) {
            if (s->sr & SAM_QSPI_SR_RDRF) {
                s->sr |= (1U << 3); /* OVRES: Overrun Error Status */
            }
            s->tdr = val & 0xFFFF;
            s->sr &= ~(SAM_QSPI_SR_TDRE | SAM_QSPI_SR_TXEMPTY);

            /* Local Loopback Mode (MR.LLB == 1) */
            if (s->mr & SAM_QSPI_MR_LLB) {
                s->rdr = s->tdr;
                s->sr |= SAM_QSPI_SR_RDRF;
            }

            /* Transfer completed */
            s->sr |= SAM_QSPI_SR_TDRE | SAM_QSPI_SR_TXEMPTY;
            sam_qspi_update_irq(s);
        }
        break;

    case SAM_QSPI_IER:
        s->imr |= (val & SAM_QSPI_INT_MASK);
        sam_qspi_update_irq(s);
        break;

    case SAM_QSPI_IDR:
        s->imr &= ~(val & SAM_QSPI_INT_MASK);
        sam_qspi_update_irq(s);
        break;

    case SAM_QSPI_SCR:
        s->scr = val & 0x00FFFF03U;
        break;

    case SAM_QSPI_IAR:
        s->iar = val;
        break;

    case SAM_QSPI_ICR:
        s->icr = val & 0x00FF00FFU;
        break;

    case SAM_QSPI_IFR:
        s->ifr = val;
        /* In non-data frame (DATAEN == 0), writing IFR launches command */
        if (!(val & (1U << 7))) {
            s->sr |= SAM_QSPI_SR_INSTRE;
            sam_qspi_update_irq(s);
        }
        break;

    case SAM_QSPI_SMR:
        s->smr = val & 0x00000003U;
        break;

    case SAM_QSPI_SKR:
        s->skr = val;
        break;

    case SAM_QSPI_WPMR:
        if ((val & 0xFFFFFF00) == SAM_QSPI_WPMR_WPKEY) {
            s->wpmr = val & SAM_QSPI_WPMR_WPEN;
        } else if (s->wpmr & SAM_QSPI_WPMR_WPEN) {
            s->wpsr = SAM_QSPI_WPSR_WPVS | (0xE4U << 8);
        }
        break;

    default:
        qemu_log_mask(LOG_GUEST_ERROR, "sam_qspi: Unhandled write to offset 0x%" HWADDR_PRIx "\n", offset);
        break;
    }
}

static const MemoryRegionOps sam_qspi_mmio_ops = {
    .read = sam_qspi_mmio_read,
    .write = sam_qspi_mmio_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

/* AHB Direct Memory-Mapped XIP Window (0x80000000, 16 MB) */
static uint64_t sam_qspi_xip_read(void *opaque, hwaddr offset, unsigned size)
{
    SamQspiState *s = SAM_QSPI(opaque);

    /* Unenabled or non-SMM access rejection (NC-QSPI-E70-02) */
    if (!(s->sr & SAM_QSPI_SR_QSPIENS) || !(s->mr & SAM_QSPI_MR_SMM)) {
        return 0;
    }

    if (offset + size > s->xip_flash_size) {
        return 0;
    }

    uint64_t val = 0;
    for (unsigned i = 0; i < size; i++) {
        val |= ((uint64_t)s->xip_flash[offset + i]) << (i * 8);
    }

    /* Reading serial memory completes active memory instruction */
    if (s->ifr & (1U << 7)) {
        s->sr |= SAM_QSPI_SR_INSTRE;
        sam_qspi_update_irq(s);
    }

    return val;
}

static void sam_qspi_xip_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    SamQspiState *s = SAM_QSPI(opaque);

    /* Unenabled or non-SMM access rejection (NC-QSPI-E70-02) */
    if (!(s->sr & SAM_QSPI_SR_QSPIENS) || !(s->mr & SAM_QSPI_MR_SMM)) {
        return;
    }

    if (offset + size > s->xip_flash_size) {
        return;
    }

    for (unsigned i = 0; i < size; i++) {
        s->xip_flash[offset + i] = (uint8_t)(val >> (i * 8));
    }

    if (s->ifr & (1U << 7)) {
        s->sr |= SAM_QSPI_SR_INSTRE;
        sam_qspi_update_irq(s);
    }
}

static const MemoryRegionOps sam_qspi_xip_ops = {
    .read = sam_qspi_xip_read,
    .write = sam_qspi_xip_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void sam_qspi_reset(DeviceState *dev)
{
    SamQspiState *s = SAM_QSPI(dev);

    s->mr = 0;
    s->rdr = 0;
    s->tdr = 0;
    s->sr = 0; /* Reset value is 0; enabled by CR.QSPIEN */
    s->imr = 0;
    s->scr = 0;
    s->iar = 0;
    s->icr = 0;
    s->ifr = 0;
    s->smr = 0;
    s->skr = 0;
    s->wpmr = 0;
    s->wpsr = 0;

    sam_qspi_update_irq(s);
}

static void sam_qspi_realize(DeviceState *dev, Error **errp)
{
    SamQspiState *s = SAM_QSPI(dev);

    /* Allocate 16 MB backing buffer for external serial flash XIP (0xFF erased state) */
    s->xip_flash_size = SAM_QSPI_XIP_SIZE;
    s->xip_flash = g_malloc(s->xip_flash_size);
    memset(s->xip_flash, 0xFF, s->xip_flash_size);

    /* Region 0: APB Control MMIO (0x100 bytes) */
    memory_region_init_io(&s->mmio, OBJECT(s), &sam_qspi_mmio_ops, s,
                          "sam-qspi.mmio", 0x100);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->mmio);

    /* Region 1: AHB Direct Memory-Mapped XIP Window (16 MB) */
    memory_region_init_io(&s->ahb_xip, OBJECT(s), &sam_qspi_xip_ops, s,
                          "sam-qspi.xip", s->xip_flash_size);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->ahb_xip);

    sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->irq);
}

static void sam_qspi_finalize(Object *obj)
{
    SamQspiState *s = SAM_QSPI(obj);
    g_free(s->xip_flash);
}

static const VMStateDescription vmstate_sam_qspi = {
    .name = "sam_qspi",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(mr, SamQspiState),
        VMSTATE_UINT32(rdr, SamQspiState),
        VMSTATE_UINT32(tdr, SamQspiState),
        VMSTATE_UINT32(sr, SamQspiState),
        VMSTATE_UINT32(imr, SamQspiState),
        VMSTATE_UINT32(scr, SamQspiState),
        VMSTATE_UINT32(iar, SamQspiState),
        VMSTATE_UINT32(icr, SamQspiState),
        VMSTATE_UINT32(ifr, SamQspiState),
        VMSTATE_UINT32(smr, SamQspiState),
        VMSTATE_UINT32(skr, SamQspiState),
        VMSTATE_UINT32(wpmr, SamQspiState),
        VMSTATE_UINT32(wpsr, SamQspiState),
        VMSTATE_UINT32(xip_flash_size, SamQspiState),
        VMSTATE_VBUFFER_UINT32(xip_flash, SamQspiState, 1, NULL, xip_flash_size),
        VMSTATE_END_OF_LIST()
    }
};

static void sam_qspi_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->realize = sam_qspi_realize;
    device_class_set_legacy_reset(dc, sam_qspi_reset);
    dc->vmsd = &vmstate_sam_qspi;
}

static const TypeInfo sam_qspi_info = {
    .name          = TYPE_SAM_QSPI,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamQspiState),
    .class_init    = sam_qspi_class_init,
    .instance_finalize = sam_qspi_finalize,
};

static void sam_qspi_register_types(void)
{
    type_register_static(&sam_qspi_info);
}

type_init(sam_qspi_register_types)
