/*
 * Microchip ATSAMD20/SAMD21 Device Service Unit (DSU) Peripheral Model
 *
 * Copyright (c) 2026 Antigravity Embedded Systems
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_dsu.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "system/address-spaces.h"

static void samd_dsu_reset(DeviceState *dev)
{
    SAMDDSUState *s = SAMD_DSU(dev);

    s->statusa = 0;
    s->statusb = SAMD_DSU_STATUSB_RESET;
    s->busy = false;
    s->addr = 0;
    s->length = 0;
    s->data = 0;
    s->dcc[0] = 0;
    s->dcc[1] = 0;
}

static void samd_dsu_crc32_calc(SAMDDSUState *s)
{
    /* DS60001504 §12.11.1: Operation starts - BUSY is set, DONE is cleared */
    s->busy = true;
    s->statusa &= ~SAMD_DSU_STATUSA_DONE;

    uint32_t len = s->length;
    uint32_t addr = s->addr;

    /*
     * DS60001504 §12.11.3: External range restrictions.
     * The DSU register block (0x41002000..0x41003FFF) cannot be accessed as a CRC target.
     * Attempting to calculate CRC over memory ranges that intersect DSU register memory terminates
     * immediately with STATUSA.BERR asserted, preventing silent-wrong results and re-entrant MMIO faults.
     */
    if (len > 0 && addr < 0x41004000U && (addr + len) > 0x41002000U) {
        s->statusa |= SAMD_DSU_STATUSA_BERR;
        s->busy = false;
        s->statusa |= SAMD_DSU_STATUSA_DONE;
        return;
    }

    uint32_t crc = s->data;

    /* In silicon, length is in bytes and must be word-aligned */
    if (len == 0) {
        s->busy = false;
        s->statusa |= SAMD_DSU_STATUSA_DONE;
        return;
    }

    for (uint32_t offset = 0; offset < len; offset += 4) {
        uint32_t word = 0;
        MemTxResult res = address_space_read(&address_space_memory, addr + offset,
                                            MEMTXATTRS_UNSPECIFIED, &word, 4);
        if (res != MEMTX_OK) {
            s->statusa |= SAMD_DSU_STATUSA_BERR;
            s->busy = false;
            s->statusa |= SAMD_DSU_STATUSA_DONE;
            return;
        }

        /* Silicon reversed representation: polynomial 0xEDB88320 per DS60001504 §12.11.3 */
        for (int i = 0; i < 4; i++) {
            uint8_t byte = (word >> (i * 8)) & 0xFF;
            crc ^= (uint32_t)byte;
            for (int bit = 0; bit < 8; bit++) {
                crc = (crc >> 1) ^ (0xEDB88320U & (-(crc & 1)));
            }
        }
    }

    /* Post-complement to match standard CRC32 implementations per §12.11.3 */
    s->data = ~crc;
    s->busy = false;
    s->statusa |= SAMD_DSU_STATUSA_DONE;
}

static uint64_t samd_dsu_read(void *opaque, hwaddr offset, unsigned size)
{
    SAMDDSUState *s = opaque;
    uint32_t reg_off = offset & 0x1FFCU;
    uint32_t val32 = 0;

    switch (reg_off) {
    case SAMD_DSU_CTRL:
        /* CTRL (byte 0) is write-only, reads 0; STATUSA (byte 1), STATUSB (byte 2) */
        val32 = ((uint32_t)s->statusa << 8) | ((uint32_t)s->statusb << 16);
        break;
    case SAMD_DSU_ADDR:
        val32 = s->addr;
        break;
    case SAMD_DSU_LENGTH:
        val32 = s->length;
        break;
    case SAMD_DSU_DATA:
        val32 = s->data;
        break;
    case SAMD_DSU_DCC0:
        val32 = s->dcc[0];
        s->statusb &= ~SAMD_DSU_STATUSB_DCCD0;
        break;
    case SAMD_DSU_DCC1:
        val32 = s->dcc[1];
        s->statusb &= ~SAMD_DSU_STATUSB_DCCD1;
        break;
    case SAMD_DSU_DID:
        val32 = s->did;
        break;

    /* CoreSight ROM Table registers */
    case SAMD_DSU_ENTRY0:
        val32 = 0x9F9FC002U;
        break;
    case SAMD_DSU_ENTRY1:
        val32 = 0x00003002U;
        break;
    case SAMD_DSU_END:
        val32 = 0x00000000U;
        break;
    case SAMD_DSU_MEMTYPE:
        val32 = 0x00000000U;
        break;
    case SAMD_DSU_PID4:
        val32 = 0x00000000U;
        break;
    case SAMD_DSU_PID0:
        val32 = 0x000000D0U;
        break;
    case SAMD_DSU_PID1:
        val32 = 0x000000FCU;
        break;
    case SAMD_DSU_PID2:
        val32 = 0x0000001FU;
        break;
    case SAMD_DSU_PID3:
        val32 = 0x00000000U;
        break;
    case SAMD_DSU_CID0:
        val32 = 0x0000000DU;
        break;
    case SAMD_DSU_CID1:
        val32 = 0x000000F0U;
        break;
    case SAMD_DSU_CID2:
        val32 = 0x00000005U;
        break;
    case SAMD_DSU_CID3:
        val32 = 0x000000B1U;
        break;
    default:
        val32 = 0;
        break;
    }

    uint32_t shift = (offset & 3) * 8;
    uint32_t mask = (size >= 4) ? 0xFFFFFFFFU : ((1U << (size * 8)) - 1);
    return (val32 >> shift) & mask;
}

