/*
 * Microchip SAM E70 / S70 / V71 Bosch M_CAN (CAN-FD) Controller
 *
 * Implements Bosch M_CAN 3.2.1 silicon behavior including endianness check,
 * initialization handshake, loopback test mode, and RX FIFO0 events.
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/arm/sam_mcan.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static void sam_mcan_update_irq(SamMCANState *s)
{
    uint32_t active = s->ir & s->ie;
    uint32_t line0 = active & ~s->ils;
    uint32_t line1 = active & s->ils;

    qemu_set_irq(s->irq[0], (s->ile & 0x01) && line0 ? 1 : 0);
    qemu_set_irq(s->irq[1], (s->ile & 0x02) && line1 ? 1 : 0);
}

static uint64_t sam_mcan_read(void *opaque, hwaddr offset, unsigned size)
{
    SamMCANState *s = SAM_MCAN(opaque);

    if (offset >= 0x100 && offset < 0x2000) {
        uint32_t idx = (offset - 0x100) / 4;
        if (idx < ARRAY_SIZE(s->msg_ram)) {
            return s->msg_ram[idx];
        }
        return 0;
    }

    switch (offset) {
    case MCAN_CREL:
        return s->crel;
    case MCAN_ENDN:
        return s->endn;
    case MCAN_DBTP:
        return s->dbtp;
    case MCAN_TEST:
        return s->test;
    case MCAN_RWD:
        return s->rwd;
    case MCAN_CCCR:
        return s->cccr;
    case MCAN_NBTP:
        return s->nbtp;
    case MCAN_TSCC:
        return s->tscc;
    case MCAN_TSCV:
        return s->tscv;
    case MCAN_TOCC:
        return s->tocc;
    case MCAN_TOCV:
        return s->tocv;
    case MCAN_ECR:
        return s->ecr;
    case MCAN_PSR:
    {
        uint32_t val = s->psr;
        /* Reading MCAN_PSR clears PXE/RFDF/RBRS/RESI and resets DLEC/LEC to 7 per DS60001527D §49.6.14 */
        s->psr = (s->psr & ~0x7F07U) | 0x0707U;
        return val;
    }
    case MCAN_TDCR:
        return s->tdcr;
    case MCAN_IR:
        return s->ir;
    case MCAN_IE:
        return s->ie;
    case MCAN_ILS:
        return s->ils;
    case MCAN_ILE:
        return s->ile;
    case MCAN_RXF0C:
        return s->rxf0c;
    case MCAN_RXF0S:
        return s->rxf0s;
    case MCAN_RXF0A:
        return s->rxf0a;
    case MCAN_RXBC:
        return s->rxbc;
    case MCAN_RXF1C:
        return s->rxf1c;
    case MCAN_RXF1S:
        return s->rxf1s;
    case MCAN_RXF1A:
        return s->rxf1a;
    case MCAN_TXBC:
        return s->txbc;
    case MCAN_TXFQS:
        return s->txfqs;
    case 0xCC: /* MCAN_TXBRP */
        return 0;
    case MCAN_TXBAR:
        return s->txbar;
    case MCAN_TXBCR:
        return s->txbcr;
    case MCAN_TXBTO:
        return s->txbto;
    case MCAN_TXBCF:
        return s->txbcf;
    case MCAN_TXBTIE:
        return s->txbtie;
    case MCAN_GFC:
        return s->gfc;
    case MCAN_SIDFC:
        return s->sidfc;
    case MCAN_XIDFC:
        return s->xidfc;
    case MCAN_XIDAM:
        return s->xidam;
    case MCAN_HPMS:
        return s->hpms;
    case MCAN_NDAT1:
        return s->ndat1;
    case MCAN_NDAT2:
        return s->ndat2;
    case MCAN_RXESC:
        return s->rxesc;
    case MCAN_TXESC:
        return s->txesc;
    case MCAN_TXBCIE:
        return s->txbcie;
    case MCAN_TXEFC:
        return s->txefc;
    case MCAN_TXEFS:
        return s->txefs;
    case MCAN_TXEFA:
        return s->txefa;
    default:
        return 0;
    }
}

