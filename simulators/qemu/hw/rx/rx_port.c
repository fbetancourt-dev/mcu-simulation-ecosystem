/*
 * Renesas RX Family Port (GPIO) Peripheral
 *
 * Registers:
 *   +0x00: PDR  (Port Direction Register)
 *   +0x20: PODR (Port Output Data Register)
 *   +0x40: PIDR (Port Input Data Register)
 *   +0x60: PMR  (Port Mode Register)
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "migration/vmstate.h"
#include "hw/rx/rx_port.h"

static uint64_t rx_port_read(void *opaque, hwaddr offset, unsigned size)
{
    RXPortState *s = RX_PORT(opaque);
    uint64_t val = 0;

    if (offset < 0x20) {
        val = s->pdr[offset];
    } else if (offset >= 0x20 && offset < 0x40) {
        val = s->podr[offset - 0x20];
    } else if (offset >= 0x40 && offset < 0x60) {
        val = s->pidr[offset - 0x40];
    } else if (offset >= 0x60 && offset < 0x80) {
        val = s->pmr[offset - 0x60];
    }

    return val;
}

static void rx_port_write(void *opaque, hwaddr offset, uint64_t val, unsigned size)
{
    RXPortState *s = RX_PORT(opaque);
    uint8_t byte_val = (uint8_t)val;

    if (offset < 0x20) {
        s->pdr[offset] = byte_val;
    } else if (offset >= 0x20 && offset < 0x40) {
        int port_idx = offset - 0x20;
        uint8_t old_val = s->podr[port_idx];
        s->podr[port_idx] = byte_val;

        /* Visual feedback for Target Board RX66N (Port 3, P32/P33) */
        if (port_idx == 3) {
            uint8_t changed = old_val ^ byte_val;
            if (changed & 0x0c) {
                printf("[RX66N GPIO] Port3 Output: 0x%02X | LED0 (P32): %s | LED1 (P33): %s\n",
                       byte_val,
                       (byte_val & (1 << 2)) ? "HIGH (ON)" : "LOW (OFF)",
                       (byte_val & (1 << 3)) ? "HIGH (ON)" : "LOW (OFF)");
                fflush(stdout);
            }
        }
    } else if (offset >= 0x40 && offset < 0x60) {
        s->pidr[offset - 0x40] = byte_val;
    } else if (offset >= 0x60 && offset < 0x80) {
        s->pmr[offset - 0x60] = byte_val;
    }
}

static const MemoryRegionOps rx_port_ops = {
    .read = rx_port_read,
    .write = rx_port_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
    .impl = {
        .min_access_size = 1,
        .max_access_size = 1,
    },
};

static void rx_port_reset(DeviceState *dev)
{
    RXPortState *s = RX_PORT(dev);
    memset(s->pdr, 0, sizeof(s->pdr));
    memset(s->podr, 0, sizeof(s->podr));
    memset(s->pidr, 0, sizeof(s->pidr));
    memset(s->pmr, 0, sizeof(s->pmr));
}

static void rx_port_init(Object *obj)
{
    RXPortState *s = RX_PORT(obj);
    SysBusDevice *d = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->memory, OBJECT(s), &rx_port_ops, s, "rx-port", 0x80);
    sysbus_init_mmio(d, &s->memory);
}

static const VMStateDescription vmstate_rx_port = {
    .name = "rx-port",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8_ARRAY(pdr, RXPortState, RX_NUM_PORTS),
        VMSTATE_UINT8_ARRAY(podr, RXPortState, RX_NUM_PORTS),
        VMSTATE_UINT8_ARRAY(pidr, RXPortState, RX_NUM_PORTS),
        VMSTATE_UINT8_ARRAY(pmr, RXPortState, RX_NUM_PORTS),
        VMSTATE_END_OF_LIST()
    }
};

static void rx_port_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->vmsd = &vmstate_rx_port;
    device_class_set_legacy_reset(dc, rx_port_reset);
}

static const TypeInfo rx_port_info = {
    .name = TYPE_RX_PORT,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(RXPortState),
    .instance_init = rx_port_init,
    .class_init = rx_port_class_init,
};

static void rx_port_register_types(void)
{
    type_register_static(&rx_port_info);
}

type_init(rx_port_register_types)
