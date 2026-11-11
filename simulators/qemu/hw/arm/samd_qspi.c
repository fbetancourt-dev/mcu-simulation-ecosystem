/*
 * Microchip SAM D51 Quad SPI (QSPI) Model for QEMU
 *
 * Implements QSPI controller with SPI mode and Execute-in-Place (XIP)
 * Serial Memory Mode per ATSAMD51 DS60001507 §37.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_qspi.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static void samd_qspi_update_irq(SAMDQspiState *s)
{
    bool level = (s->intflag & s->inten) != 0;
    qemu_set_irq(s->irq, level);
}

static uint64_t samd_qspi_mmio_read(void *opaque, hwaddr offset, unsigned size)
{
    SAMDQspiState *s = SAMD_QSPI(opaque);

    switch (offset) {
    case SAMD_QSPI_CTRLA:
        return s->ctrla;
    case SAMD_QSPI_CTRLB:
        return s->ctrlb;
    case SAMD_QSPI_BAUD:
        return s->baud;
    case SAMD_QSPI_RXDATA: {
        uint16_t val = s->rxdata;
        s->intflag &= ~SAMD_QSPI_INT_RXC;
        samd_qspi_update_irq(s);
        return val;
    }
    case SAMD_QSPI_TXDATA:
        return 0; /* Write-only */
    case SAMD_QSPI_INTENCLR:
    case SAMD_QSPI_INTENSET:
        return s->inten;
    case SAMD_QSPI_INTFLAG:
        return s->intflag;
    case SAMD_QSPI_STATUS:
        return s->status;
    case SAMD_QSPI_INSTRADDR:
        return s->instraddr;
    case SAMD_QSPI_INSTRCTRL:
        return s->instrctrl;
    case SAMD_QSPI_INSTRFRAME:
        return s->instrframe;
    case SAMD_QSPI_SCRAMBCTRL:
        return s->scrambctrl;
    case SAMD_QSPI_SCRAMBKEY:
        return 0; /* Write-only security key */
    default:
        qemu_log_mask(LOG_UNIMP, "samd_qspi: unhandled mmio read at 0x%" HWADDR_PRIx "\n", offset);
        return 0;
    }
}

static void samd_qspi_mmio_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    SAMDQspiState *s = SAMD_QSPI(opaque);
    bool enabled = (s->ctrla & SAMD_QSPI_CTRLA_ENABLE) != 0;

    switch (offset) {
    case SAMD_QSPI_CTRLA:
        if (val & SAMD_QSPI_CTRLA_SWRST) {
            device_cold_reset(DEVICE(s));
            return;
        }
        if (val & SAMD_QSPI_CTRLA_ENABLE) {
            s->ctrla |= SAMD_QSPI_CTRLA_ENABLE;
            s->status |= SAMD_QSPI_STATUS_ENABLE;
        } else {
            s->ctrla &= ~SAMD_QSPI_CTRLA_ENABLE;
            s->status &= ~SAMD_QSPI_STATUS_ENABLE;
        }
        if (val & SAMD_QSPI_CTRLA_LASTXFER) {
            s->status |= SAMD_QSPI_STATUS_CSSTATUS;
            s->intflag |= SAMD_QSPI_INT_CSRISE;
            samd_qspi_update_irq(s);
        }
        break;

    case SAMD_QSPI_CTRLB:
        /* Enable-Protected: only writable when ENABLE == 0 (NC-QSPI-01) */
        if (enabled) {
            s->write_lockout_violation = true;
            qemu_log_mask(LOG_GUEST_ERROR, "SAMD QSPI: CTRLB write blocked while ENABLE=1\n");
            return;
        }
        s->ctrlb = (uint32_t)val;
        break;

    case SAMD_QSPI_BAUD:
        /* Enable-Protected: only writable when ENABLE == 0 (NC-QSPI-01) */
        if (enabled) {
            s->write_lockout_violation = true;
            qemu_log_mask(LOG_GUEST_ERROR, "SAMD QSPI: BAUD write blocked while ENABLE=1\n");
            return;
        }
        s->baud = (uint32_t)val;
        break;

    case SAMD_QSPI_TXDATA:
        if (!enabled) {
            return;
        }
        s->txdata = (uint16_t)val;
        s->intflag &= ~SAMD_QSPI_INT_DRE;
        s->status &= ~SAMD_QSPI_STATUS_CSSTATUS; /* CS asserted active low */

        if (s->ctrlb & SAMD_QSPI_CTRLB_LOOPEN) {
            /* Local hardware loopback */
            s->rxdata = s->txdata;
            s->intflag |= SAMD_QSPI_INT_RXC | SAMD_QSPI_INT_TXC | SAMD_QSPI_INT_DRE;
        } else {
            s->intflag |= SAMD_QSPI_INT_TXC | SAMD_QSPI_INT_DRE;
        }
        samd_qspi_update_irq(s);
        break;

    case SAMD_QSPI_INTENCLR:
        s->inten &= ~((uint32_t)val);
        samd_qspi_update_irq(s);
        break;

    case SAMD_QSPI_INTENSET:
        s->inten |= (uint32_t)val;
        samd_qspi_update_irq(s);
        break;

    case SAMD_QSPI_INTFLAG:
        /* W1C */
        s->intflag &= ~((uint32_t)val);
        samd_qspi_update_irq(s);
        break;

    case SAMD_QSPI_INSTRADDR:
        s->instraddr = (uint32_t)val;
        break;

    case SAMD_QSPI_INSTRCTRL:
        s->instrctrl = (uint32_t)val;
        s->intflag |= SAMD_QSPI_INT_INSTREND;
        samd_qspi_update_irq(s);
        break;

    case SAMD_QSPI_INSTRFRAME:
        s->instrframe = (uint32_t)val;
        break;

    case SAMD_QSPI_SCRAMBCTRL:
        s->scrambctrl = (uint32_t)val;
        break;

    case SAMD_QSPI_SCRAMBKEY:
        s->scrambkey = (uint32_t)val;
        break;

    default:
        qemu_log_mask(LOG_UNIMP, "samd_qspi: unhandled mmio write at 0x%" HWADDR_PRIx "\n", offset);
        break;
    }
}

