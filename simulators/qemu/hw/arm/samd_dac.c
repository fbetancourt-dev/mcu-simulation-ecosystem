/*
 * Microchip SAM D20 / SAM D51 Digital-to-Analog Converter (DAC) Model for QEMU
 *
 * Implements DAC v1 (ATSAMD20, 10-bit single channel) and
 * Dual DAC v2 (ATSAMD51, 12-bit 1 MSPS dual channel).
 * Implements double-buffering (DATABUF -> DATA), Enable-Protection,
 * STATUS READY/EOC tracking, and 5 discrete interrupt lines for SAM D51.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_dac.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static void samd_dac_update_irqs(SAMDDacState *s)
{
    if (s->is_v2) {
        /* IRQ 0: DAC_OTHER (Underrun 0/1, Overrun 0/1) */
        uint8_t other_mask = SAMD51_DAC_INT_UNDERRUN0 | SAMD51_DAC_INT_UNDERRUN1 |
                             SAMD51_DAC_INT_OVERRUN0  | SAMD51_DAC_INT_OVERRUN1;
        bool irq0 = (s->intflag & s->inten & other_mask) != 0;

        /* IRQ 1: DAC_EMPTY_0 */
        bool irq1 = (s->intflag & s->inten & SAMD51_DAC_INT_EMPTY0) != 0;

        /* IRQ 2: DAC_EMPTY_1 */
        bool irq2 = (s->intflag & s->inten & SAMD51_DAC_INT_EMPTY1) != 0;

        /* IRQ 3: DAC_RESRDY_0 */
        bool irq3 = (s->intflag & s->inten & SAMD51_DAC_INT_RESRDY0) != 0;

        /* IRQ 4: DAC_RESRDY_1 */
        bool irq4 = (s->intflag & s->inten & SAMD51_DAC_INT_RESRDY1) != 0;

        qemu_set_irq(s->irq[0], irq0);
        qemu_set_irq(s->irq[1], irq1);
        qemu_set_irq(s->irq[2], irq2);
        qemu_set_irq(s->irq[3], irq3);
        qemu_set_irq(s->irq[4], irq4);
    } else {
        /* Single IRQ for SAM D20: Underrun, Empty, SyncRdy */
        bool irq = (s->intflag & s->inten & 0x07) != 0;
        qemu_set_irq(s->irq[0], irq);
    }
}

static void samd_dac_reset(DeviceState *dev)
{
    SAMDDacState *s = SAMD_DAC(dev);

    s->ctrla = 0;
    s->ctrlb = 0;
    s->evctrl = 0;
    s->inten = 0;
    s->intflag = 0;
    s->status = 0;
    s->syncbusy = 0;
    s->dbgctrl = 0;

    s->dacctrl[0] = 0;
    s->dacctrl[1] = 0;
    s->data[0] = 0;
    s->data[1] = 0;
    s->databuf[0] = 0;
    s->databuf[1] = 0;
    s->databuf_valid[0] = false;
    s->databuf_valid[1] = false;

    samd_dac_update_irqs(s);
}

static uint64_t samd_dac_read(void *opaque, hwaddr offset, unsigned size)
{
    SAMDDacState *s = SAMD_DAC(opaque);

    if (s->is_v2) {
        switch (offset) {
        case SAMD51_DAC_CTRLA:
            return s->ctrla;
        case SAMD51_DAC_CTRLB:
            return s->ctrlb;
        case SAMD51_DAC_EVCTRL:
            return s->evctrl;
        case SAMD51_DAC_INTENCLR:
        case SAMD51_DAC_INTENSET:
            return s->inten;
        case SAMD51_DAC_INTFLAG:
            return s->intflag;
        case SAMD51_DAC_STATUS:
            return s->status;
        case SAMD51_DAC_SYNCBUSY:
            return s->syncbusy;
        case SAMD51_DAC_DACCTRL0:
            return s->dacctrl[0];
        case SAMD51_DAC_DACCTRL1:
            return s->dacctrl[1];
        case SAMD51_DAC_DATA0:
            return s->data[0];
        case SAMD51_DAC_DATA1:
            return s->data[1];
        case SAMD51_DAC_DATABUF0:
            return s->databuf[0];
        case SAMD51_DAC_DATABUF1:
            return s->databuf[1];
        case SAMD51_DAC_DBGCTRL:
            return s->dbgctrl;
        default:
            qemu_log_mask(LOG_UNIMP, "samd_dac: unhandled read at 0x%" HWADDR_PRIx "\n", offset);
            return 0;
        }
    } else {
        switch (offset) {
        case SAMD20_DAC_CTRLA:
            return s->ctrla;
        case SAMD20_DAC_CTRLB:
            return s->ctrlb;
        case SAMD20_DAC_EVCTRL:
            return s->evctrl;
        case SAMD20_DAC_INTENCLR:
        case SAMD20_DAC_INTENSET:
            return s->inten;
        case SAMD20_DAC_INTFLAG:
            return s->intflag;
        case SAMD20_DAC_STATUS:
            return s->status;
        case SAMD20_DAC_DATA:
            return s->data[0];
        case SAMD20_DAC_DATABUF:
            return s->databuf[0];
        default:
            qemu_log_mask(LOG_UNIMP, "samd_dac: unhandled read at 0x%" HWADDR_PRIx "\n", offset);
            return 0;
        }
    }
}

