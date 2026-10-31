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
    if (!(s->ile & 0x01)) {
        qemu_set_irq(s->irq[0], 0);
        qemu_set_irq(s->irq[1], 0);
        return;
    }

    uint32_t active = s->ir & s->ie;
    uint32_t line0 = active & ~s->ils;
    uint32_t line1 = active & s->ils;

    qemu_set_irq(s->irq[0], line0 ? 1 : 0);
    qemu_set_irq(s->irq[1], line1 ? 1 : 0);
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
        return s->psr;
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
        s->dbtp = val;
        break;
    case MCAN_TEST:
        s->test = val;
        break;
    case MCAN_RWD:
        s->rwd = val;
        break;
    case MCAN_CCCR:
        s->cccr = val;
        break;
    case MCAN_NBTP:
        s->nbtp = val;
        break;
    case MCAN_TSCC:
        s->tscc = val;
        break;
    case MCAN_TSCV:
        s->tscv = val;
        break;
    case MCAN_TOCC:
        s->tocc = val;
        break;
    case MCAN_TOCV:
        s->tocv = val;
        break;
    case MCAN_ECR:
        s->ecr = val;
        break;
    case MCAN_PSR:
        s->psr = val;
        break;
    case MCAN_IR:
        /* Write 1 to clear */
        s->ir &= ~val;
        sam_mcan_update_irq(s);
        break;
    case MCAN_IE:
        s->ie = val;
        sam_mcan_update_irq(s);
        break;
    case MCAN_ILS:
        s->ils = val;
        sam_mcan_update_irq(s);
        break;
    case MCAN_ILE:
        s->ile = val;
        sam_mcan_update_irq(s);
        break;
    case MCAN_RXF0C:
        s->rxf0c = val;
        break;
    case MCAN_RXF0S:
        s->rxf0s = val;
        break;
    case MCAN_RXF0A:
        s->rxf0a = val;
        /* Acknowledge releases FIFO elements */
        s->rxf0s = 0;
        break;
    case MCAN_RXBC:
        s->rxbc = val;
        break;
    case MCAN_RXF1C:
        s->rxf1c = val;
        break;
    case MCAN_RXF1S:
        s->rxf1s = val;
        break;
    case MCAN_RXF1A:
        s->rxf1a = val;
        s->rxf1s = 0;
        break;
    case MCAN_TXBC:
        s->txbc = val;
        break;
    case MCAN_TXFQS:
        s->txfqs = val;
        break;
    case MCAN_TXBAR:
        s->txbar = val;
        if (val & 0x01) {
            /* Transmit Buffer 0 transmission */
            s->txbto |= 0x01;
            s->txbcf |= 0x01;
            s->ir |= (1U << 9); /* TC: Transmit Completed */

            /* In Loopback Mode (or TEST.LBCK / CCCR.MON), loop packet to RX FIFO 0 */
            if ((s->test & 0x10) || (s->cccr & 0x20)) {
                s->ir |= (1U << 0); /* RF0N: New Message in RX FIFO 0 */
                s->rxf0s = (1U << 0) | (1U << 8); /* 1 message in FIFO 0 */

                /* Copy TX Buffer 0 element (idx 0..3) to RX FIFO 0 element (idx 16..19) */
                for (int i = 0; i < 4; i++) {
                    s->msg_ram[16 + i] = s->msg_ram[i];
                }
            }

            sam_mcan_update_irq(s);
            s->txbar &= ~0x01;
        }
        break;
    case MCAN_TXBCR:
        s->txbcr = val;
        break;
    case MCAN_TXBTO:
        s->txbto &= ~val;
        break;
    case MCAN_TXBCF:
        s->txbcf &= ~val;
        break;
    case MCAN_TXBTIE:
        s->txbtie = val;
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

    s->crel = 0x32140000; /* M_CAN Rel 3.2.1 */
    s->endn = 0x87654321; /* Endianness Test Register */
    s->dbtp = 0x00000A33;
    s->test = 0;
    s->rwd = 0;
    s->cccr = 0x00000001; /* Reset with INIT=1 */
    s->nbtp = 0x06000A03;
    s->tscc = 0;
    s->tscv = 0;
    s->tocc = 0;
    s->tocv = 0xFFFF;
    s->ecr = 0;
    s->psr = 0x07; /* Synchronizing */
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
    s->txfqs = 0x00030000; /* 3 free buffers */
    s->txbar = 0;
    s->txbcr = 0;
    s->txbto = 0;
    s->txbcf = 0;
    s->txbtie = 0;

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
