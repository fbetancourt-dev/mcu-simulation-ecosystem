/*
 * NXP Kinetis 16-bit SAR ADC & Programmable Delay Block (PDB)
 *
 * Implements ADC0/ADC1 channel sampling, hardware averaging registers, and
 * PDB trigger logic for Kinetis K64F / K66F.
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/arm/kinetis_adc.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* ========================================================================= */
/* Kinetis ADC Implementation                                                */
/* ========================================================================= */

static uint64_t kinetis_adc_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisAdcState *s = KINETIS_ADC(opaque);

    switch (offset) {
    case KINETIS_ADC_SC1A:
        return s->sc1a;
    case KINETIS_ADC_SC1B:
        return s->sc1b;
    case KINETIS_ADC_CFG1:
    case 0x40:
        return s->cfg1;
    case KINETIS_ADC_CFG2:
    case 0x44:
        return s->cfg2;
    case KINETIS_ADC_RA:
        /* Reading RA clears COCO bit and lowers IRQ */
        s->sc1a &= ~0x80;
        qemu_set_irq(s->irq, 0);
        return s->ra;
    case KINETIS_ADC_RB:
        s->sc1b &= ~0x80;
        return s->rb;
    case KINETIS_ADC_CV1:
        return s->cv1;
    case KINETIS_ADC_CV2:
        return s->cv2;
    case KINETIS_ADC_SC2:
    case 0x90:
        return s->sc2;
    case KINETIS_ADC_SC3:
    case 0x94:
        return s->sc3;
    case KINETIS_ADC_PDR:
        return s->pdr;
    default:
        return 0;
    }
}

static void kinetis_adc_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    KinetisAdcState *s = KINETIS_ADC(opaque);

    switch (offset) {
    case KINETIS_ADC_SC1A: {
        s->sc1a = val & 0xFF;
        uint32_t ch = val & 0x1F;

        if (ch != 0x1F) {
            /* Autonomous Conversion: determine sample value based on channel */
            uint32_t sample = 0;
            switch (ch) {
            case 0:
                sample = 0x0800; /* 1.65V mid-scale */
                break;
            case 1:
                sample = 0x0C00; /* 2.47V */
                break;
            case 2:
                sample = 0x0FFF; /* 3.30V */
                break;
            case 3:
                sample = 0x0200; /* 0.41V */
                break;
            default:
                sample = 0x0800 + (ch * 0x20);
                break;
            }

            s->ra = sample;
            s->sc1a |= 0x80; /* COCO = 1 */

            if (s->sc1a & 0x40) { /* AIEN Interrupt Enable */
                qemu_set_irq(s->irq, 1);
            }
            if (s->sc2 & 0x04) {  /* DMAEN DMA Enable */
                qemu_irq_pulse(s->dma_req);
            }
        }
        break;
    }
    case KINETIS_ADC_SC1B:
        s->sc1b = val & 0xFF;
        break;
    case KINETIS_ADC_CFG1:
    case 0x40:
        s->cfg1 = val;
        break;
    case KINETIS_ADC_CFG2:
    case 0x44:
        s->cfg2 = val;
        break;
    case KINETIS_ADC_CV1:
        s->cv1 = val;
        break;
    case KINETIS_ADC_CV2:
        s->cv2 = val;
        break;
    case KINETIS_ADC_SC2:
    case 0x90:
        s->sc2 = val;
        break;
    case KINETIS_ADC_SC3:
    case 0x94:
        s->sc3 = val;
        if (s->sc3 & 0x80) {
            /* Auto-complete calibration */
            s->sc3 &= ~0x80;
        }
        break;
    case KINETIS_ADC_PDR:
        s->pdr = val;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_adc_ops = {
    .read = kinetis_adc_read,
    .write = kinetis_adc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void kinetis_adc_reset(DeviceState *dev)
{
    KinetisAdcState *s = KINETIS_ADC(dev);

    s->sc1a = 0x1F; /* Module disabled */
    s->sc1b = 0x1F;
    s->cfg1 = 0;
    s->cfg2 = 0;
    s->ra = 0;
    s->rb = 0;
    s->cv1 = 0;
    s->cv2 = 0;
    s->sc2 = 0;
    s->sc3 = 0;
    s->pdr = 0;

    qemu_set_irq(s->irq, 0);
}

static void kinetis_adc_init(Object *obj)
{
    KinetisAdcState *s = KINETIS_ADC(obj);
    SysBusDevice *d = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->mmio, obj, &kinetis_adc_ops, s,
                          "kinetis-adc", 0x100);
    sysbus_init_mmio(d, &s->mmio);
    sysbus_init_irq(d, &s->irq);
    sysbus_init_irq(d, &s->dma_req);
}

static const VMStateDescription vmstate_kinetis_adc = {
    .name = "kinetis-adc",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(sc1a, KinetisAdcState),
        VMSTATE_UINT32(sc1b, KinetisAdcState),
        VMSTATE_UINT32(cfg1, KinetisAdcState),
        VMSTATE_UINT32(cfg2, KinetisAdcState),
        VMSTATE_UINT32(ra, KinetisAdcState),
        VMSTATE_UINT32(rb, KinetisAdcState),
        VMSTATE_UINT32(cv1, KinetisAdcState),
        VMSTATE_UINT32(cv2, KinetisAdcState),
        VMSTATE_UINT32(sc2, KinetisAdcState),
        VMSTATE_UINT32(sc3, KinetisAdcState),
        VMSTATE_UINT32(pdr, KinetisAdcState),
        VMSTATE_END_OF_LIST()
    }
};

static void kinetis_adc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, kinetis_adc_reset);
    dc->vmsd = &vmstate_kinetis_adc;
}