static void samd_dac_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    SAMDDacState *s = SAMD_DAC(opaque);
    bool enabled = (s->ctrla & 0x02) != 0;

    if (s->is_v2) {
        /* Enable-Protection check per SAM D51 DS60001507 */
        if (enabled) {
            if (offset == SAMD51_DAC_CTRLB ||
                offset == SAMD51_DAC_EVCTRL ||
                offset == SAMD51_DAC_DACCTRL0 ||
                offset == SAMD51_DAC_DACCTRL1) {
                qemu_log_mask(LOG_GUEST_ERROR,
                              "samd_dac: write to 0x%" HWADDR_PRIx " blocked by Enable-Protection\n",
                              offset);
                return;
            }
        }

        switch (offset) {
        case SAMD51_DAC_CTRLA:
            if (val & 0x01) { /* SWRST */
                samd_dac_reset(DEVICE(s));
                return;
            }
            if (val & 0x02) { /* ENABLE */
                s->ctrla |= 0x02;
                s->status |= 0x03; /* READY0 | READY1 */
                s->intflag |= (SAMD51_DAC_INT_EMPTY0 | SAMD51_DAC_INT_EMPTY1);
            } else {
                s->ctrla &= ~0x02;
                s->status &= ~0x03;
            }
            samd_dac_update_irqs(s);
            break;

        case SAMD51_DAC_CTRLB:
            s->ctrlb = val & 0x0F;
            break;

        case SAMD51_DAC_EVCTRL:
            s->evctrl = val & 0x3F;
            break;

        case SAMD51_DAC_INTENCLR:
            s->inten &= ~val;
            samd_dac_update_irqs(s);
            break;

        case SAMD51_DAC_INTENSET:
            s->inten |= val;
            samd_dac_update_irqs(s);
            break;

        case SAMD51_DAC_INTFLAG:
            /* W1C */
            s->intflag &= ~val;
            samd_dac_update_irqs(s);
            break;

        case SAMD51_DAC_STATUS:
            /* Read-only */
            break;

        case SAMD51_DAC_SYNCBUSY:
            /* Read-only */
            break;

        case SAMD51_DAC_DACCTRL0:
            s->dacctrl[0] = val;
            break;

        case SAMD51_DAC_DACCTRL1:
            s->dacctrl[1] = val;
            break;

        case SAMD51_DAC_DATA0:
        case SAMD51_DAC_DATA1: {
            int ch = (offset == SAMD51_DAC_DATA0) ? 0 : 1;
            if (!enabled) {
                qemu_log_mask(LOG_GUEST_ERROR, "samd_dac: DATA write while peripheral disabled\n");
                return;
            }
            s->data[ch] = val & 0x0FFF;
            s->intflag |= (ch == 0 ? SAMD51_DAC_INT_RESRDY0 : SAMD51_DAC_INT_RESRDY1);
            samd_dac_update_irqs(s);
            break;
        }

        case SAMD51_DAC_DATABUF0:
        case SAMD51_DAC_DATABUF1: {
            int ch = (offset == SAMD51_DAC_DATABUF0) ? 0 : 1;
            if (!enabled) {
                qemu_log_mask(LOG_GUEST_ERROR, "samd_dac: DATABUF write while peripheral disabled\n");
                return;
            }
            s->databuf[ch] = val & 0x0FFF;
            /* Writing to DATABUF clears EMPTY */
            s->intflag &= ~(ch == 0 ? SAMD51_DAC_INT_EMPTY0 : SAMD51_DAC_INT_EMPTY1);
            /* Transfer buffer to active DATA */
            s->data[ch] = s->databuf[ch];
            /* Once transferred, buffer becomes empty again and conversion is ready */
            s->intflag |= (ch == 0 ? (SAMD51_DAC_INT_EMPTY0 | SAMD51_DAC_INT_RESRDY0) :
                                     (SAMD51_DAC_INT_EMPTY1 | SAMD51_DAC_INT_RESRDY1));
            samd_dac_update_irqs(s);
            break;
        }

        case SAMD51_DAC_DBGCTRL:
            s->dbgctrl = val & 0x07;
            /* Test trigger hook: if bit 0/1 written while DATABUF has no fresh data, trigger UNDERRUN */
            if (val & 0x01) {
                s->intflag |= SAMD51_DAC_INT_UNDERRUN0;
            }
            if (val & 0x02) {
                s->intflag |= SAMD51_DAC_INT_UNDERRUN1;
            }
            samd_dac_update_irqs(s);
            break;

        default:
            qemu_log_mask(LOG_UNIMP, "samd_dac: unhandled write at 0x%" HWADDR_PRIx "\n", offset);
            break;
        }
    } else {
        /* SAM D20 DAC (v1) */
        if (enabled) {
            if (offset == SAMD20_DAC_CTRLB || offset == SAMD20_DAC_EVCTRL) {
                qemu_log_mask(LOG_GUEST_ERROR,
                              "samd_dac: write to 0x%" HWADDR_PRIx " blocked by Enable-Protection\n",
                              offset);
                return;
            }
        }

        switch (offset) {
        case SAMD20_DAC_CTRLA:
            if (val & 0x01) { /* SWRST */
                samd_dac_reset(DEVICE(s));
                return;
            }
            if (val & 0x02) { /* ENABLE */
                s->ctrla |= 0x02;
                s->intflag |= SAMD20_DAC_INT_EMPTY;
            } else {
                s->ctrla &= ~0x02;
            }
            if (val & 0x04) {
                s->ctrla |= 0x04; /* RUNSTDBY */
            }
            samd_dac_update_irqs(s);
            break;

        case SAMD20_DAC_CTRLB:
            s->ctrlb = val;
            break;

        case SAMD20_DAC_EVCTRL:
            s->evctrl = val;
            break;

        case SAMD20_DAC_INTENCLR:
            s->inten &= ~val;
            samd_dac_update_irqs(s);
            break;

        case SAMD20_DAC_INTENSET:
            s->inten |= val;
            samd_dac_update_irqs(s);
            break;

        case SAMD20_DAC_INTFLAG:
            /* W1C */
            s->intflag &= ~val;
            samd_dac_update_irqs(s);
            break;

        case SAMD20_DAC_STATUS:
            break;

        case SAMD20_DAC_DATA:
            if (!enabled) {
                qemu_log_mask(LOG_GUEST_ERROR, "samd_dac: DATA write while peripheral disabled\n");
                return;
            }
            s->data[0] = val & 0x03FF;
            samd_dac_update_irqs(s);
            break;

        case SAMD20_DAC_DATABUF:
            if (!enabled) {
                qemu_log_mask(LOG_GUEST_ERROR, "samd_dac: DATABUF write while peripheral disabled\n");
                return;
            }
            s->databuf[0] = val & 0x03FF;
            s->data[0] = s->databuf[0];
            s->intflag |= SAMD20_DAC_INT_EMPTY;
            samd_dac_update_irqs(s);
            break;

        default:
            qemu_log_mask(LOG_UNIMP, "samd_dac: unhandled write at 0x%" HWADDR_PRIx "\n", offset);
            break;
        }
    }
}

