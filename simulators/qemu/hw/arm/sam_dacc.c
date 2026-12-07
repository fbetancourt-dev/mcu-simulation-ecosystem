/*
 * Microchip SAM E70 / S70 / V70 / V71 Digital-to-Analog Converter (DACC)
 *
 * Implements dual 12-bit DAC with independent channels, word mode, differential mode,
 * hardware write protection lockout, and XDMAC DMA request line.
 *
 * Copyright (c) 2026 Francisco Betancourt
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include "qemu/osdep.h"
#include "hw/arm/sam_dacc.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static void sam_dacc_update_irq(SamDaccState *s)
{
    bool active = (s->isr & s->imr) != 0;
    qemu_set_irq(s->irq, active);
}

static void sam_dacc_reset_defaults(SamDaccState *s)
{
    s->mr = 0;
    s->trigr = 0;
    s->chsr = 0;
    s->cdr[0] = 0;
    s->cdr[1] = 0;
    s->imr = 0;
    s->isr = 0; /* Reset value is 0 per DS60001527D §53.7.11 */
    s->acr = 0;
    s->wpmr = 0;
    s->wpsr = 0;
    s->ch_output[0] = 0;
    s->ch_output[1] = 0;
    sam_dacc_update_irq(s);
    qemu_set_irq(s->dma_req, 0);
}

static bool sam_dacc_is_write_protected(SamDaccState *s, hwaddr offset)
{
    if (!(s->wpmr & DACC_WPMR_WPEN)) {
        return false;
    }

    /* Protected registers per DS60001527D §45: MR (0x04), TRIGR (0x08), ACR (0x94) */
    if (offset == DACC_MR || offset == DACC_TRIGR || offset == DACC_ACR) {
        s->wpsr = DACC_WPSR_WPVS | (((uint32_t)offset & 0xFF) << 8);
        return true;
    }

    return false;
}

static uint64_t sam_dacc_read(void *opaque, hwaddr offset, unsigned size)
{
    SamDaccState *s = SAM_DACC(opaque);
    uint32_t ret = 0;

    switch (offset) {
    case DACC_MR:
        ret = s->mr;
        break;
    case DACC_TRIGR:
        ret = s->trigr;
        break;
    case DACC_CHSR:
        ret = s->chsr;
        break;
    case DACC_IMR:
        ret = s->imr;
        break;
    case DACC_ISR:
        ret = s->isr;
        s->isr &= ~(DACC_INT_EOC0 | DACC_INT_EOC1);
        sam_dacc_update_irq(s);
        break;
    case DACC_ACR:
        ret = s->acr;
        break;
    case DACC_WPMR:
        ret = s->wpmr;
        break;
    case DACC_WPSR:
        ret = s->wpsr;
        /* Atomic clear-on-read for write protection violation status */
        s->wpsr = 0;
        break;
    case DACC_VERSION:
        ret = 0x00000101; /* DACC Silicon Version 1.0.1 */
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR, "sam_dacc: read from unhandled offset 0x%" HWADDR_PRIx "\n", offset);
        ret = 0;
        break;
    }

    return ret;
}

static void sam_dacc_emit_sample(SamDaccState *s, int ch, uint16_t raw)
{
    if (s->fifo_fd >= 0) {
        float volts = (raw * 3.3f) / 4095.0f;
        char buf[64];
        int len = snprintf(buf, sizeof(buf), "CH%d:%u,%.3fV\n", ch, (unsigned)raw, volts);
        if (len > 0) {
            ssize_t ret = write(s->fifo_fd, buf, len);
            (void)ret;
        }
    }
}