static void sam_mcan_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    SamMCANState *s = SAM_MCAN(opaque);

    if (offset >= 0x100 && offset < 0x2000) {
        uint32_t idx = (offset - 0x100) / 4;
        if (idx < ARRAY_SIZE(s->msg_ram)) {
            s->msg_ram[idx] = val;
        }
        return;
    }

    switch (offset) {
    case MCAN_CREL:
    case MCAN_ENDN:
        /* Read-only identification registers */
        break;
    case MCAN_DBTP:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->dbtp = val & 0x009F1FFFU;
        }
        break;
    case MCAN_TEST:
        if (s->cccr & (1U << 7)) {
            s->test = val & 0x00000070U;
        }
        break;
    case MCAN_RWD:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->rwd = val & 0x000000FFU;
        }
        break;
    case MCAN_CCCR:
        val &= 0x0000F3FFU; /* Mask reserved bits [31:16] and [11:10] */
        if ((val & 0x01U) == 0) {
            val &= ~0x02U;
        }
        val = (val & ~0x08U) | (s->cccr & 0x08U); /* CSA (bit 3) is read-only */
        if ((s->cccr & 0x03U) != 0x03U) {
            const uint32_t unprot_mask = 0x13U;
            const uint32_t clear_only_mask = 0xA4U;
            uint32_t cleared = val & s->cccr & clear_only_mask;
            uint32_t kept_protected = s->cccr & ~(unprot_mask | clear_only_mask);
            val = (val & unprot_mask) | cleared | kept_protected;
        }
        s->cccr = val;
        break;
    case MCAN_NBTP:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->nbtp = val & 0xFFFFFF7FU;
        }
        break;
    case MCAN_TSCC:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->tscc = val & 0x000F0003U;
        }
        break;
    case MCAN_TSCV:
        s->tscv = 0;
        break;
    case MCAN_TOCC:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->tocc = val & 0xFFFF0007U;
        }
        break;
    case MCAN_TOCV:
    case MCAN_ECR:
    case MCAN_PSR:
        break;
    case MCAN_TDCR:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->tdcr = val & 0x00007F7FU;
        }
        break;
    case MCAN_IR:
        /* Write 1 to clear */
        s->ir &= ~val;
        sam_mcan_update_irq(s);
        break;
    case MCAN_IE:
        s->ie = val & 0x3FFFFFFFU;
        sam_mcan_update_irq(s);
        break;
    case MCAN_ILS:
        s->ils = val & 0x3FFFFFFFU;
        sam_mcan_update_irq(s);
        break;
    case MCAN_ILE:
        s->ile = val & 0x00000003U;
        sam_mcan_update_irq(s);
        break;
    case MCAN_GFC:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->gfc = val & 0x3FU;
        }
        break;
    case MCAN_SIDFC:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->sidfc = val & 0x00FFFFFCU;
        }
        break;
    case MCAN_XIDFC:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->xidfc = val & 0x007FFFFCU;
        }
        break;
    case MCAN_XIDAM:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->xidam = val & 0x1FFFFFFFU;
        }
        break;
    case MCAN_NDAT1:
        s->ndat1 &= ~val;
        break;
    case MCAN_NDAT2:
        s->ndat2 &= ~val;
        break;
    case MCAN_RXESC:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->rxesc = val & 0x777U;
        }
        break;
    case MCAN_TXESC:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->txesc = val & 0x7U;
        }
        break;
    case MCAN_RXF0C:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->rxf0c = val & 0xFF7FFFFCU;
        }
        break;
    case MCAN_RXF0S:
        break;
    case MCAN_RXF0A:
        s->rxf0a = val & 0x0000003FU;
        /* Acknowledge releases FIFO elements */
        s->rxf0s = 0;
        break;
    case MCAN_RXBC:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->rxbc = val & 0x0000FFFCU;
        }
        break;
    case MCAN_RXF1C:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->rxf1c = val & 0xFF7FFFFCU;
        }
        break;
    case MCAN_RXF1S:
        break;
    case MCAN_RXF1A:
        s->rxf1a = val & 0x0000003FU;
        s->rxf1s = 0;
        break;
    case MCAN_TXBC:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->txbc = val & 0x7F3FFFFCU;
            s->txfqs = (s->txbc >> 24) & 0x3FU;
        }
        break;
    case MCAN_TXFQS:
        break;
    case MCAN_TXBAR:
        if (s->cccr & 0x01U) {
            break; /* INIT=1 stops transfer */
        }
        s->txbar = val;
        if (val) {
            s->txbto |= val;
            s->txbcf &= ~val;
            s->ir |= (1U << 9); /* TC: Transmit Completed */

            /* In Loopback Mode (TEST.LBCK), loop Buffer 0 packet to RX FIFO 0 */
            if ((val & 0x01) && (s->test & 0x10)) {
                s->ir |= (1U << 0); /* RF0N: New Message in RX FIFO 0 */
                s->rxf0s = (1U << 0) | (1U << 16); /* F0FL=1, F0PI=1, F0GI=0 */

                /* Copy TX Buffer 0 element (idx 0..3) to RX FIFO 0 element (idx 16..19) */
                for (int i = 0; i < 4; i++) {
                    s->msg_ram[16 + i] = s->msg_ram[i];
                }
            }

            sam_mcan_update_irq(s);
            s->txbar &= ~val;
        }
        break;
    case MCAN_TXBCR:
        s->txbcr = val;
        s->txbcf |= val;
        s->txbar &= ~val;
        break;
    case MCAN_TXBTO:
    case MCAN_TXBCF:
        break;
    case MCAN_TXBTIE:
        s->txbtie = val;
        break;
    case MCAN_TXBCIE:
        s->txbcie = val;
        break;
    case MCAN_TXEFC:
        if ((s->cccr & 0x03U) == 0x03U) {
            s->txefc = val & 0x3F3FFFFCU;
        }
        break;
    case MCAN_TXEFS:
        break;
    case MCAN_TXEFA:
        s->txefa = val & 0x0000001FU;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps sam_mcan_ops = {
    .read = sam_mcan_read,
    .write = sam_mcan_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void sam_mcan_reset(DeviceState *dev)
{
    SamMCANState *s = SAM_MCAN(dev);

    s->crel = 0x32150320; /* M_CAN Rel 3.2.1 (SAME70) */
    s->endn = 0x87654321; /* Endianness Test Register */
    s->dbtp = 0x00000A33;
    s->test = 0;
    s->rwd = 0;
    s->cccr = 0x00000001; /* Reset with INIT=1 */
    s->nbtp = 0x06000A03;
    s->tscc = 0;
    s->tscv = 0;
    s->tocc = 0xFFFF0000;
    s->tocv = 0xFFFF;
    s->ecr = 0;
    s->psr = 0x00000707; /* LEC=7, DLEC=7 */
    s->ir = 0;
    s->ie = 0;
    s->ils = 0;
    s->ile = 0;
    s->rxf0c = 0;
    s->rxf0s = 0;
    s->rxf0a = 0;
    s->rxbc = 0;
    s->rxf1c = 0;
    s->rxf1s = 0;
    s->rxf1a = 0;
    s->txbc = 0;
    s->txfqs = 0;
    s->txbar = 0;
    s->txbcr = 0;
    s->txbto = 0;
    s->txbcf = 0;
    s->txbtie = 0;
    s->gfc = 0;
    s->sidfc = 0;
    s->xidfc = 0;
    s->xidam = 0x1FFFFFFFU;
    s->hpms = 0;
    s->ndat1 = 0;
    s->ndat2 = 0;
    s->rxesc = 0;
    s->txesc = 0;
    s->txbcie = 0;
    s->txefc = 0;
    s->txefs = 0;
    s->txefa = 0;

    memset(s->msg_ram, 0, sizeof(s->msg_ram));

    qemu_set_irq(s->irq[0], 0);
    qemu_set_irq(s->irq[1], 0);
}

static void sam_mcan_init(Object *obj)
{
    SamMCANState *s = SAM_MCAN(obj);
    SysBusDevice *d = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->mmio, obj, &sam_mcan_ops, s,
                          "sam-mcan", 0x4000);
    sysbus_init_mmio(d, &s->mmio);
    sysbus_init_irq(d, &s->irq[0]);
    sysbus_init_irq(d, &s->irq[1]);
}

