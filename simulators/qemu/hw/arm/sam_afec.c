/*
 * Microchip SAM E70 Analog Front End Controller (AFEC) Implementation
 *
 * Implements 12-bit SAR ADC with DRDY signaling and DMA request handshake.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/sam_afec.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* AFEC Register Offsets */
#define AFEC_CR    0x00
#define AFEC_MR    0x04
#define AFEC_EMR   0x08
#define AFEC_SEQ1R 0x0C
#define AFEC_SEQ2R 0x10
#define AFEC_CHER  0x14
#define AFEC_CHDR  0x18
#define AFEC_CHSR  0x1C
#define AFEC_LCDR  0x20
#define AFEC_IER   0x24
#define AFEC_IDR   0x28
#define AFEC_IMR   0x2C
#define AFEC_ISR   0x30
#define AFEC_OVER  0x4C
#define AFEC_CWR   0x50
#define AFEC_CGR   0x54
#define AFEC_SHMR  0x58
#define AFEC_DIFFR 0x60
#define AFEC_CSELR 0x64
#define AFEC_CDR   0x68
#define AFEC_COCR    0x6C
#define AFEC_TEMPMR  0x70
#define AFEC_TEMPCWR 0x74
#define AFEC_ACR     0x94
#define AFEC_COSR    0xD0
#define AFEC_CVR     0xD4
#define AFEC_CEOCFR  0xD8
#define AFEC_WPMR  0xE4
#define AFEC_WPSR  0xE8
#define AFEC_VER   0xFC
#define AFEC_WPKEY 0x414443

/* ISR Status Bits */
#define AFEC_ISR_DRDY  (1U << 24)
#define AFEC_ISR_GOVRE (1U << 25)

static void sam_afec_update_irq(SamAFECState *s)
{
    bool level = (s->isr & s->imr) != 0;
    qemu_set_irq(s->irq, level ? 1 : 0);
}

static void sam_afec_execute_conversion(SamAFECState *s)
{
    if (s->isr & AFEC_ISR_DRDY) {
        s->isr |= (1U << 25); /* GOVRE: General Overrun Error per DS60001527D §52.6.4 */
    }
    /* Find enabled channels to convert */
    for (int ch = 0; ch < SAM_AFEC_NUM_CHANNELS; ch++) {
        if (s->chsr & (1U << ch)) {
            if (s->isr & (1U << ch)) {
                s->over |= (1U << ch); /* Channel overrun */
            }
            uint16_t sample;
            if (ch == 0) {
                sample = 0x07F8; /* 1.64V Nominal CH0 */
            } else if (ch == 1) {
                sample = 0x0BF0; /* 2.46V Nominal CH1 */
            } else {
                sample = 0x0800; /* 1.65V Mid Scale */
            }

            s->cdr[ch] = sample;
            s->lcdr = sample | ((s->emr & (1U << 24)) ? (((uint32_t)ch) << 24) : 0U); /* CHNB[27:24] when TAG=1 per DS60001527D §52.7.8 */
            s->isr |= (1U << ch); /* End of Conversion (EOC) */
        }
    }

    s->isr |= AFEC_ISR_DRDY;
    sam_afec_update_irq(s);

    /* Assert DMA Request to central XDMAC */
    qemu_set_irq(s->dma_req, 1);
}