static void samd_dsu_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    SAMDDSUState *s = opaque;

    /* Handle byte accesses to CTRL (offset 0), STATUSA (offset 1), STATUSB (offset 2) */
    if (offset == SAMD_DSU_CTRL && size == 1) {
        if (value & SAMD_DSU_CTRL_SWRST) {
            samd_dsu_reset(DEVICE(s));
            return;
        }
        /* DS60001504 §12.11.1: When an operation is ongoing, other commands are discarded */
        if (s->busy) {
            return;
        }
        if (value & SAMD_DSU_CTRL_CRC) {
            samd_dsu_crc32_calc(s);
        }
        return;
    }

    if (offset == SAMD_DSU_STATUSA && size == 1) {
        /* Write-1-to-Clear */
        s->statusa &= ~((uint8_t)value & SAMD_DSU_STATUSA_MASK);
        return;
    }

    if (offset == SAMD_DSU_STATUSB && size == 1) {
        /* Read-Only per DS60001504 §12.8.3 */
        qemu_log_mask(LOG_GUEST_ERROR, "SAMD DSU: STATUSB is read-only\n");
        return;
    }

    /* Word or multi-byte aligned accesses */
    uint32_t reg_off = offset & 0x1FFCU;
    switch (reg_off) {
    case SAMD_DSU_CTRL:
        if (size >= 2) {
            uint8_t ctrl_val = value & 0xFF;
            uint8_t statusa_val = (value >> 8) & 0xFF;
            if (ctrl_val & SAMD_DSU_CTRL_SWRST) {
                samd_dsu_reset(DEVICE(s));
                return;
            }
            if (statusa_val) {
                s->statusa &= ~(statusa_val & SAMD_DSU_STATUSA_MASK);
            }
            /* DS60001504 §12.11.1: When an operation is ongoing, other commands are discarded */
            if (s->busy) {
                return;
            }
            if (ctrl_val & SAMD_DSU_CTRL_CRC) {
                samd_dsu_crc32_calc(s);
            }
        }
        break;
    case SAMD_DSU_ADDR:
        s->addr = (uint32_t)value & ~0x3U;
        break;
    case SAMD_DSU_LENGTH:
        s->length = (uint32_t)value & ~0x3U;
        break;
    case SAMD_DSU_DATA:
        s->data = (uint32_t)value;
        break;
    case SAMD_DSU_DCC0:
        s->dcc[0] = (uint32_t)value;
        s->statusb |= SAMD_DSU_STATUSB_DCCD0;
        break;
    case SAMD_DSU_DCC1:
        s->dcc[1] = (uint32_t)value;
        s->statusb |= SAMD_DSU_STATUSB_DCCD1;
        break;
    case SAMD_DSU_DID:
        /* Read-Only */
        qemu_log_mask(LOG_GUEST_ERROR, "SAMD DSU: DID is read-only\n");
        break;
    default:
        if (reg_off >= SAMD_DSU_ENTRY0) {
            qemu_log_mask(LOG_GUEST_ERROR, "SAMD DSU: CoreSight ROM table is read-only\n");
        }
        break;
    }
}

static const MemoryRegionOps samd_dsu_ops = {
    .read = samd_dsu_read,
    .write = samd_dsu_write,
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

static void samd_dsu_init(Object *obj)
{
    SAMDDSUState *s = SAMD_DSU(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &samd_dsu_ops, s,
                          TYPE_SAMD_DSU, 0x2000);
    sysbus_init_mmio(sbd, &s->iomem);
}

static const VMStateDescription vmstate_samd_dsu = {
    .name = "samd-dsu",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (VMStateField[]) {
        VMSTATE_UINT8(statusa, SAMDDSUState),
        VMSTATE_UINT8(statusb, SAMDDSUState),
        VMSTATE_BOOL(busy, SAMDDSUState),
        VMSTATE_UINT32(addr, SAMDDSUState),
        VMSTATE_UINT32(length, SAMDDSUState),
        VMSTATE_UINT32(data, SAMDDSUState),
        VMSTATE_UINT32_ARRAY(dcc, SAMDDSUState, 2),
        VMSTATE_UINT32(did, SAMDDSUState),
        VMSTATE_END_OF_LIST()
    }
};

static const Property samd_dsu_properties[] = {
    DEFINE_PROP_UINT32("did", SAMDDSUState, did, 0x10001400),
};

static void samd_dsu_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, samd_dsu_reset);
    device_class_set_props(dc, samd_dsu_properties);
    dc->vmsd = &vmstate_samd_dsu;
}

static const TypeInfo samd_dsu_info = {
    .name          = TYPE_SAMD_DSU,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMDDSUState),
    .instance_init = samd_dsu_init,
    .class_init    = samd_dsu_class_init,
};

static void samd_dsu_register_types(void)
{
    type_register_static(&samd_dsu_info);
}

type_init(samd_dsu_register_types)
