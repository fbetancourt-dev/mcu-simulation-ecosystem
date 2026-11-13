/*
 * Renesas Flash Access Controller Interface (FACI) Peripheral
 *
 * Hardware Manual: RX66N Group User's Manual: Hardware (R01UH0825EJ)
 *
 * Base: 0x007E0000 | Size: 0x100
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "migration/vmstate.h"
#include "hw/rx/rx_faci.h"

#define REG_FSTATR0 0x00
#define REG_FSTATR1 0x04
#define REG_FENTRYR 0x08
#define REG_FPROTR  0x0C
#define REG_FBKMON  0x10

static uint64_t rx_faci_read(void *opaque, hwaddr offset, unsigned size)
{
    RXFACIState *s = RX_FACI(opaque);
    uint16_t val = 0;

    switch (offset) {
    case REG_FSTATR0:
        val = s->fstatr0;
        break;
    case REG_FSTATR1:
        val = s->fstatr1;
        break;
    case REG_FENTRYR:
        val = s->fentryr;
        break;
    case REG_FPROTR:
        val = s->fprotr;
        break;
    case REG_FBKMON:
        val = s->fbkmon;
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "rx_faci: unhandled read at 0x%" HWADDR_PRIx "\n", offset);
        break;
    }

    return val;
}

static void rx_faci_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    RXFACIState *s = RX_FACI(opaque);
    uint16_t val16 = (uint16_t)val;

    switch (offset) {
    case REG_FENTRYR:
        /* Key check: upper byte must be 0xAA to modify mode bits */
        if ((val16 >> 8) == 0xAA) {
            s->fentryr = val16 & 0x0081; /* FENTRY0 (bit 0) or FENTRYD (bit 7) */
        }
        break;
    case REG_FPROTR:
        /* Key check: upper byte must be 0x55 */
        if ((val16 >> 8) == 0x55) {
            s->fprotr = val16 & 0x0001;
        }
        break;
    case REG_FBKMON:
        /* Read-only register reflecting Option-Setting memory BANKSEL */
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "rx_faci: unhandled write at 0x%" HWADDR_PRIx " val=0x%x\n",
                      offset, val16);
        break;
    }
}

static const MemoryRegionOps rx_faci_ops = {
    .read = rx_faci_read,
    .write = rx_faci_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 2,
        .max_access_size = 2,
        .unaligned = false,
    },
    .impl = {
        .min_access_size = 2,
        .max_access_size = 2,
    },
};

static void rx_faci_reset(DeviceState *dev)
{
    RXFACIState *s = RX_FACI(dev);
    s->fstatr0 = 0x8000; /* FRDY = 1 (Ready) */
    s->fstatr1 = 0x0000;
    s->fentryr = 0x0000;
    s->fprotr  = 0x0001; /* Protected by default */
    s->fbkmon  = 0x0000; /* Bank 0 active by default */
}

static void rx_faci_init(Object *obj)
{
    SysBusDevice *d = SYS_BUS_DEVICE(obj);
    RXFACIState *s = RX_FACI(obj);

    memory_region_init_io(&s->memory, OBJECT(s), &rx_faci_ops, s,
                          "rx-faci", 0x100);
    sysbus_init_mmio(d, &s->memory);
}

static const VMStateDescription vmstate_rx_faci = {
    .name = "rx-faci",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(fstatr0, RXFACIState),
        VMSTATE_UINT16(fstatr1, RXFACIState),
        VMSTATE_UINT16(fentryr, RXFACIState),
        VMSTATE_UINT16(fprotr, RXFACIState),
        VMSTATE_UINT16(fbkmon, RXFACIState),
        VMSTATE_END_OF_LIST()
    }
};

static void rx_faci_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->vmsd = &vmstate_rx_faci;
    device_class_set_legacy_reset(dc, rx_faci_reset);
}

static const TypeInfo rx_faci_info = {
    .name = TYPE_RX_FACI,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(RXFACIState),
    .instance_init = rx_faci_init,
    .class_init = rx_faci_class_init,
};

static void rx_faci_register_types(void)
{
    type_register_static(&rx_faci_info);
}

type_init(rx_faci_register_types)