static uint64_t sam_afec_read(void *opaque, hwaddr offset, unsigned size)
{
    SamAFECState *s = opaque;

    switch (offset) {
    case AFEC_CR:    return 0; /* Write-Only per DS60001527D §52.7.1 */
    case AFEC_MR:    return s->mr;
    case AFEC_EMR:   return s->emr;
    case AFEC_SEQ1R: return s->seq1r;
    case AFEC_SEQ2R: return s->seq2r;
    case AFEC_CHSR:  return s->chsr;
    case AFEC_LCDR: {
        uint32_t val = s->lcdr;
        /* Hardware Side-Effect: Reading LCDR clears DRDY and deasserts DMA Request */
        s->isr &= ~AFEC_ISR_DRDY;
        qemu_set_irq(s->dma_req, 0);
        sam_afec_update_irq(s);
        return val;
    }
    case AFEC_IMR:   return s->imr;
    case AFEC_ISR: {
        uint32_t val = s->isr;
        s->isr &= ~(1U << 25); /* GOVRE is cleared on read of AFEC_ISR */
        sam_afec_update_irq(s);
        return val;
    }
    case AFEC_OVER: {
        uint32_t val = s->over;
        s->over = 0; /* OVER flags are cleared on read of AFEC_OVER */
        return val;
    }
    case AFEC_CWR:   return s->cwr;
    case AFEC_CGR:   return s->cgr;
    case AFEC_SHMR:  return s->shmr;
    case AFEC_DIFFR: return s->diffr;
    case AFEC_CSELR: return s->cselr;
    case AFEC_CDR: {
        uint32_t ch = s->cselr & 0x0FU;
        if (ch >= SAM_AFEC_NUM_CHANNELS) {
            return 0;
        }
        s->isr &= ~(1U << ch);
        sam_afec_update_irq(s);
        return s->cdr[ch];
    }
    case AFEC_COCR: {
        uint32_t ch = s->cselr & 0x0FU;
        return (ch < SAM_AFEC_NUM_CHANNELS) ? s->cocr[ch] : 0U;
    }
    case AFEC_WPMR:  return s->wpen; /* WPKEY reads as 0 per DS60001527 */
    case AFEC_TEMPMR:  return s->tempmr;
    case AFEC_TEMPCWR: return s->tempcwr;
    case AFEC_ACR:     return s->acr;
    case AFEC_COSR:    return s->cosr;
    case AFEC_CVR:     return s->cvr;
    case AFEC_CEOCFR:  return s->ceocfr;
    case AFEC_VER:     return 0x00000102U;
    case AFEC_WPSR: {
        uint32_t val = s->wpsr;
        s->wpsr = 0; /* Read-to-clear: clears WPVS and WPVSRC */
        return val;
    }
    default:         return 0;
    }
}

static void sam_afec_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    SamAFECState *s = opaque;
    uint32_t val32 = (uint32_t)value;

    /*
     * Silicon Rule: Read-Only Data Registers.
     * AFEC_CDR and AFEC_LCDR are strictly Read-Only conversion output registers.
     */
    if (offset == AFEC_CDR || offset == AFEC_LCDR || offset == AFEC_WPSR) {
        return;
    }

    if (offset == AFEC_WPMR) {
        uint32_t key = (val32 >> 8) & 0xFFFFFF;
        if (key == AFEC_WPKEY) {
            s->wpen = val32 & 0x01;
        } else if (s->wpen) {
            s->wpsr = (((uint32_t)AFEC_WPMR & 0xFFFF) << 8) | 1U;
        }
        return;
    }

    /*
     * Silicon Rule: Write Protection Mode.
     * Note: AFEC_CSELR is NOT write-protected (Errata 2.1).
     */
    if (s->wpen) {
        if (offset == AFEC_MR || offset == AFEC_EMR || offset == AFEC_SEQ1R ||
            offset == AFEC_SEQ2R || offset == AFEC_CHER || offset == AFEC_CHDR ||
            offset == AFEC_CWR || offset == AFEC_CGR || offset == AFEC_SHMR ||
            offset == AFEC_DIFFR || offset == AFEC_COCR || offset == AFEC_TEMPMR ||
            offset == AFEC_TEMPCWR || offset == AFEC_ACR) {
            s->wpsr = (((uint32_t)offset & 0xFFFF) << 8) | 1U;
            return;
        }
    }

    switch (offset) {
    case AFEC_CR:
        s->cr = val32;
        if (val32 & 0x01) { /* SWRST (preserves WPMR/WPSR) */
            uint32_t saved_wpen = s->wpen;
            uint32_t saved_wpsr = s->wpsr;
            device_cold_reset(DEVICE(s));
            s->wpen = saved_wpen;
            s->wpsr = saved_wpsr;
            return;
        }
        if (val32 & 0x02) { /* START */
            sam_afec_execute_conversion(s);
        }
        break;
    case AFEC_MR:
        s->mr = val32 & 0xBF8FFFEEU;
        break;
    case AFEC_EMR:
        s->emr = val32 & 0x330732FBU;
        break;
    case AFEC_SEQ1R:
        s->seq1r = val32;
        break;
    case AFEC_SEQ2R:
        s->seq2r = val32 & 0x0000FFFFU;
        break;
    case AFEC_CHER:
        s->chsr |= (val32 & 0xFFFU);
        break;
    case AFEC_CHDR:
        s->chsr &= ~(val32 & 0xFFFU);
        break;
    case AFEC_IER:
        s->imr |= val32;
        sam_afec_update_irq(s);
        break;
    case AFEC_IDR:
        s->imr &= ~val32;
        sam_afec_update_irq(s);
        break;
    case AFEC_CWR:
        s->cwr = val32 & 0x0FFF0FFFU;
        break;
    case AFEC_CGR:
        s->cgr = val32 & 0x00FFFFFFU;
        break;
    case AFEC_SHMR:
        s->shmr = val32 & 0x00000FFFU;
        break;
    case AFEC_DIFFR:
        s->diffr = val32 & 0x00000FFFU;
        break;
    case AFEC_CSELR:
        s->cselr = val32 & 0x0FU;
        break;
    case AFEC_ACR:
        s->acr = val32 & 0x00000303U;
        break;
    case AFEC_TEMPMR:
        s->tempmr = val32 & 0x31U;
        break;
    case AFEC_TEMPCWR:
        s->tempcwr = val32 & 0x0FFF0FFFU;
        break;
    case AFEC_COSR:
        s->cosr = val32 & 0x1FU;
        break;
    case AFEC_CVR:
        s->cvr = val32 & 0x0FFF0FFFU;
        break;
    case AFEC_CEOCFR:
        s->ceocfr = val32 & 0xFFFU;
        break;
    case AFEC_COCR: {
        uint32_t ch = s->cselr & 0x0FU;
        if (ch < SAM_AFEC_NUM_CHANNELS) {
            s->cocr[ch] = val32 & 0x3FFU;
        }
        break;
    }
    default:
        break;
    }
}