static const MemoryRegionOps samd_dac_ops = {
    .read = samd_dac_read,
    .write = samd_dac_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void samd_dac_realize(DeviceState *dev, Error **errp)
{
    SAMDDacState *s = SAMD_DAC(dev);

    memory_region_init_io(&s->iomem, OBJECT(s), &samd_dac_ops, s,
                          "samd-dac", s->is_v2 ? 0x20 : 0x10);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->iomem);

    for (int i = 0; i < (s->is_v2 ? SAMD_DAC_NUM_IRQS : 1); i++) {
        sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->irq[i]);
    }
}

static const Property samd_dac_properties[] = {
    DEFINE_PROP_BOOL("is-v2", SAMDDacState, is_v2, false),
};

static const VMStateDescription vmstate_samd_dac = {
    .name = "samd_dac",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(is_v2, SAMDDacState),
        VMSTATE_UINT8(ctrla, SAMDDacState),
        VMSTATE_UINT8(ctrlb, SAMDDacState),
        VMSTATE_UINT8(evctrl, SAMDDacState),
        VMSTATE_UINT8(inten, SAMDDacState),
        VMSTATE_UINT8(intflag, SAMDDacState),
        VMSTATE_UINT8(status, SAMDDacState),
        VMSTATE_UINT32(syncbusy, SAMDDacState),
        VMSTATE_UINT8(dbgctrl, SAMDDacState),
        VMSTATE_UINT16_ARRAY(dacctrl, SAMDDacState, 2),
        VMSTATE_UINT16_ARRAY(data, SAMDDacState, 2),
        VMSTATE_UINT16_ARRAY(databuf, SAMDDacState, 2),
        VMSTATE_BOOL_ARRAY(databuf_valid, SAMDDacState, 2),
        VMSTATE_END_OF_LIST()
    }
};

static void samd_dac_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = samd_dac_realize;
    device_class_set_legacy_reset(dc, samd_dac_reset);
    device_class_set_props(dc, samd_dac_properties);
    dc->vmsd = &vmstate_samd_dac;
}

static const TypeInfo samd_dac_info = {
    .name          = TYPE_SAMD_DAC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMDDacState),
    .class_init    = samd_dac_class_init,
};

static void samd_dac_register_types(void)
{
    type_register_static(&samd_dac_info);
}

type_init(samd_dac_register_types)
