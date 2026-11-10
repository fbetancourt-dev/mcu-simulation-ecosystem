/*
 * Microchip SAMD Analog-to-Digital Converter (ADC) Model for QEMU
 *
 * Implements ADC v1 (ATSAMD20, 12-bit) and Dual ADC v2 (ATSAMD51, 1 MSPS).
 * Implements exact silicon accumulation math, enable protection,
 * RESRDY auto-clearing upon RESULT read, and EVSYS trigger interface.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_adc.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static void samd_adc_update_irqs(SAMDAdcState *s)
{
    bool resrdy = (s->intflag & (1U << 0)) && (s->inten & (1U << 0));
    bool other  = (s->intflag & ~1U) && (s->inten & ~1U);

    if (s->is_v2) {
        qemu_set_irq(s->irq[0], other);
        qemu_set_irq(s->irq[1], resrdy);
    } else {
        qemu_set_irq(s->irq[0], resrdy || other);
    }
}

void samd_adc_start_conversion(SAMDAdcState *s)
{
    if (!(s->ctrla & (1U << 1))) { /* ENABLE bit */
        return;
    }

    if (s->result_unread) {
        s->intflag |= (1U << 1); /* OVERRUN */
    }

    /* Base raw sample (defaults to injected analog input or nominal 1000 count) */
    uint32_t raw_sample = s->analog_input_mv ? s->analog_input_mv : 1000;
    if (raw_sample > 4095) {
        raw_sample = 4095; /* 12-bit clamp */
    }

    /* Accumulation and Averaging Math */
    unsigned k = s->avgctrl & 0x0F; /* SAMPLENUM: 2^k samples */
    if (k > 10) {
        k = 10; /* Max 1024 samples */
    }
    uint32_t samples_count = 1U << k;
    uint32_t auto_shift = (k > 4) ? (k - 4) : 0;
    uint32_t adjres = (s->avgctrl >> 4) & 0x07;

    uint64_t accumulated = (uint64_t)raw_sample * samples_count;
    uint32_t computed = (uint32_t)(accumulated >> (auto_shift + adjres));

    /* Resolution handling (CTRLB.RESSEL) */
    uint8_t ressel = (s->ctrlb >> 2) & 0x03;
    if (ressel == 2) { /* 10-bit */
        if (computed > 1023) computed = 1023;
    } else if (ressel == 3) { /* 8-bit */
        if (computed > 255) computed = 255;
    } else if (ressel == 0) { /* 12-bit */
        if (computed > 4095) computed = 4095;
    } else { /* 16-bit averaging */
        if (computed > 65535) computed = 65535;
    }

    /* Window monitor comparison (DS60001504 §31.6.8.5) */
    uint8_t winmode = s->winmode & 0x07;
    bool win_hit = false;
    if (winmode == 1) { /* Mode 1: RESULT > WINLT */
        win_hit = (computed > s->winlt);
    } else if (winmode == 2) { /* Mode 2: RESULT < WINUT */
        win_hit = (computed < s->winut);
    } else if (winmode == 3) { /* Mode 3: WINLT < RESULT < WINUT */
        win_hit = (computed > s->winlt && computed < s->winut);
    } else if (winmode == 4) { /* Mode 4: RESULT < WINLT || RESULT > WINUT */
        win_hit = (computed < s->winlt || computed > s->winut);
    }
    if (win_hit) {
        s->intflag |= (1U << 2); /* WINMON */
    }

    s->result = (uint16_t)computed;
    s->result_unread = true;
    s->intflag |= (1U << 0); /* RESRDY */

    if (s->evctrl & (1U << 2)) { /* RESRDYEO: Event output */
        qemu_irq_pulse(s->resrdy_event_out);
    }

    samd_adc_update_irqs(s);
}

static void samd_adc_event_in_handler(void *opaque, int n, int level)
{
    SAMDAdcState *s = opaque;
    if (level && (s->evctrl & (1U << 1))) { /* STARTEI */
        samd_adc_start_conversion(s);
    }
}

static void samd_adc_reset(DeviceState *dev)
{
    SAMDAdcState *s = SAMD_ADC(dev);

    s->ctrla = 0;
    s->evctrl = 0;
    s->dbgctrl = 0;
    s->inputctrl = 0;
    s->ctrlb = 0;
    s->refctrl = 0;
    s->avgctrl = 0;
    s->sampctrl = 0;
    s->winmode = 0;
    s->winlt = 0;
    s->winut = 0;
    s->gaincorr = 0;
    s->offsetcorr = 0;
    s->swtrig = 0;
    s->inten = 0;
    s->intflag = 0;
    s->status = 0;
    s->syncbusy = 0;
    s->result = 0;
    s->calib = 0;
    s->result_unread = false;

    samd_adc_update_irqs(s);
}