static const VMStateDescription vmstate_sam_mcan = {
    .name = "sam-mcan",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(crel, SamMCANState),
        VMSTATE_UINT32(endn, SamMCANState),
        VMSTATE_UINT32(dbtp, SamMCANState),
        VMSTATE_UINT32(test, SamMCANState),
        VMSTATE_UINT32(rwd, SamMCANState),
        VMSTATE_UINT32(cccr, SamMCANState),
        VMSTATE_UINT32(nbtp, SamMCANState),
        VMSTATE_UINT32(tscc, SamMCANState),
        VMSTATE_UINT32(tscv, SamMCANState),
        VMSTATE_UINT32(tocc, SamMCANState),
        VMSTATE_UINT32(tocv, SamMCANState),
        VMSTATE_UINT32(ecr, SamMCANState),
        VMSTATE_UINT32(psr, SamMCANState),
        VMSTATE_UINT32(ir, SamMCANState),
        VMSTATE_UINT32(ie, SamMCANState),
        VMSTATE_UINT32(ils, SamMCANState),
        VMSTATE_UINT32(ile, SamMCANState),
        VMSTATE_UINT32(rxf0c, SamMCANState),
        VMSTATE_UINT32(rxf0s, SamMCANState),
        VMSTATE_UINT32(rxf0a, SamMCANState),
        VMSTATE_UINT32(rxbc, SamMCANState),
        VMSTATE_UINT32(rxf1c, SamMCANState),
        VMSTATE_UINT32(rxf1s, SamMCANState),
        VMSTATE_UINT32(rxf1a, SamMCANState),
        VMSTATE_UINT32(txbc, SamMCANState),
        VMSTATE_UINT32(txfqs, SamMCANState),
        VMSTATE_UINT32(txbar, SamMCANState),
        VMSTATE_UINT32(txbcr, SamMCANState),
        VMSTATE_UINT32(txbto, SamMCANState),
        VMSTATE_UINT32(txbcf, SamMCANState),
        VMSTATE_UINT32(txbtie, SamMCANState),
        VMSTATE_UINT32_ARRAY(msg_ram, SamMCANState, 2048),
        VMSTATE_END_OF_LIST()
    }
};

static void sam_mcan_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, sam_mcan_reset);
    dc->vmsd = &vmstate_sam_mcan;
}

static const TypeInfo sam_mcan_info = {
    .name          = TYPE_SAM_MCAN,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamMCANState),
    .instance_init = sam_mcan_init,
    .class_init    = sam_mcan_class_init,
};

static void sam_mcan_register_types(void)
{
    type_register_static(&sam_mcan_info);
}

type_init(sam_mcan_register_types)