static const MemoryRegionOps sam_afec_ops = {
    .read = sam_afec_read,
    .write = sam_afec_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void sam_afec_reset(DeviceState *dev)
{
    SamAFECState *s = SAM_AFEC(dev);

    s->cr = 0;
    s->mr = 0;
    s->emr = 0;
    s->seq1r = 0;
    s->seq2r = 0;
    s->chsr = 0;
    s->lcdr = 0;
    s->imr = 0;
    s->isr = 0;
    s->over = 0;
    s->cwr = 0;
    s->cgr = 0;
    s->shmr = 0;
    s->diffr = 0;
    s->cselr = 0;
    s->tempmr = 0;
    s->tempcwr = 0;
    s->acr = 0x00000100U; /* IBCTL = 1 per DS60001527D §52.7.19 */
    s->cosr = 0;
    s->cvr = 0;
    s->ceocfr = 0;
    memset(s->cocr, 0, sizeof(s->cocr));
    s->wpen = 0;
    s->wpsr = 0;
    memset(s->cdr, 0, sizeof(s->cdr));

    qemu_set_irq(s->irq, 0);
    qemu_set_irq(s->dma_req, 0);
}

static void sam_afec_init(Object *obj)
{
    SamAFECState *s = SAM_AFEC(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &sam_afec_ops, s,
                          "sam.afec", 0x100);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);

    qdev_init_gpio_out_named(DEVICE(s), &s->dma_req, "dma-req", 1);
}

static const VMStateDescription vmstate_sam_afec = {
    .name = "sam_afec",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(cr, SamAFECState),
        VMSTATE_UINT32(mr, SamAFECState),
        VMSTATE_UINT32(emr, SamAFECState),
        VMSTATE_UINT32(seq1r, SamAFECState),
        VMSTATE_UINT32(seq2r, SamAFECState),
        VMSTATE_UINT32(chsr, SamAFECState),
        VMSTATE_UINT32(lcdr, SamAFECState),
        VMSTATE_UINT32(imr, SamAFECState),
        VMSTATE_UINT32(isr, SamAFECState),
        VMSTATE_UINT32(over, SamAFECState),
        VMSTATE_UINT32(cwr, SamAFECState),
        VMSTATE_UINT32(cgr, SamAFECState),
        VMSTATE_UINT32(diffr, SamAFECState),
        VMSTATE_UINT32(cselr, SamAFECState),
        VMSTATE_UINT32_ARRAY(cocr, SamAFECState, SAM_AFEC_NUM_CHANNELS),
        VMSTATE_UINT32_ARRAY(cdr, SamAFECState, SAM_AFEC_NUM_CHANNELS),
        VMSTATE_UINT32(wpen, SamAFECState),
        VMSTATE_UINT32(wpsr, SamAFECState),
        VMSTATE_END_OF_LIST()
    }
};

static void sam_afec_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, sam_afec_reset);
    dc->vmsd = &vmstate_sam_afec;
}

static const TypeInfo sam_afec_info = {
    .name          = TYPE_SAM_AFEC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamAFECState),
    .instance_init = sam_afec_init,
    .class_init    = sam_afec_class_init,
};

static void sam_afec_register_types(void)
{
    type_register_static(&sam_afec_info);
}

type_init(sam_afec_register_types)