static void sam_dacc_write(void *opaque, hwaddr offset, uint64_t val64, unsigned size)
{
    SamDaccState *s = SAM_DACC(opaque);
    uint32_t val = (uint32_t)val64;

    /* Check Write Protection Lockout (NC-DACC-E70-02) */
    if (sam_dacc_is_write_protected(s, offset)) {
        return;
    }

    switch (offset) {
    case DACC_CR:
        if (val & DACC_CR_SWRST) {
            uint32_t saved_wpmr = s->wpmr;
            uint32_t saved_wpsr = s->wpsr;
            sam_dacc_reset_defaults(s);
            s->wpmr = saved_wpmr;
            s->wpsr = saved_wpsr;
        }
        break;

    case DACC_MR: {
        uint32_t next_mr = val & (DACC_MR_MAXS0 | DACC_MR_MAXS1 | DACC_MR_WORD |
                                  DACC_MR_ZERO | DACC_MR_DIFF | DACC_MR_PRESCALER_MASK);
        if (s->chsr != 0) {
            next_mr = (next_mr & ~DACC_MR_WORD) | (s->mr & DACC_MR_WORD);
        }
        s->mr = next_mr;
        break;
    }

    case DACC_TRIGR:
        s->trigr = val & 0x00770773U;
        break;

    case DACC_CHER:
        if (val & DACC_CH_CH0) {
            s->chsr |= DACC_CH_CH0 | DACC_CHSR_DACRDY0;
            s->isr |= DACC_INT_TXRDY0;
        }
        if (val & DACC_CH_CH1) {
            s->chsr |= DACC_CH_CH1 | DACC_CHSR_DACRDY1;
            s->isr |= DACC_INT_TXRDY1;
        }
        sam_dacc_update_irq(s);
        break;

    case DACC_CHDR:
        if (val & DACC_CH_CH0) {
            s->chsr &= ~(DACC_CH_CH0 | DACC_CHSR_DACRDY0);
            s->isr &= ~(DACC_INT_TXRDY0 | DACC_INT_EOC0);
        }
        if (val & DACC_CH_CH1) {
            s->chsr &= ~(DACC_CH_CH1 | DACC_CHSR_DACRDY1);
            s->isr &= ~(DACC_INT_TXRDY1 | DACC_INT_EOC1);
        }
        sam_dacc_update_irq(s);
        break;

    case DACC_CDR0:
    case DACC_CDR1: {
        int ch = (offset == DACC_CDR0) ? 0 : 1;

        /* Silicon Invariant NC-DACC-E70-01: Discard write if channel is disabled */
        if (ch == 0 && !(s->chsr & DACC_CH_CH0)) {
            break;
        }
        if (ch == 1 && !(s->chsr & DACC_CH_CH1)) {
            break;
        }

        s->cdr[ch] = val;

        if (s->mr & DACC_MR_WORD) {
            /* Word Transfer Mode: two 12-bit samples into selected channel's FIFO */
            uint16_t d0 = val & 0x0FFF;
            uint16_t d1 = (val >> 16) & 0x0FFF;
            s->ch_output[ch] = d1;
            s->isr |= (ch == 0) ? (DACC_INT_EOC0 | DACC_INT_TXRDY0) :
                                  (DACC_INT_EOC1 | DACC_INT_TXRDY1);
            sam_dacc_emit_sample(s, ch, d0);
            sam_dacc_emit_sample(s, ch, d1);
        } else {
            /* Single Half-Word Conversion */
            uint16_t data = val & 0x0FFF;
            if ((s->mr & DACC_MR_DIFF) && ch == 0) {
                /* Differential Mode: Channel 0 drives DACP, DACN is complementary */
                s->ch_output[0] = data;
                s->ch_output[1] = 0x0FFF - data;
                s->isr |= DACC_INT_EOC0 | DACC_INT_TXRDY0;
                sam_dacc_emit_sample(s, 0, s->ch_output[0]);
                sam_dacc_emit_sample(s, 1, s->ch_output[1]);
            } else {
                s->ch_output[ch] = data;
                s->isr |= (ch == 0) ? (DACC_INT_EOC0 | DACC_INT_TXRDY0) :
                                      (DACC_INT_EOC1 | DACC_INT_TXRDY1);
                sam_dacc_emit_sample(s, ch, data);
            }
        }

        /* Pulse DMA request line (handshake with XDMAC) */
        qemu_irq_pulse(s->dma_req);
        sam_dacc_update_irq(s);
        break;
    }

    case DACC_IER:
        s->imr |= (val & 0x33U);
        sam_dacc_update_irq(s);
        break;

    case DACC_IDR:
        s->imr &= ~(val & 0x33U);
        sam_dacc_update_irq(s);
        break;

    case DACC_ISR:
        /* Silicon Invariant NC-DACC-E70-03: ISR is Read-Only */
        break;

    case DACC_ACR:
        s->acr = val & 0x0F;
        break;

    case DACC_WPMR:
        if ((val & DACC_WPMR_WPKEY_MASK) == DACC_WPMR_WPKEY_PASSWD) {
            s->wpmr = (s->wpmr & ~DACC_WPMR_WPEN) | (val & DACC_WPMR_WPEN);
        } else if (s->wpmr & DACC_WPMR_WPEN) {
            s->wpsr = DACC_WPSR_WPVS | (0xE4U << 8);
        }
        break;

    default:
        qemu_log_mask(LOG_GUEST_ERROR, "sam_dacc: write to unhandled offset 0x%" HWADDR_PRIx "\n", offset);
        break;
    }
}

