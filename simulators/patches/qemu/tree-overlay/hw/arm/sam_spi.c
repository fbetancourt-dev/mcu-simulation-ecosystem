/*
 * Microchip SAME70 Standard SPI Controller Model for QEMU
 *
 * Compatible with SPI0 (0x40008000, IRQ 21) on ATSAME70Q21B.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/sam_spi.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

#define SPI_CR      0x00
#define SPI_MR      0x04
#define SPI_RDR     0x08
#define SPI_TDR     0x0C
#define SPI_SR      0x10
#define SPI_IER     0x14
#define SPI_IDR     0x18
#define SPI_IMR     0x1C
#define SPI_CSR0    0x30
#define SPI_CSR3    0x3C
#define SPI_WPMR    0xE4
#define SPI_WPSR    0xE8

#define SPI_SR_RDRF     (1U << 0)
#define SPI_SR_TDRE     (1U << 1)
#define SPI_SR_OVRES    (1U << 3)
#define SPI_SR_TXEMPTY  (1U << 9)
#define SPI_SR_SPIENS   (1U << 16)
#define SPI_WPKEY       0x53504900U /* "SPI" */

static void sam_spi_update_irq(SamSpiState *s)
{
    qemu_set_irq(s->irq, (s->sr & s->imr) != 0);
}

static uint64_t sam_spi_read(void *opaque, hwaddr offset, unsigned size)
{
    SamSpiState *s = SAM_SPI(opaque);
    uint32_t val = 0;

    switch (offset) {
    case SPI_MR:
        return s->mr;
    case SPI_RDR:
        val = s->rdr;
        s->sr &= ~SPI_SR_RDRF;
        sam_spi_update_irq(s);
        return val;
    case SPI_SR:
        val = s->sr;
        s->sr &= ~SPI_SR_OVRES; /* Read-to-Clear per DS60001527D §41.8.5 */
        sam_spi_update_irq(s);
        return val;
    case SPI_IMR:
        return s->imr;
    case SPI_WPMR:
        return s->wpmr;
    case SPI_WPSR:
        val = s->wpsr;
        s->wpsr = 0;
        return val;
    case 0xFC: /* SPI_VERSION */
        return 0x00000232U;
    default:
        if (offset >= SPI_CSR0 && offset <= SPI_CSR3 && (offset & 3) == 0) {
            return s->csr[(offset - SPI_CSR0) >> 2];
        }
        return 0;
    }
}

