/*
 * Renesas RX66N / RX65N Data Transfer Controller (DTC) Implementation
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/rx/rx_dtc.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "system/address-spaces.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* Helper to execute transfer based on 16-byte Transfer Information in RAM */
void rx_dtc_trigger_vector(RxDTCState *s, uint8_t vector_num)
{
    if (!(s->dtcst & 0x01)) {
        return; /* DTC stopped */
    }

    uint32_t vector_addr = s->dtcvbr + ((uint32_t)vector_num * 4);
    uint32_t info_ptr = 0;

    /* Read transfer information block address from RAM vector table */
    if (address_space_read(&address_space_memory, vector_addr, MEMTXATTRS_UNSPECIFIED,
                           &info_ptr, 4) != MEMTX_OK || info_ptr == 0) {
        return;
    }

    /* Transfer Information Format (Full-Address Mode: 16 bytes):
     * Word 0: MRA (bits 31:24) | MRB (bits 23:16) | CRA (bits 15:0)
     * Word 1: SAR (32-bit Source Address)
     * Word 2: DAR (32-bit Destination Address)
     * Word 3: CRB (bits 31:16) | Reserved
     */
    uint32_t info[4] = { 0 };
    if (address_space_read(&address_space_memory, info_ptr, MEMTXATTRS_UNSPECIFIED,
                           info, 16) != MEMTX_OK) {
        return;
    }

    uint8_t mra = (info[0] >> 24) & 0xFF;
    uint8_t mrb = (info[0] >> 16) & 0xFF;
    uint16_t cra = info[0] & 0xFFFF;
    uint32_t sar = info[1];
    uint32_t dar = info[2];

    uint32_t size_shift = (mra >> 4) & 0x03; /* 0=8-bit, 1=16-bit, 2=32-bit */
    uint32_t unit_size = (size_shift <= 2) ? (1U << size_shift) : 4;
    uint32_t count = (cra == 0) ? 0x10000 : cra;

    for (uint32_t i = 0; i < count; i++) {
        uint32_t data = 0;
        if (address_space_read(&address_space_memory, sar, MEMTXATTRS_UNSPECIFIED,
                               &data, unit_size) != MEMTX_OK) {
            break;
        }
        if (address_space_write(&address_space_memory, dar, MEMTXATTRS_UNSPECIFIED,
                                &data, unit_size) != MEMTX_OK) {
            break;
        }

        /* Source address update: SM[1:0] in MRA */
        uint8_t sm = (mra >> 2) & 0x03;
        if (sm == 2) sar += unit_size;
        else if (sm == 3) sar -= unit_size;

        /* Destination address update: DM[1:0] in MRB */
        uint8_t dm = (mrb >> 2) & 0x03;
        if (dm == 2) dar += unit_size;
        else if (dm == 3) dar -= unit_size;
    }

    /* Write back updated transfer information */
    info[0] = ((uint32_t)mra << 24) | ((uint32_t)mrb << 16) | 0x0000; /* CRA=0 */
    info[1] = sar;
    info[2] = dar;
    address_space_write(&address_space_memory, info_ptr, MEMTXATTRS_UNSPECIFIED, info, 16);

    s->dtcsts = ((uint16_t)vector_num << 8) | 0x01; /* Active & Last Vector */
}

static uint64_t rx_dtc_read(void *opaque, hwaddr offset, unsigned size)
{
    RxDTCState *s = RX_DTC(opaque);

    switch (offset) {
    case RX_DTC_DTCCR:
        return s->dtccr;
    case RX_DTC_DTCVBR:
        return s->dtcvbr;
    case RX_DTC_DTCADMOD:
        return s->dtcadmod;
    case RX_DTC_DTCST:
        return s->dtcst;
    case RX_DTC_DTCSTS:
        return s->dtcsts;
    default:
        return 0;
    }
}

static void rx_dtc_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    RxDTCState *s = RX_DTC(opaque);
    uint32_t val32 = (uint32_t)value;

    switch (offset) {
    case RX_DTC_DTCCR:
        s->dtccr = (uint8_t)val32;
        break;
    case RX_DTC_DTCVBR:
        s->dtcvbr = val32 & ~0x3FF; /* 1 KB aligned */
        break;
    case RX_DTC_DTCADMOD:
        s->dtcadmod = (uint8_t)val32;
        break;
    case RX_DTC_DTCST:
        s->dtcst = (uint8_t)val32;
        if (val32 & 0x02) { /* Software Trigger request bit */
            rx_dtc_trigger_vector(s, (s->dtcsts >> 8) & 0xFF);
        }
        break;
    case RX_DTC_DTCSTS:
        s->dtcsts = (uint16_t)val32;
        if (s->dtcst & 0x01) {
            rx_dtc_trigger_vector(s, (val32 >> 8) & 0xFF);
        }
        break;
    default:
        break;
    }
}

static const MemoryRegionOps rx_dtc_ops = {
    .read = rx_dtc_read,
    .write = rx_dtc_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void rx_dtc_reset(DeviceState *dev)
{
    RxDTCState *s = RX_DTC(dev);

    s->dtccr = 0;
    s->dtcvbr = 0;
    s->dtcadmod = 0;
    s->dtcst = 0;
    s->dtcsts = 0;
}

static void rx_dtc_init(Object *obj)
{
    RxDTCState *s = RX_DTC(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->mmio, obj, &rx_dtc_ops, s,
                          TYPE_RX_DTC, 0x100);
    sysbus_init_mmio(sbd, &s->mmio);
}

static const VMStateDescription vmstate_rx_dtc = {
    .name = "rx-dtc",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (VMStateField[]) {
        VMSTATE_UINT8(dtccr, RxDTCState),
        VMSTATE_UINT32(dtcvbr, RxDTCState),
        VMSTATE_UINT8(dtcadmod, RxDTCState),
        VMSTATE_UINT8(dtcst, RxDTCState),
        VMSTATE_UINT16(dtcsts, RxDTCState),
        VMSTATE_END_OF_LIST()
    }
};

static void rx_dtc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, rx_dtc_reset);
    dc->vmsd = &vmstate_rx_dtc;
}

static const TypeInfo rx_dtc_info = {
    .name = TYPE_RX_DTC,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(RxDTCState),
    .instance_init = rx_dtc_init,
    .class_init = rx_dtc_class_init,
};

static void rx_dtc_register_types(void)
{
    type_register_static(&rx_dtc_info);
}

type_init(rx_dtc_register_types)
