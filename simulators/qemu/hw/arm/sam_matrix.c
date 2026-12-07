/*
 * Microchip SAM Bus Matrix (MATRIX / HMATRIX) Peripheral Model
 *
 * Applicable to:
 * - ATSAME70 (Cortex-M7 AHB Bus Matrix @ 0x40088000)
 * - ATSAMD51 / PIC32CX (HSB Matrix @ 0x4100C000)
 *
 * Copyright (c) 2026 Francisco Betancourt
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/arm/sam_matrix.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static uint64_t sam_matrix_read(void *opaque, hwaddr offset, unsigned size)
{
    SamMatrixState *s = opaque;

    if (s->is_hmatrix) {
        /* HMATRIX on SAMD51 / PIC32CX */
        if (offset >= HMATRIX_PRS_BASE && offset < HMATRIX_PRS_BASE + (SAM_MATRIX_MAX_SLAVES * 8)) {
            unsigned idx = (offset - HMATRIX_PRS_BASE) >> 3;
            if ((offset & 4) == 0) {
                return s->pras[idx];
            } else {
                return s->prbs[idx];
            }
        }
        return 0;
    }

    /* ATSAME70 MATRIX */
    if (offset < 0x40) {
        unsigned idx = offset >> 2;
        if (idx < SAM_MATRIX_MAX_MASTERS) {
            return s->mcfg[idx];
        }
    } else if (offset >= 0x40 && offset < 0x80) {
        unsigned idx = (offset - 0x40) >> 2;
        if (idx < SAM_MATRIX_MAX_SLAVES) {
            return s->scfg[idx];
        }
    } else if (offset >= 0x80 && offset < 0x100) {
        unsigned idx = (offset - 0x80) >> 3;
        if (idx < SAM_MATRIX_MAX_SLAVES) {
            if ((offset & 4) == 0) {
                return s->pras[idx];
            } else {
                return s->prbs[idx];
            }
        }
    } else {
        switch (offset) {
        case MATRIX_MRCR:
            return s->mrcr;
        case MATRIX_CCFG_CAN0:
            return s->ccfg_can0;
        case MATRIX_CCFG_SYSIO:
            return s->ccfg_sysio;
        case MATRIX_CCFG_PCCR:
            return s->ccfg_pccr;
        case MATRIX_CCFG_DYNCKG:
            return s->ccfg_dynckg;
        case MATRIX_CCFG_USBMR:
            return s->ccfg_usbmr;
        case MATRIX_CCFG_SMCNFCS:
            return s->ccfg_smcnfcs;
        case MATRIX_WPMR:
            return s->wpmr & MATRIX_WPMR_WPEN; /* WPKEY reads as 0 */
        case MATRIX_WPSR:
        {
            uint32_t val = s->wpsr;
            /* Read-to-Clear (RC) */
            s->wpsr = 0;
            return val;
        }
        case 0x1FC: /* MATRIX_VERSION */
            return 0x00000333U;
        default:
            break;
        }
    }

    return 0;
}

static void sam_matrix_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    SamMatrixState *s = opaque;
    uint32_t val32 = value;

    if (s->is_hmatrix) {
        /* HMATRIX on SAMD51 / PIC32CX */
        if (offset >= HMATRIX_PRS_BASE && offset < HMATRIX_PRS_BASE + (SAM_MATRIX_MAX_SLAVES * 8)) {
            unsigned idx = (offset - HMATRIX_PRS_BASE) >> 3;
            if ((offset & 4) == 0) {
                s->pras[idx] = val32 & 0x33333333U;
            } else {
                s->prbs[idx] = val32;
            }
        }
        return;
    }

    /* ATSAME70 MATRIX */
    if (offset == MATRIX_WPMR) {
        if ((val32 & 0xFFFFFF00) == MATRIX_WPMR_WPKEY) {
            s->wpmr = val32 & MATRIX_WPMR_WPEN;
        } else if (s->wpmr & MATRIX_WPMR_WPEN) {
            s->wpsr = MATRIX_WPSR_WPVS | (((uint32_t)offset & 0xFFFF) << 8);
            qemu_log_mask(LOG_GUEST_ERROR,
                          "ATSAME70 MATRIX: WPMR invalid key violation 0x%08x\n", val32);
        }
        return;
    }

    if (offset == MATRIX_WPSR) {
        return; /* Strictly Read-Only */
    }

    /* Check Write-Protection on ATSAME70 MATRIX */
    if (s->wpmr & MATRIX_WPMR_WPEN) {
        s->wpsr = MATRIX_WPSR_WPVS | (((uint32_t)offset & 0xFFFF) << 8);
        qemu_log_mask(LOG_GUEST_ERROR,
                      "ATSAME70 MATRIX: Write Protection violation at offset 0x%04x\n",
                      (uint32_t)offset);
        return;
    }

    if (offset < 0x40) {
        unsigned idx = offset >> 2;
        if (idx < SAM_MATRIX_MAX_MASTERS) {
            s->mcfg[idx] = val32;
        }
    } else if (offset >= 0x40 && offset < 0x80) {
        unsigned idx = (offset - 0x40) >> 2;
        if (idx < SAM_MATRIX_MAX_SLAVES) {
            s->scfg[idx] = val32 & 0x003F01FFU;
        }
    } else if (offset >= 0x80 && offset < 0x100) {
        unsigned idx = (offset - 0x80) >> 3;
        if (idx < SAM_MATRIX_MAX_SLAVES) {
            if ((offset & 4) == 0) {
                s->pras[idx] = val32 & 0x33333333U;
            } else {
                s->prbs[idx] = val32;
            }
        }
    } else {
        switch (offset) {
        case MATRIX_MRCR:
            s->mrcr = val32;
            break;
        case MATRIX_CCFG_CAN0:
            s->ccfg_can0 = (val32 & 0xFFFF0000U) | (s->ccfg_can0 & 0x0000FFFFU);
            break;
        case MATRIX_CCFG_SYSIO:
            s->ccfg_sysio = val32;
            break;
        case MATRIX_CCFG_PCCR:
            s->ccfg_pccr = val32;
            break;
        case MATRIX_CCFG_DYNCKG:
            s->ccfg_dynckg = val32 & 0x00000007U;
            break;
        case MATRIX_CCFG_USBMR:
            s->ccfg_usbmr = val32 & 0x00000001U;
            break;
        case MATRIX_CCFG_SMCNFCS:
            s->ccfg_smcnfcs = val32 & 0x0000001FU;
            break;
        default:
            break;
        }
    }
}