static const MemoryRegionOps sam_dacc_ops = {
    .read = sam_dacc_read,
    .write = sam_dacc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
};

static void sam_dacc_reset(DeviceState *dev)
{
    SamDaccState *s = SAM_DACC(dev);
    sam_dacc_reset_defaults(s);
}

static void sam_dacc_init(Object *obj)
{
    SamDaccState *s = SAM_DACC(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &sam_dacc_ops, s,
                          "sam-dacc", 0x100);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);

    qdev_init_gpio_out_named(DEVICE(obj), &s->dma_req, "dma-req", 1);
    s->fifo_fd = -1;
}

static void sam_dacc_realize(DeviceState *dev, Error **errp)
{
    SamDaccState *s = SAM_DACC(dev);
    const char *fifo_path = "/tmp/qemu_dac_out";

    /*
     * Preserve existing FIFO across QEMU reboots so external listeners
     * (such as OpenHantek or live visualizers) do not get disconnected
     * from an unlinked inode. Only create the FIFO node if it doesn't exist yet.
     */
    if (access(fifo_path, F_OK) != 0) {
        if (mkfifo(fifo_path, 0666) != 0 && errno != EEXIST) {
            /* If mkfifo fails, fallback silently */
        }
    }

    /* Open O_RDWR | O_NONBLOCK so FIFO does not block or close when readers disconnect */
    s->fifo_fd = open(fifo_path, O_RDWR | O_NONBLOCK);
    if (s->fifo_fd >= 0) {
        printf(">>> [QEMU DACC] Analog Output FIFO ready at %s\n", fifo_path);
        fflush(stdout);
    }
}

static const VMStateDescription vmstate_sam_dacc = {
    .name = "sam-dacc",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(mr, SamDaccState),
        VMSTATE_UINT32(trigr, SamDaccState),
        VMSTATE_UINT32(chsr, SamDaccState),
        VMSTATE_UINT32_ARRAY(cdr, SamDaccState, 2),
        VMSTATE_UINT32(imr, SamDaccState),
        VMSTATE_UINT32(isr, SamDaccState),
        VMSTATE_UINT32(acr, SamDaccState),
        VMSTATE_UINT32(wpmr, SamDaccState),
        VMSTATE_UINT32(wpsr, SamDaccState),
        VMSTATE_UINT16_ARRAY(ch_output, SamDaccState, 2),
        VMSTATE_END_OF_LIST()
    }
};

static void sam_dacc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = sam_dacc_realize;
    device_class_set_legacy_reset(dc, sam_dacc_reset);
    dc->vmsd = &vmstate_sam_dacc;
    dc->desc = "Microchip SAM E70 Dual 12-bit DACC";
}

static const TypeInfo sam_dacc_info = {
    .name          = TYPE_SAM_DACC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamDaccState),
    .instance_init = sam_dacc_init,
    .class_init    = sam_dacc_class_init,
};

static void sam_dacc_register_types(void)
{
    type_register_static(&sam_dacc_info);
}

type_init(sam_dacc_register_types)
