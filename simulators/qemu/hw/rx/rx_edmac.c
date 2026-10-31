/*
 * Renesas RX66N Ethernet DMA Controller (EDMAC) & Controller (ETHERC)
 *
 * Implements hardware MMIO registers, descriptor ring traversal, and autonomous
 * packet transmission/loopback.
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/rx/rx_edmac.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "system/memory.h"
#include "system/address-spaces.h"

#define EESR_TC         (1U << 21) /* Transmit Complete */
#define EESR_FR         (1U << 18) /* Frame Receive */

static void rx_edmac_update_irq(RxEDMACState *s)
{
    bool level = (s->eesr & s->eesipr) != 0;
    qemu_set_irq(s->irq, level ? 1 : 0);
}

static void rx_edmac_transmit(RxEDMACState *s)
{
    if (s->tdlar == 0) {
        s->edtrr = 0;
        return;
    }

    RxEDMACDesc tx_desc;
    address_space_read(&address_space_memory, s->tdlar, MEMTXATTRS_UNSPECIFIED,
                       &tx_desc, sizeof(tx_desc));
    tx_desc.status = le32_to_cpu(tx_desc.status);
    tx_desc.size = le16_to_cpu(tx_desc.size);
    tx_desc.buf_p = le32_to_cpu(tx_desc.buf_p);

    /* Check if owned by EDMAC (bit 31) */
    if (tx_desc.status & (1U << 31)) {
        uint32_t pkt_len = tx_desc.size;
        if (pkt_len > 2048) {
            pkt_len = 2048;
        }

        /* Check receive ring for loopback */
        if (s->rdlar != 0 && (s->ecmr & (1U << 6))) { /* RE enabled */
            RxEDMACDesc rx_desc;
            address_space_read(&address_space_memory, s->rdlar, MEMTXATTRS_UNSPECIFIED,
                               &rx_desc, sizeof(rx_desc));
            rx_desc.status = le32_to_cpu(rx_desc.status);
            rx_desc.buf_p = le32_to_cpu(rx_desc.buf_p);

            if (rx_desc.status & (1U << 31)) {
                uint8_t buffer[2048];
                address_space_read(&address_space_memory, tx_desc.buf_p, MEMTXATTRS_UNSPECIFIED,
                                   buffer, pkt_len);
                address_space_write(&address_space_memory, rx_desc.buf_p, MEMTXATTRS_UNSPECIFIED,
                                    buffer, pkt_len);

                rx_desc.size = cpu_to_le16(pkt_len);
                rx_desc.status &= ~(1U << 31); /* Pass ownership back to CPU */
                rx_desc.status = cpu_to_le32(rx_desc.status);
                address_space_write(&address_space_memory, s->rdlar, MEMTXATTRS_UNSPECIFIED,
                                    &rx_desc, sizeof(rx_desc));

                s->eesr |= EESR_FR;
            }
        }

        /* Release transmit descriptor */
        tx_desc.status &= ~(1U << 31); /* Pass ownership back to CPU */
        tx_desc.status = cpu_to_le32(tx_desc.status);
        address_space_write(&address_space_memory, s->tdlar, MEMTXATTRS_UNSPECIFIED,
                            &tx_desc, sizeof(tx_desc));

        s->eesr |= EESR_TC;
        rx_edmac_update_irq(s);
    }

    s->edtrr = 0;
}

static uint64_t rx_edmac_read(void *opaque, hwaddr offset, unsigned size)
{
    RxEDMACState *s = RX_EDMAC(opaque);

    switch (offset) {
    /* EDMAC Registers */
    case EDMAC_EDMR:
        return s->edmr;
    case EDMAC_EDTRR:
        return s->edtrr;
    case EDMAC_EDRRR:
        return s->edrrr;
    case EDMAC_TDLAR:
        return s->tdlar;
    case EDMAC_RDLAR:
        return s->rdlar;
    case EDMAC_EESR:
        return s->eesr;
    case EDMAC_EESIPR:
        return s->eesipr;
    case EDMAC_TRSCER:
        return s->trscer;
    case EDMAC_TFTR:
        return s->tftr;
    case EDMAC_FDR:
        return s->fdr;
    case EDMAC_RMCR:
        return s->rmcr;
    case EDMAC_TFUCR:
        return s->tfucr;
    case EDMAC_RFOCR:
        return s->rfocr;

    /* ETHERC Registers */
    case ETHERC_ECMR:
        return s->ecmr;
    case ETHERC_RFLR:
        return s->rflr;
    case ETHERC_ECSR:
        return s->ecsr;
    case ETHERC_ECSIPR:
        return s->ecsipr;
    case ETHERC_PIR:
        return s->pir;
    case ETHERC_PSR:
        return s->psr;
    case ETHERC_RDMLR:
        return s->rdmlr;
    case ETHERC_IPGR:
        return s->ipgr;
    case ETHERC_APR:
        return s->apr;
    case ETHERC_MPR:
        return s->mpr;
    case ETHERC_MAHR:
        return s->mahr;
    case ETHERC_MALR:
        return s->malr;

    default:
        return 0;
    }
}