static const MemoryRegionOps sam_matrix_ops = {
    .read = sam_matrix_read,
    .write = sam_matrix_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

static void sam_matrix_reset(DeviceState *dev)
{
    SamMatrixState *s = SAM_MATRIX(dev);
    int i;

    for (i = 0; i < SAM_MATRIX_MAX_MASTERS; i++) {
        s->mcfg[i] = (i == 0) ? 1U : 0U;
    }
    for (i = 0; i < SAM_MATRIX_MAX_SLAVES; i++) {
        s->scfg[i] = 0x000001FFU; /* Default SLOT_CYCLE=0x1FF, Round-Robin */
        s->pras[i] = (i <= 2) ? 0x00000222U : 0U;
        s->prbs[i] = 0;
    }
    s->mrcr = 0;
    s->ccfg_can0 = 0x2040019DU;
    s->ccfg_sysio = 0x20400000U;
    s->ccfg_pccr = 0x00022224U;
    s->ccfg_dynckg = 0x00000000U;
    s->ccfg_usbmr = 0;
    s->ccfg_smcnfcs = 0;
    s->wpmr = 0;
    s->wpsr = 0;
}

static void sam_matrix_init(Object *obj)
{
    SamMatrixState *s = SAM_MATRIX(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &sam_matrix_ops, s,
                          TYPE_SAM_MATRIX, 0x200);
    sysbus_init_mmio(sbd, &s->iomem);
}

static const Property sam_matrix_properties[] = {
    DEFINE_PROP_BOOL("is-hmatrix", SamMatrixState, is_hmatrix, false),
};

static const VMStateDescription vmstate_sam_matrix = {
    .name = "sam-matrix",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(is_hmatrix, SamMatrixState),
        VMSTATE_UINT32_ARRAY(mcfg, SamMatrixState, SAM_MATRIX_MAX_MASTERS),
        VMSTATE_UINT32_ARRAY(scfg, SamMatrixState, SAM_MATRIX_MAX_SLAVES),
        VMSTATE_UINT32_ARRAY(pras, SamMatrixState, SAM_MATRIX_MAX_SLAVES),
        VMSTATE_UINT32_ARRAY(prbs, SamMatrixState, SAM_MATRIX_MAX_SLAVES),
        VMSTATE_UINT32(mrcr, SamMatrixState),
        VMSTATE_UINT32(ccfg_can0, SamMatrixState),
        VMSTATE_UINT32(ccfg_sysio, SamMatrixState),
        VMSTATE_UINT32(ccfg_pccr, SamMatrixState),
        VMSTATE_UINT32(ccfg_dynckg, SamMatrixState),
        VMSTATE_UINT32(ccfg_usbmr, SamMatrixState),
        VMSTATE_UINT32(ccfg_smcnfcs, SamMatrixState),
        VMSTATE_UINT32(wpmr, SamMatrixState),
        VMSTATE_UINT32(wpsr, SamMatrixState),
        VMSTATE_END_OF_LIST()
    }
};

static void sam_matrix_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, sam_matrix_reset);
    device_class_set_props(dc, sam_matrix_properties);
    dc->vmsd = &vmstate_sam_matrix;
}

static const TypeInfo sam_matrix_info = {
    .name          = TYPE_SAM_MATRIX,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamMatrixState),
    .instance_init = sam_matrix_init,
    .class_init    = sam_matrix_class_init,
};

static void sam_matrix_register_types(void)
{
    type_register_static(&sam_matrix_info);
}

type_init(sam_matrix_register_types)