static uint64_t samd_adc_read(void *opaque, hwaddr addr, unsigned size)
{
    SAMDAdcState *s = opaque;

    if (!s->is_v2) {
        /* ADC v1 (SAMD20) */
        switch (addr) {
        case 0x00:
            return s->ctrla;
        case 0x01:
            return s->refctrl;
        case 0x02:
            return s->avgctrl;
        case 0x03:
            return s->sampctrl;
        case 0x04:
            return s->ctrlb;
        case 0x08:
            return s->winmode;
        case 0x0C:
            return s->swtrig;
        case 0x10:
            return s->inputctrl;
        case 0x14:
            return s->evctrl;
        case 0x16:
        case 0x17:
            return s->inten;
        case 0x18:
            return s->intflag;
        case 0x19:
            return s->status;
        case 0x1A: {
            uint16_t res = s->result;
            s->result_unread = false;
            s->intflag &= ~(1U << 0); /* Reading RESULT clears RESRDY */
            samd_adc_update_irqs(s);
            return res;
        }
        case 0x1C:
            return s->winlt;
        case 0x1E:
            return s->winut;
        case 0x24:
            return s->gaincorr;
        case 0x26:
            return s->offsetcorr;
        case 0x28:
            return s->calib;
        case 0x2A:
            return s->dbgctrl;
        default:
            return 0;
        }
    }

    /* ADC v2 (SAMD51) */
    switch (addr) {
    case 0x00:
        return s->ctrla;
    case 0x02:
        return s->evctrl;
    case 0x03:
        return s->dbgctrl;
    case 0x04:
        return s->inputctrl;
    case 0x06:
        return s->ctrlb;
    case 0x08:
        return s->refctrl;
    case 0x0A:
        return s->avgctrl;
    case 0x0B:
        return s->sampctrl;
    case 0x0C:
        return s->winmode;
    case 0x10:
        return s->swtrig;
    case 0x2C:
    case 0x2D:
        return s->inten;
    case 0x2E:
        return s->intflag;
    case 0x2F:
        return s->status;
    case 0x30:
        return s->syncbusy;
    case 0x40: {
        uint16_t res = s->result;
        s->result_unread = false;
        s->intflag &= ~(1U << 0); /* Reading RESULT clears RESRDY */
        samd_adc_update_irqs(s);
        return res;
    }
    case 0x48:
        return s->calib;
    default:
        return 0;
    }
}

static void samd_adc_write(void *opaque, hwaddr addr, uint64_t val64, unsigned size)
{
    SAMDAdcState *s = opaque;
    uint32_t val = (uint32_t)val64;
    bool enabled = (s->ctrla & (1U << 1)) != 0;

    if (!s->is_v2) {
        /* ADC v1 (SAMD20) Enable-Protection check (DS60001504 §31.6.2) */
        if (enabled) {
            if (addr == 0x01 || addr == 0x02 || addr == 0x03 || addr == 0x04 ||
                addr == 0x08 || addr == 0x10 || addr == 0x14 || addr == 0x1C ||
                addr == 0x1E || addr == 0x24 || addr == 0x26 || addr == 0x28) {
                qemu_log_mask(LOG_GUEST_ERROR,
                              "samd_adc: write to enable-protected reg 0x%" HWADDR_PRIx
                              " ignored while enabled (val=0x%x)\n", addr, val);
                return;
            }
        }

        switch (addr) {
        case 0x00:
            if (val & 0x01) { /* SWRST */
                device_cold_reset(DEVICE(s));
                return;
            }
            s->ctrla = (uint8_t)val;
            break;
        case 0x01:
            s->refctrl = (uint8_t)val;
            break;
        case 0x02:
            s->avgctrl = (uint8_t)val;
            break;
        case 0x03:
            s->sampctrl = (uint8_t)val;
            break;
        case 0x04:
            s->ctrlb = (uint16_t)val;
            break;
        case 0x08:
            s->winmode = (uint8_t)(val & 0x07);
            break;
        case 0x0C:
            s->swtrig = (uint8_t)val;
            if (val & (1U << 1)) { /* START */
                samd_adc_start_conversion(s);
            }
            break;
        case 0x10:
            s->inputctrl = val;
            break;
        case 0x14:
            s->evctrl = (uint8_t)val;
            break;
        case 0x16: /* INTENCLR */
            s->inten &= ~(uint8_t)val;
            samd_adc_update_irqs(s);
            break;
        case 0x17: /* INTENSET */
            s->inten |= (uint8_t)(val & 0x0F);
            samd_adc_update_irqs(s);
            break;
        case 0x18: /* INTFLAG (W1C) */
            s->intflag &= ~(uint8_t)(val & 0x0F);
            samd_adc_update_irqs(s);
            break;
        case 0x1C:
            s->winlt = (uint16_t)val;
            break;
        case 0x1E:
            s->winut = (uint16_t)val;
            break;
        case 0x24:
            s->gaincorr = (uint16_t)val;
            break;
        case 0x26:
            s->offsetcorr = (uint16_t)val;
            break;
        case 0x28:
            s->calib = (uint16_t)val;
            break;
        case 0x2A:
            s->dbgctrl = (uint8_t)val;
            break;
        default:
            break;
        }
        return;
    }

    /* ADC v2 (SAMD51) */
    switch (addr) {
    case 0x00:
        if (val & 0x01) {
            device_cold_reset(DEVICE(s));
            return;
        }
        /* Enable protection: cannot modify fields other than ENABLE/SWRST while enabled */
        if (enabled) {
            s->ctrla = (val & (1U << 1)) | (s->ctrla & ~(1U << 1));
        } else {
            s->ctrla = (uint16_t)val;
        }
        break;
    case 0x02:
        if (!enabled) {
            s->evctrl = (uint8_t)val;
        }
        break;
    case 0x03:
        s->dbgctrl = (uint8_t)val;
        break;
    case 0x04:
        s->inputctrl = (uint16_t)val;
        break;
    case 0x06:
        s->ctrlb = (uint16_t)val;
        break;
    case 0x08:
        if (!enabled) {
            s->refctrl = (uint8_t)val;
        }
        break;
    case 0x0A:
        if (!enabled) {
            s->avgctrl = (uint8_t)val;
        }
        break;
    case 0x0B:
        s->sampctrl = (uint8_t)val;
        break;
    case 0x0C:
        s->winmode = (uint8_t)val;
        break;
    case 0x10:
        s->swtrig = (uint8_t)val;
        if (val & (1U << 1)) { /* START */
            samd_adc_start_conversion(s);
        }
        break;
    case 0x2C:
        s->inten &= ~(uint8_t)val;
        samd_adc_update_irqs(s);
        break;
    case 0x2D:
        s->inten |= (uint8_t)val;
        samd_adc_update_irqs(s);
        break;
    case 0x2E:
        s->intflag &= ~(uint8_t)val; /* W1C */
        samd_adc_update_irqs(s);
        break;
    case 0x48:
        if (!enabled) {
            s->calib = (uint16_t)val;
        }
        break;
    default:
        break;
    }
}