static const TypeInfo kinetis_adc_info = {
    .name          = TYPE_KINETIS_ADC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisAdcState),
    .instance_init = kinetis_adc_init,
    .class_init    = kinetis_adc_class_init,
};

/* ========================================================================= */
/* Kinetis PDB Implementation                                                */
/* ========================================================================= */

static uint64_t kinetis_pdb_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisPdbState *s = KINETIS_PDB(opaque);

    switch (offset) {
    case KINETIS_PDB_SC:
        return s->sc;
    case KINETIS_PDB_MOD:
        return s->mod;
    case KINETIS_PDB_CNT:
        return s->cnt;
    case KINETIS_PDB_IDLY:
        return s->idly;
    case KINETIS_PDB_CH0C1:
        return s->ch0c1;
    case KINETIS_PDB_CH0S:
        return s->ch0s;
    case KINETIS_PDB_CH0DLY0:
        return s->ch0dly0;
    default:
        return 0;
    }
}

static void kinetis_pdb_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    KinetisPdbState *s = KINETIS_PDB(opaque);

    switch (offset) {
    case KINETIS_PDB_SC: {
        uint32_t old_sc = s->sc;
        bool old_pdbif = (old_sc & (1U << 6)) != 0;
        bool new_pdben = (val & (1U << 7)) != 0;

        /* PDBEN Gating */
        if (!new_pdben) {
            /* Disabling PDB freezes/clears counter, clears PDBIF and LDOK */
            s->cnt = 0;
            s->sc = val & ~((1U << 6) | (1U << 0) | (1U << 16));
            qemu_set_irq(s->irq, 0);
            return;
        }

        /* LDOK Gating: only accepted when PDBEN=1 */
        bool ldok_req = (val & (1U << 0)) != 0;

        /* PDBIF is w0c (Write 0 to Clear): writing 0 clears, writing 1 preserves */
        bool write_bit6 = (val & (1U << 6)) != 0;
        bool new_pdbif = old_pdbif;
        if (!write_bit6) {
            new_pdbif = false; /* Explicitly cleared by writing 0 */
        }

        /* SWTRIG (bit 16): Write-only. If TRGSEL=1111 (bits 11:8 = 0xF), trigger sequence */
        if ((val & (1U << 16)) && ((val & 0x0F00) == 0x0F00)) {
            new_pdbif = true; /* Trigger sequence asserts PDBIF */
        }

        /* Assemble new SC register state (SWTRIG bit 16 always reads as 0) */
        s->sc = (val & 0xFFFF) & ~(1U << 6);
        if (new_pdbif) {
            s->sc |= (1U << 6);
        }
        if (ldok_req) {
            s->sc |= (1U << 0);
        }

        /* Update IRQ line */
        if ((s->sc & (1U << 6)) && (s->sc & (1U << 5))) {
            qemu_set_irq(s->irq, 1);
        } else {
            qemu_set_irq(s->irq, 0);
        }
        break;
    }
    case KINETIS_PDB_MOD:
        s->mod = val;
        break;
    case KINETIS_PDB_CNT:
        /* Silicon Rule: PDBx_CNT is strictly Read-Only. Direct software writes are discarded. */
        return;
    case KINETIS_PDB_IDLY:
        s->idly = val;
        break;
    case KINETIS_PDB_CH0C1:
        s->ch0c1 = val;
        break;
    case KINETIS_PDB_CH0S:
        /* Silicon Rule: ERR[7:0] and CF[7:0] are w0c (Write 0 to Clear) */
        s->ch0s &= (uint32_t)val;
        break;
    case KINETIS_PDB_CH0DLY0:
        s->ch0dly0 = val;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_pdb_ops = {
    .read = kinetis_pdb_read,
    .write = kinetis_pdb_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void kinetis_pdb_reset(DeviceState *dev)
{
    KinetisPdbState *s = KINETIS_PDB(dev);

    s->sc = 0;
    s->mod = 0;
    s->cnt = 0;
    s->idly = 0;
    s->ch0c1 = 0;
    s->ch0s = 0;
    s->ch0dly0 = 0;

    qemu_set_irq(s->irq, 0);
}

static void kinetis_pdb_init(Object *obj)
{
    KinetisPdbState *s = KINETIS_PDB(obj);
    SysBusDevice *d = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->mmio, obj, &kinetis_pdb_ops, s,
                          "kinetis-pdb", 0x100);
    sysbus_init_mmio(d, &s->mmio);
    sysbus_init_irq(d, &s->irq);
}

static const VMStateDescription vmstate_kinetis_pdb = {
    .name = "kinetis-pdb",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(sc, KinetisPdbState),
        VMSTATE_UINT32(mod, KinetisPdbState),
        VMSTATE_UINT32(cnt, KinetisPdbState),
        VMSTATE_UINT32(idly, KinetisPdbState),
        VMSTATE_UINT32(ch0c1, KinetisPdbState),
        VMSTATE_UINT32(ch0s, KinetisPdbState),
        VMSTATE_UINT32(ch0dly0, KinetisPdbState),
        VMSTATE_END_OF_LIST()
    }
};

static void kinetis_pdb_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, kinetis_pdb_reset);
    dc->vmsd = &vmstate_kinetis_pdb;
}

static const TypeInfo kinetis_pdb_info = {
    .name          = TYPE_KINETIS_PDB,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisPdbState),
    .instance_init = kinetis_pdb_init,
    .class_init    = kinetis_pdb_class_init,
};

static void kinetis_adc_register_types(void)
{
    type_register_static(&kinetis_adc_info);
    type_register_static(&kinetis_pdb_info);
}

type_init(kinetis_adc_register_types)
