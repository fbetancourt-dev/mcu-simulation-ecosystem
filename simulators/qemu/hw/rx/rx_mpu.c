/*
 * Renesas RXv3 Memory Protection Unit (MPU) Peripheral
 *
 * Hardware Manual: RX66N Group User's Manual: Hardware (R01UH0825EJ)
 *
 * Base: 0x00086400 | Size: 0x200
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "migration/vmstate.h"
#include "hw/rx/rx_mpu.h"

#define REG_MPEN   0x100
#define REG_MPBAC  0x104
#define REG_MPECLR 0x108
#define REG_MPESTS 0x10C
#define REG_MPDEA  0x114
#define REG_MPSA   0x120

static uint64_t rx_mpu_read(void *opaque, hwaddr offset, unsigned size)
{
    RXMPUState *s = RX_MPU(opaque);
    uint32_t val = 0;

    if (offset < 0x40) {
        int n = offset >> 3;
        if (n < RX_MPU_NUM_REGIONS) {
            if ((offset & 4) == 0) {
                val = s->rspage[n];
            } else {
                val = s->repage[n];
            }
        }
    } else {
        switch (offset) {
        case REG_MPEN:
            val = s->mpen;
            break;
        case REG_MPBAC:
            val = s->mpbac;
            break;
        case REG_MPESTS:
            val = s->mpests;
            break;
        case REG_MPDEA:
            val = s->mpdea;
            break;
        case REG_MPSA:
            val = s->mpsa;
            break;
        default:
            qemu_log_mask(LOG_UNIMP, "rx_mpu: unhandled read at 0x%" HWADDR_PRIx "\n", offset);
            break;
        }
    }

    return val;
}

static void rx_mpu_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    RXMPUState *s = RX_MPU(opaque);
    uint32_t val32 = (uint32_t)val;

    if (offset < 0x40) {
        int n = offset >> 3;
        if (n < RX_MPU_NUM_REGIONS) {
            if ((offset & 4) == 0) {
                s->rspage[n] = val32 & 0xFFFFFFF0; /* 16-byte page aligned */
            } else {
                s->repage[n] = val32; /* Upper bits page, lower 4 bits permissions */
            }
        }
    } else {
        switch (offset) {
        case REG_MPEN:
            s->mpen = val32 & 0x01;
            break;
        case REG_MPBAC:
            s->mpbac = val32 & 0x01;
            break;
        case REG_MPECLR:
            if (val32 & 0x01) {
                s->mpests = 0;
            }
            break;
        case REG_MPESTS:
            /* Read-only / cleared via MPECLR */
            break;
        case REG_MPDEA:
            s->mpdea = val32;
            break;
        case REG_MPSA:
            s->mpsa = val32;
            break;
        default:
            qemu_log_mask(LOG_UNIMP, "rx_mpu: unhandled write at 0x%" HWADDR_PRIx " val=0x%x\n",
                          offset, val32);
            break;
        }
    }
}

static const MemoryRegionOps rx_mpu_ops = {
    .read = rx_mpu_read,
    .write = rx_mpu_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
};

static void rx_mpu_reset(DeviceState *dev)
{
    RXMPUState *s = RX_MPU(dev);
    memset(s->rspage, 0, sizeof(s->rspage));
    memset(s->repage, 0, sizeof(s->repage));
    s->mpen = 0;
    s->mpbac = 0;
    s->mpests = 0;
    s->mpdea = 0;
    s->mpsa = 0;
}

static void rx_mpu_init(Object *obj)
{
    SysBusDevice *d = SYS_BUS_DEVICE(obj);
    RXMPUState *s = RX_MPU(obj);

    memory_region_init_io(&s->memory, OBJECT(s), &rx_mpu_ops, s,
                          "rx-mpu", 0x200);
    sysbus_init_mmio(d, &s->memory);
}

static const VMStateDescription vmstate_rx_mpu = {
    .name = "rx-mpu",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32_ARRAY(rspage, RXMPUState, RX_MPU_NUM_REGIONS),
        VMSTATE_UINT32_ARRAY(repage, RXMPUState, RX_MPU_NUM_REGIONS),
        VMSTATE_UINT32(mpen, RXMPUState),
        VMSTATE_UINT32(mpbac, RXMPUState),
        VMSTATE_UINT32(mpests, RXMPUState),
        VMSTATE_UINT32(mpdea, RXMPUState),
        VMSTATE_UINT32(mpsa, RXMPUState),
        VMSTATE_END_OF_LIST()
    }
};

static void rx_mpu_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->vmsd = &vmstate_rx_mpu;
    device_class_set_legacy_reset(dc, rx_mpu_reset);
}

static const TypeInfo rx_mpu_info = {
    .name = TYPE_RX_MPU,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(RXMPUState),
    .instance_init = rx_mpu_init,
    .class_init = rx_mpu_class_init,
};

static void rx_mpu_register_types(void)
{
    type_register_static(&rx_mpu_info);
}

type_init(rx_mpu_register_types)