static const MemoryRegionOps samd_qspi_mmio_ops = {
    .read = samd_qspi_mmio_read,
    .write = samd_qspi_mmio_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

/* AHB Serial Memory XIP (Execute-in-Place) Operations */
static uint64_t samd_qspi_xip_read(void *opaque, hwaddr offset, unsigned size)
{
    SAMDQspiState *s = SAMD_QSPI(opaque);

    /* Unenabled access rejection (NC-QSPI-02) */
    if (!(s->ctrla & SAMD_QSPI_CTRLA_ENABLE)) {
        return 0;
    }

    if (offset + size > SAMD_QSPI_XIP_SIZE) {
        return 0;
    }

    uint64_t val = 0;
    for (unsigned i = 0; i < size; i++) {
        val |= ((uint64_t)s->xip_flash[offset + i]) << (i * 8);
    }
    return val;
}

static void samd_qspi_xip_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    SAMDQspiState *s = SAMD_QSPI(opaque);

    /* Unenabled access rejection (NC-QSPI-02) */
    if (!(s->ctrla & SAMD_QSPI_CTRLA_ENABLE)) {
        return;
    }

    if (offset + size > SAMD_QSPI_XIP_SIZE) {
        return;
    }

    for (unsigned i = 0; i < size; i++) {
        s->xip_flash[offset + i] = (uint8_t)(val >> (i * 8));
    }
}

static const MemoryRegionOps samd_qspi_xip_ops = {
    .read = samd_qspi_xip_read,
    .write = samd_qspi_xip_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void samd_qspi_reset(DeviceState *dev)
{
    SAMDQspiState *s = SAMD_QSPI(dev);

    s->ctrla = 0;
    s->ctrlb = 0;
    s->baud = 0;
    s->rxdata = 0;
    s->txdata = 0;
    s->inten = 0;
    s->intflag = SAMD_QSPI_INT_DRE; /* Transmit empty on reset */
    s->status = SAMD_QSPI_STATUS_CSSTATUS; /* CS deasserted (high) */
    s->instraddr = 0;
    s->instrctrl = 0;
    s->instrframe = 0;
    s->scrambctrl = 0;
    s->scrambkey = 0;
    s->write_lockout_violation = false;

    samd_qspi_update_irq(s);
}

static void samd_qspi_realize(DeviceState *dev, Error **errp)
{
    SAMDQspiState *s = SAMD_QSPI(dev);

    /* Allocate 16 MB backing buffer for external serial flash XIP */
    s->xip_flash_size = SAMD_QSPI_XIP_SIZE;
    s->xip_flash = g_malloc0(s->xip_flash_size);

    /* Region 0: APB Control MMIO (0x50 bytes) */
    memory_region_init_io(&s->mmio, OBJECT(s), &samd_qspi_mmio_ops, s,
                          "samd-qspi.mmio", 0x50);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->mmio);

    /* Region 1: AHB Direct Memory-Mapped XIP Window (16 MB) */
    memory_region_init_io(&s->ahb_xip, OBJECT(s), &samd_qspi_xip_ops, s,
                          "samd-qspi.xip", s->xip_flash_size);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->ahb_xip);

    sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->irq);
}

static void samd_qspi_finalize(Object *obj)
{
    SAMDQspiState *s = SAMD_QSPI(obj);
    g_free(s->xip_flash);
}

static const VMStateDescription vmstate_samd_qspi = {
    .name = "samd_qspi",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(ctrla, SAMDQspiState),
        VMSTATE_UINT32(ctrlb, SAMDQspiState),
        VMSTATE_UINT32(baud, SAMDQspiState),
        VMSTATE_UINT16(rxdata, SAMDQspiState),
        VMSTATE_UINT16(txdata, SAMDQspiState),
        VMSTATE_UINT32(inten, SAMDQspiState),
        VMSTATE_UINT32(intflag, SAMDQspiState),
        VMSTATE_UINT32(status, SAMDQspiState),
        VMSTATE_UINT32(instraddr, SAMDQspiState),
        VMSTATE_UINT32(instrctrl, SAMDQspiState),
        VMSTATE_UINT32(instrframe, SAMDQspiState),
        VMSTATE_UINT32(scrambctrl, SAMDQspiState),
        VMSTATE_UINT32(scrambkey, SAMDQspiState),
        VMSTATE_BOOL(write_lockout_violation, SAMDQspiState),
        VMSTATE_UINT32(xip_flash_size, SAMDQspiState),
        VMSTATE_VBUFFER_UINT32(xip_flash, SAMDQspiState, 1, NULL, xip_flash_size),
        VMSTATE_END_OF_LIST()
    }
};

static void samd_qspi_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = samd_qspi_realize;
    device_class_set_legacy_reset(dc, samd_qspi_reset);
    dc->vmsd = &vmstate_samd_qspi;
}

static const TypeInfo samd_qspi_info = {
    .name          = TYPE_SAMD_QSPI,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMDQspiState),
    .instance_finalize = samd_qspi_finalize,
    .class_init    = samd_qspi_class_init,
};

static void samd_qspi_register_types(void)
{
    type_register_static(&samd_qspi_info);
}

type_init(samd_qspi_register_types)