static void rx_edmac_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    RxEDMACState *s = RX_EDMAC(opaque);

    switch (offset) {
    /* EDMAC Registers */
    case EDMAC_EDMR:
        s->edmr = val & 0xFF;
        if (s->edmr & 0x01) { /* SWR Software Reset */
            s->edtrr = 0;
            s->edrrr = 0;
            s->tdlar = 0;
            s->rdlar = 0;
            s->eesr = 0;
            s->eesipr = 0;
            s->edmr &= ~0x01; /* Auto self-clearing */
        }
        break;
    case EDMAC_EDTRR:
        s->edtrr = val & 0x01;
        if (s->edtrr & 0x01) {
            rx_edmac_transmit(s);
        }
        break;
    case EDMAC_EDRRR:
        s->edrrr = val & 0x01;
        break;
    case EDMAC_TDLAR:
        s->tdlar = val;
        break;
    case EDMAC_RDLAR:
        s->rdlar = val;
        break;
    case EDMAC_EESR:
        /* Write 1 to clear status bits */
        s->eesr &= ~val;
        rx_edmac_update_irq(s);
        break;
    case EDMAC_EESIPR:
        s->eesipr = val;
        rx_edmac_update_irq(s);
        break;
    case EDMAC_TRSCER:
        s->trscer = val;
        break;
    case EDMAC_TFTR:
        s->tftr = val;
        break;
    case EDMAC_FDR:
        s->fdr = val;
        break;
    case EDMAC_RMCR:
        s->rmcr = val;
        break;
    case EDMAC_TFUCR:
        s->tfucr = val;
        break;
    case EDMAC_RFOCR:
        s->rfocr = val;
        break;

    /* ETHERC Registers */
    case ETHERC_ECMR:
        s->ecmr = val;
        break;
    case ETHERC_RFLR:
        s->rflr = val;
        break;
    case ETHERC_ECSR:
        s->ecsr &= ~val; /* Write 1 to clear */
        break;
    case ETHERC_ECSIPR:
        s->ecsipr = val;
        break;
    case ETHERC_PIR:
        s->pir = val;
        break;
    case ETHERC_PSR:
        /* Read-only PHY status */
        break;
    case ETHERC_RDMLR:
        s->rdmlr = val;
        break;
    case ETHERC_IPGR:
        s->ipgr = val;
        break;
    case ETHERC_APR:
        s->apr = val;
        break;
    case ETHERC_MPR:
        s->mpr = val;
        break;
    case ETHERC_MAHR:
        s->mahr = val;
        break;
    case ETHERC_MALR:
        s->malr = val & 0xFFFF;
        break;

    default:
        break;
    }
}

static const MemoryRegionOps rx_edmac_ops = {
    .read = rx_edmac_read,
    .write = rx_edmac_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void rx_edmac_reset(DeviceState *dev)
{
    RxEDMACState *s = RX_EDMAC(dev);

    s->edmr = 0;
    s->edtrr = 0;
    s->edrrr = 0;
    s->tdlar = 0;
    s->rdlar = 0;
    s->eesr = 0;
    s->eesipr = 0;
    s->trscer = 0;
    s->tftr = 0;
    s->fdr = 0x00000707; /* 2048-byte FIFOs */
    s->rmcr = 0;
    s->tfucr = 0;
    s->rfocr = 0;

    s->ecmr = 0;
    s->rflr = 1518;
    s->ecsr = 0;
    s->ecsipr = 0;
    s->pir = 0;
    s->psr = 0x01; /* LMON = 1 (PHY Link Up) */
    s->rdmlr = 0;
    s->ipgr = 0x14;
    s->apr = 0;
    s->mpr = 0;
    s->mahr = 0;
    s->malr = 0;

    qemu_set_irq(s->irq, 0);
}

static void rx_edmac_init(Object *obj)
{
    RxEDMACState *s = RX_EDMAC(obj);
    SysBusDevice *d = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->mmio, obj, &rx_edmac_ops, s,
                          "rx-edmac", 0x200);
    sysbus_init_mmio(d, &s->mmio);
    sysbus_init_irq(d, &s->irq);
}

static const VMStateDescription vmstate_rx_edmac = {
    .name = "rx-edmac",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(edmr, RxEDMACState),
        VMSTATE_UINT32(edtrr, RxEDMACState),
        VMSTATE_UINT32(edrrr, RxEDMACState),
        VMSTATE_UINT32(tdlar, RxEDMACState),
        VMSTATE_UINT32(rdlar, RxEDMACState),
        VMSTATE_UINT32(eesr, RxEDMACState),
        VMSTATE_UINT32(eesipr, RxEDMACState),
        VMSTATE_UINT32(trscer, RxEDMACState),
        VMSTATE_UINT32(tftr, RxEDMACState),
        VMSTATE_UINT32(fdr, RxEDMACState),
        VMSTATE_UINT32(rmcr, RxEDMACState),
        VMSTATE_UINT32(tfucr, RxEDMACState),
        VMSTATE_UINT32(rfocr, RxEDMACState),
        VMSTATE_UINT32(ecmr, RxEDMACState),
        VMSTATE_UINT32(rflr, RxEDMACState),
        VMSTATE_UINT32(ecsr, RxEDMACState),
        VMSTATE_UINT32(ecsipr, RxEDMACState),
        VMSTATE_UINT32(pir, RxEDMACState),
        VMSTATE_UINT32(psr, RxEDMACState),
        VMSTATE_UINT32(rdmlr, RxEDMACState),
        VMSTATE_UINT32(ipgr, RxEDMACState),
        VMSTATE_UINT32(apr, RxEDMACState),
        VMSTATE_UINT32(mpr, RxEDMACState),
        VMSTATE_UINT32(mahr, RxEDMACState),
        VMSTATE_UINT32(malr, RxEDMACState),
        VMSTATE_END_OF_LIST()
    }
};

static void rx_edmac_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, rx_edmac_reset);
    dc->vmsd = &vmstate_rx_edmac;
}

static const TypeInfo rx_edmac_info = {
    .name          = TYPE_RX_EDMAC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(RxEDMACState),
    .instance_init = rx_edmac_init,
    .class_init    = rx_edmac_class_init,
};

static void rx_edmac_register_types(void)
{
    type_register_static(&rx_edmac_info);
}

type_init(rx_edmac_register_types)
