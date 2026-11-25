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
#define REG_FSADDR  0x20
#define REG_FDATA0  0x24
#define REG_FDATA1  0x28
#define REG_FCMD    0x2C

static void rx_faci_persist_dflash(RXFACIState *s)
{
    if (!s->backing_path || !s->dflash_data || s->dflash_size == 0) {
        return;
    }
    int fd = open(s->backing_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        ssize_t w = write(fd, s->dflash_data, s->dflash_size);
        (void)w;
        fsync(fd);
        close(fd);
    }
}

static void rx_faci_load_dflash(RXFACIState *s)
{
    if (!s->backing_path || !s->dflash_data || s->dflash_size == 0) {
        return;
    }
    int fd = open(s->backing_path, O_RDONLY);
    if (fd >= 0) {
        ssize_t r = read(fd, s->dflash_data, s->dflash_size);
        (void)r;
        close(fd);
    }
}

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
    case REG_FSADDR:
        s->fsaddr = (uint32_t)val;
        break;
    case REG_FDATA0:
        s->fdata0 = (uint32_t)val;
        break;
    case REG_FDATA1:
        s->fdata1 = (uint32_t)val;
        break;
    case REG_FCMD:
    {
        /* Require Data Flash P/E mode (FENTRYD=1, bit 7) and FPROTR=1 */
        if (!(s->fentryr & (1U << 7)) || !(s->fprotr & 1U)) {
            s->fstatr0 |= (1U << 14); /* ILGLERR */
            break;
        }
        uint32_t off = (s->fsaddr - 0x00100000U);
        if (val16 == 0x20) { /* Erase 64B block */
            uint32_t blk = off & ~63U;
            if (s->dflash_data && blk + 64U <= s->dflash_size) {
                memset(s->dflash_data + blk, 0xFF, 64U);
                rx_faci_persist_dflash(s);
            }
        } else if (val16 == 0xE8) { /* Program 8 bytes */
            uint32_t phr = off & ~7U;
            uint8_t buf[8];
            stl_le_p(&buf[0], s->fdata0);
            stl_le_p(&buf[4], s->fdata1);
            s->write_op_count++;
            if (s->fault_on_write_n > 0 && s->write_op_count == s->fault_on_write_n) {
                uint32_t tear_len = s->fault_tear_bytes;
                if (tear_len == 0 || tear_len >= 8U) {
                    tear_len = 4U;
                }
                if (s->dflash_data && phr + 8U <= s->dflash_size) {
                    for (unsigned i = 0; i < tear_len; i++) {
                        s->dflash_data[phr + i] &= buf[i];
                    }
                }
                rx_faci_persist_dflash(s);
                fprintf(stderr, "[RX-FACI-POWER-CUT] Injected torn write at DFLASH 0x%08x (%u/8 bytes) on write #%u\n",
                        0x00100000U + phr, tear_len, s->write_op_count);
                fflush(stderr);
                _exit(0);
            }
            if (s->dflash_data && phr + 8U <= s->dflash_size) {
                for (unsigned i = 0; i < 8U; i++) {
                    s->dflash_data[phr + i] &= buf[i];
                }
                rx_faci_persist_dflash(s);
            }
        }
        break;
    }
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
        .max_access_size = 4,
        .unaligned = false,
    },
    .impl = {
        .min_access_size = 2,
        .max_access_size = 4,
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
    s->fsaddr = 0;
    s->fdata0 = 0;
    s->fdata1 = 0;
    s->write_op_count = 0;
    rx_faci_load_dflash(s);
}

static void rx_faci_realize(DeviceState *dev, Error **errp)
{
    RXFACIState *s = RX_FACI(dev);
    s->backing_path = getenv("RX_FACI_NVM_BACKING");
    s->write_op_count = 0;
    const char *env_n = getenv("RX_FACI_FAULT_WRITE_N");
    s->fault_on_write_n = env_n ? (uint32_t)strtoul(env_n, NULL, 0) : 0;
    const char *env_tear = getenv("RX_FACI_FAULT_TEAR_BYTES");
    s->fault_tear_bytes = env_tear ? (uint32_t)strtoul(env_tear, NULL, 0) : 0;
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

    dc->realize = rx_faci_realize;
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