static const MemoryRegionOps samd_adc_ops = {
    .read = samd_adc_read,
    .write = samd_adc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void samd_adc_realize(DeviceState *dev, Error **errp)
{
    SAMDAdcState *s = SAMD_ADC(dev);

    memory_region_init_io(&s->iomem, OBJECT(s), &samd_adc_ops, s,
                          "samd-adc", s->is_v2 ? 0x50 : 0x30);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->iomem);

    sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->irq[0]);
    if (s->is_v2) {
        sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->irq[1]);
    }
    sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->resrdy_event_out);

    /* GPIO input for event trigger from EVSYS */
    qdev_init_gpio_in(dev, samd_adc_event_in_handler, 1);
}

static const Property samd_adc_properties[] = {
    DEFINE_PROP_BOOL("is-v2", SAMDAdcState, is_v2, false),
    DEFINE_PROP_UINT16("analog-mv", SAMDAdcState, analog_input_mv, 1000),
};

static const VMStateDescription vmstate_samd_adc = {
    .name = "samd_adc",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(ctrla, SAMDAdcState),
        VMSTATE_UINT8(evctrl, SAMDAdcState),
        VMSTATE_UINT8(dbgctrl, SAMDAdcState),
        VMSTATE_UINT32(inputctrl, SAMDAdcState),
        VMSTATE_UINT16(ctrlb, SAMDAdcState),
        VMSTATE_UINT8(refctrl, SAMDAdcState),
        VMSTATE_UINT8(avgctrl, SAMDAdcState),
        VMSTATE_UINT8(sampctrl, SAMDAdcState),
        VMSTATE_UINT8(winmode, SAMDAdcState),
        VMSTATE_UINT16(winlt, SAMDAdcState),
        VMSTATE_UINT16(winut, SAMDAdcState),
        VMSTATE_UINT8(swtrig, SAMDAdcState),
        VMSTATE_UINT8(inten, SAMDAdcState),
        VMSTATE_UINT8(intflag, SAMDAdcState),
        VMSTATE_UINT8(status, SAMDAdcState),
        VMSTATE_UINT32(syncbusy, SAMDAdcState),
        VMSTATE_UINT16(result, SAMDAdcState),
        VMSTATE_UINT16(calib, SAMDAdcState),
        VMSTATE_UINT16(gaincorr, SAMDAdcState),
        VMSTATE_UINT16(offsetcorr, SAMDAdcState),
        VMSTATE_BOOL(result_unread, SAMDAdcState),
        VMSTATE_END_OF_LIST()
    }
};

static void samd_adc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = samd_adc_realize;
    device_class_set_legacy_reset(dc, samd_adc_reset);
    device_class_set_props(dc, samd_adc_properties);
    dc->vmsd = &vmstate_samd_adc;
}

static const TypeInfo samd_adc_info = {
    .name          = TYPE_SAMD_ADC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMDAdcState),
    .class_init    = samd_adc_class_init,
};

static void samd_adc_register_types(void)
{
    type_register_static(&samd_adc_info);
}

type_init(samd_adc_register_types)