static void sam_spi_write(void *opaque, hwaddr offset, uint64_t value,
                          unsigned size)
{
    SamSpiState *s = SAM_SPI(opaque);
    uint32_t val32 = value;

    switch (offset) {
    case SPI_CR:
        if (s->wpmr & (1U << 2)) { /* WPCREN */
            s->wpsr = 1U | ((uint32_t)offset << 8);
            return;
        }
        if (val32 & (1U << 7)) { /* SWRST */
            s->mr = 0;
            s->rdr = 0;
            s->sr = 0;
            s->imr = 0;
            memset(s->csr, 0, sizeof(s->csr));
            s->jedec_state = 0;
            sam_spi_update_irq(s);
            return;
        }
        if (val32 & (1U << 0)) { /* SPIEN */
            s->sr |= SPI_SR_SPIENS | SPI_SR_TDRE | SPI_SR_TXEMPTY;
        }
        if (val32 & (1U << 1)) { /* SPIDIS */
            s->sr &= ~(SPI_SR_SPIENS | SPI_SR_TDRE | SPI_SR_TXEMPTY);
        }
        sam_spi_update_irq(s);
        break;
    case SPI_MR:
        if (s->wpmr & 1U) {
            s->wpsr = 1U | ((uint32_t)offset << 8);
            return;
        }
        s->mr = val32 & 0xFF0F00B7U;
        break;
    case SPI_TDR:
        if (!(s->sr & SPI_SR_SPIENS)) {
            return;
        }
        if (s->sr & SPI_SR_RDRF) {
            s->sr |= SPI_SR_OVRES;
        }
        uint32_t pcs = (s->mr & (1U << 1)) ? ((val32 >> 16) & 0xFU) : ((s->mr >> 16) & 0xFU);
        if (s->mr & (1U << 7)) { /* LLB */
            s->rdr = (val32 & 0xFFFFU) | (pcs << 16);
            s->jedec_state = 0;
        } else {
            uint8_t b = val32 & 0xFFU;
            if (b == 0x9F) {
                s->jedec_state = 1;
                s->rdr = 0xFFU | (pcs << 16);
            } else if (s->jedec_state == 1) {
                s->rdr = 0xEFU | (pcs << 16);
                s->jedec_state = 2;
            } else if (s->jedec_state == 2) {
                s->rdr = 0x40U | (pcs << 16);
                s->jedec_state = 3;
            } else if (s->jedec_state == 3) {
                s->rdr = 0x18U | (pcs << 16);
                s->jedec_state = 0;
            } else {
                s->rdr = 0xFFU | (pcs << 16);
            }
        }
        s->sr |= SPI_SR_RDRF | SPI_SR_TDRE | SPI_SR_TXEMPTY;
        sam_spi_update_irq(s);
        break;
    case SPI_IER:
        if (s->wpmr & (1U << 1)) { /* WPITEN */
            s->wpsr = 1U | ((uint32_t)offset << 8);
            return;
        }
        s->imr |= val32 & 0x0000070FU;
        sam_spi_update_irq(s);
        break;
    case SPI_IDR:
        if (s->wpmr & (1U << 1)) { /* WPITEN */
            s->wpsr = 1U | ((uint32_t)offset << 8);
            return;
        }
        s->imr &= ~(val32 & 0x0000070FU);
        sam_spi_update_irq(s);
        break;
    case SPI_WPMR:
        if ((val32 & 0xFFFFFF00U) == SPI_WPKEY) {
            s->wpmr = val32 & 0x07U;
        } else if (s->wpmr & 0x07U) {
            s->wpsr = 1U | (0xE4U << 8);
        }
        break;
    default:
        if (offset >= SPI_CSR0 && offset <= SPI_CSR3 && (offset & 3) == 0) {
            if (s->wpmr & 1U) {
                s->wpsr = 1U | ((uint32_t)offset << 8);
                return;
            }
            s->csr[(offset - SPI_CSR0) >> 2] = val32;
        }
        break;
    }
}

static const MemoryRegionOps sam_spi_ops = {
    .read = sam_spi_read,
    .write = sam_spi_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

static void sam_spi_reset(DeviceState *dev)
{
    SamSpiState *s = SAM_SPI(dev);
    s->mr = 0;
    s->rdr = 0;
    s->sr = 0;
    s->imr = 0;
    memset(s->csr, 0, sizeof(s->csr));
    s->wpmr = 0;
    s->wpsr = 0;
    s->jedec_state = 0;
    qemu_set_irq(s->irq, 0);
}

static void sam_spi_realize(DeviceState *dev, Error **errp)
{
    SamSpiState *s = SAM_SPI(dev);
    sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->irq);
    memory_region_init_io(&s->iomem, OBJECT(dev), &sam_spi_ops, s,
                          TYPE_SAM_SPI, 0x100);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->iomem);
}

static const VMStateDescription vmstate_sam_spi = {
    .name = TYPE_SAM_SPI,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(mr, SamSpiState),
        VMSTATE_UINT32(rdr, SamSpiState),
        VMSTATE_UINT32(sr, SamSpiState),
        VMSTATE_UINT32(imr, SamSpiState),
        VMSTATE_UINT32_ARRAY(csr, SamSpiState, 4),
        VMSTATE_UINT32(wpmr, SamSpiState),
        VMSTATE_UINT32(wpsr, SamSpiState),
        VMSTATE_END_OF_LIST()
    }
};

static void sam_spi_class_init(ObjectClass *oc, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(oc);
    device_class_set_legacy_reset(dc, sam_spi_reset);
    dc->realize = sam_spi_realize;
    dc->vmsd = &vmstate_sam_spi;
}

static const TypeInfo sam_spi_info = {
    .name = TYPE_SAM_SPI,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamSpiState),
    .class_init = sam_spi_class_init,
};

static void sam_spi_register_types(void)
{
    type_register_static(&sam_spi_info);
}

type_init(sam_spi_register_types)
