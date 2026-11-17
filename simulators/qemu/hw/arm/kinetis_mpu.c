/*
 * NXP Kinetis Memory Protection Unit (MPU) Emulation Model
 *
 * Implements hardware access control, 12 Region Descriptors (RGD0..RGD11),
 * Master General Purpose Control, Alternate Access Control (RGDAAC),
 * Slave Port Error Status (CESR.SPERR w1c), Error Address (EARx), and
 * Error Detail (EDRx) registers.
 *
 * Reference: NXP K64/K66 Reference Manual (K64P144M120SF5RM Chapter 20)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/kinetis_mpu.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* Register Offsets */
#define MPU_CESR_OFFSET      0x000
#define MPU_EAR0_OFFSET     0x010
#define MPU_EDR0_OFFSET     0x014
#define MPU_EAR_STRIDE      0x008
#define MPU_RGD_BASE        0x400
#define MPU_RGD_STRIDE      0x010
#define MPU_RGDAAC_BASE     0x800
#define MPU_RGDAAC_STRIDE   0x004
#define MPU_TEST_TRIGGER    0xF00  /* Test stimulus trigger for software oracle testing */

/* CESR Bitfields */
#define MPU_CESR_VLD_MASK     0x00000001U
#define MPU_CESR_NRGD_SHIFT   4
#define MPU_CESR_NSP_SHIFT    8
#define MPU_CESR_HRL_SHIFT    20
#define MPU_CESR_SPERR_SHIFT  27
#define MPU_CESR_SPERR_MASK   0xF8000000U /* Bits 31:27 for SP4..SP0 */

static int kinetis_mpu_get_slave_port(hwaddr addr)
{
    if (addr < 0x20000000U) {
        if (addr >= 0x1FFF0000U) {
            return 1; /* SP1: SRAM_L */
        }
        return 0;     /* SP0: Flash */
    } else if (addr < 0x20100000U) {
        return 2;     /* SP2: SRAM_U */
    } else if (addr >= 0x40000000U && addr < 0x40080000U) {
        return 3;     /* SP3: AIPS0 Peripherals */
    } else {
        return 4;     /* SP4: AIPS1 / System / External */
    }
}

bool kinetis_mpu_check_access(KinetisMPUState *s, hwaddr addr, unsigned size,
                              int master_id, bool is_write, bool is_supervisor,
                              bool is_code)
{
    /* If MPU is globally disabled via CESR.VLD=0, all accesses are permitted */
    if (!(s->cesr & MPU_CESR_VLD_MASK)) {
        return true;
    }

    int slave = kinetis_mpu_get_slave_port(addr);
    bool allowed = false;
    uint16_t matched_denied_mask = 0;

    for (int i = 0; i < KINETIS_MPU_NUM_REGIONS; i++) {
        KinetisMPURegion *r = &s->regions[i];

        /* Only valid regions participate in access matching */
        if (!(r->word3 & 1U)) {
            continue;
        }

        /* Check if address falls within [word0, word1] */
        if (addr >= r->word0 && addr <= r->word1) {
            bool region_perm = false;

            if (master_id >= 0 && master_id <= 3) {
                /* Masters 0..3 have 6-bit permissions:
                 * bit 0: User X, bit 1: User W, bit 2: User R
                 * bit 3: Sup X,  bit 4: Sup W,  bit 5: Sup R
                 */
                uint32_t perms = (r->word2 >> (master_id * 6)) & 0x3FU;
                if (is_supervisor) {
                    if (is_code && (perms & 0x08U)) region_perm = true;
                    if (is_write && (perms & 0x10U)) region_perm = true;
                    if (!is_write && !is_code && (perms & 0x20U)) region_perm = true;
                } else {
                    if (is_code && (perms & 0x01U)) region_perm = true;
                    if (is_write && (perms & 0x02U)) region_perm = true;
                    if (!is_write && !is_code && (perms & 0x04U)) region_perm = true;
                }
            } else if (master_id >= 4 && master_id <= 7) {
                /* Masters 4..7 have 2-bit permissions:
                 * bit 0: Read enable, bit 1: Write enable
                 */
                uint32_t perms = (r->word2 >> (24 + (master_id - 4) * 2)) & 0x03U;
                if (is_write && (perms & 0x02U)) region_perm = true;
                if (!is_write && (perms & 0x01U)) region_perm = true;
            }

            if (region_perm) {
                allowed = true;
                break; /* Inclusive OR: any matching region granting access allows it */
            } else {
                matched_denied_mask |= (1U << i);
            }
        }
    }

    if (!allowed) {
        /* Silicon Truth: First-Error-Holds latching.
         * Only record fault if slave port error bit SPERR is clear.
         */
        uint32_t sperr_bit = 1U << (MPU_CESR_SPERR_SHIFT + slave);
        if (!(s->cesr & sperr_bit)) {
            s->ear[slave] = (uint32_t)addr;
            s->edr[slave] = (((uint32_t)master_id & 0x0FU) << 28) |
                            (is_code ? (1U << 25) : 0) |
                            (is_supervisor ? (1U << 24) : 0) |
                            (is_write ? (1U << 16) : 0) |
                            (uint32_t)matched_denied_mask;
            s->cesr |= sperr_bit;
        }
        return false;
    }

    return true;
}

static uint64_t kinetis_mpu_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisMPUState *s = opaque;

    if (offset == MPU_CESR_OFFSET) {
        return s->cesr;
    }

    /* Error Address & Detail Registers (0x010 .. 0x034) */
    if (offset >= MPU_EAR0_OFFSET && offset <= 0x034) {
        hwaddr delta = offset - MPU_EAR0_OFFSET;
        int slave = delta / MPU_EAR_STRIDE;
        int reg_type = delta % MPU_EAR_STRIDE;

        if (slave < KINETIS_MPU_NUM_SLAVES) {
            if (reg_type == 0) {
                return s->ear[slave];
            } else if (reg_type == 4) {
                return s->edr[slave];
            }
        }
        return 0;
    }

    /* Region Descriptors (0x400 .. 0x4BC) */
    if (offset >= MPU_RGD_BASE && offset < (MPU_RGD_BASE + KINETIS_MPU_NUM_REGIONS * MPU_RGD_STRIDE)) {
        hwaddr delta = offset - MPU_RGD_BASE;
        int reg = delta / MPU_RGD_STRIDE;
        int word = (delta % MPU_RGD_STRIDE) >> 2;

        switch (word) {
        case 0: return s->regions[reg].word0;
        case 1: return s->regions[reg].word1;
        case 2: return s->regions[reg].word2;
        case 3: return s->regions[reg].word3;
        default: return 0;
        }
    }

    /* Alternate Access Control RGDAAC (0x800 .. 0x82C) */
    if (offset >= MPU_RGDAAC_BASE && offset < (MPU_RGDAAC_BASE + KINETIS_MPU_NUM_REGIONS * MPU_RGDAAC_STRIDE)) {
        int reg = (offset - MPU_RGDAAC_BASE) / MPU_RGDAAC_STRIDE;
        return s->regions[reg].word2;
    }

    return 0;
}

static void kinetis_mpu_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisMPUState *s = opaque;
    uint32_t val32 = (uint32_t)value;

    if (offset == MPU_CESR_OFFSET) {
        /* VLD bit 0 is writable */
        s->cesr = (s->cesr & ~MPU_CESR_VLD_MASK) | (val32 & MPU_CESR_VLD_MASK);

        /* SPERR bits 31..27 are W1C (write-1-to-clear) */
        uint32_t w1c_mask = val32 & MPU_CESR_SPERR_MASK;
        s->cesr &= ~w1c_mask;
        return;
    }

    /* EAR and EDR are Read-Only */
    if (offset >= MPU_EAR0_OFFSET && offset <= 0x034) {
        qemu_log_mask(LOG_GUEST_ERROR, "kinetis_mpu: attempt to write read-only error register 0x%" HWADDR_PRIx "\n", offset);
        return;
    }

    /* Region Descriptors (0x400 .. 0x4BC) */
    if (offset >= MPU_RGD_BASE && offset < (MPU_RGD_BASE + KINETIS_MPU_NUM_REGIONS * MPU_RGD_STRIDE)) {
        hwaddr delta = offset - MPU_RGD_BASE;
        int reg = delta / MPU_RGD_STRIDE;
        int word = (delta % MPU_RGD_STRIDE) >> 2;

        switch (word) {
        case 0:
            /* Silicon Invariant: 32-byte alignment; writing Word0 clears Word3.VLD */
            s->regions[reg].word0 = val32 & ~0x1FU;
            s->regions[reg].word3 &= ~1U;
            break;
        case 1:
            /* Silicon Invariant: 32-byte end; writing Word1 clears Word3.VLD */
            s->regions[reg].word1 = val32 | 0x1FU;
            s->regions[reg].word3 &= ~1U;
            break;
        case 2:
            /* Silicon Invariant: writing Word2 clears Word3.VLD */
            s->regions[reg].word2 = val32;
            s->regions[reg].word3 &= ~1U;
            break;
        case 3:
            /* Writing Word3 sets VLD, PIDMASK, PID */
            s->regions[reg].word3 = val32;
            break;
        }
        return;
    }

    /* Alternate Access Control RGDAAC (0x800 .. 0x82C) */
    if (offset >= MPU_RGDAAC_BASE && offset < (MPU_RGDAAC_BASE + KINETIS_MPU_NUM_REGIONS * MPU_RGDAAC_STRIDE)) {
        int reg = (offset - MPU_RGDAAC_BASE) / MPU_RGDAAC_STRIDE;
        /* Silicon Invariant: writing RGDAAC updates Word2 WITHOUT clearing Word3.VLD */
        s->regions[reg].word2 = val32;
        return;
    }

    /* Diagnostic Stimulus Trigger: write target address to evaluate MPU violation check */
    if (offset == MPU_TEST_TRIGGER) {
        /* Format: val32 is target physical address to test against Master 0 User Write */
        kinetis_mpu_check_access(s, val32, 4, 0, true, false, false);
        return;
    }
}

static const MemoryRegionOps kinetis_mpu_ops = {
    .read = kinetis_mpu_read,
    .write = kinetis_mpu_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void kinetis_mpu_reset(DeviceState *dev)
{
    KinetisMPUState *s = KINETIS_MPU(dev);

    /* CESR reset: HRL=0, NSP=5 (bits 15:8), NRGD=1 (bits 7:4 for 12 regions), VLD=1 (bit 0) */
    s->cesr = (5U << MPU_CESR_NSP_SHIFT) | (1U << MPU_CESR_NRGD_SHIFT) | MPU_CESR_VLD_MASK;

    /* RGD0 resets to cover the entire 4GB memory space with full access */
    s->regions[0].word0 = 0x00000000U;
    s->regions[0].word1 = 0xFFFFFFFFU;
    s->regions[0].word2 = 0x0061F7DFU; /* Default permissions for all masters */
    s->regions[0].word3 = 0x00000001U; /* VLD = 1 */

    for (int i = 1; i < KINETIS_MPU_NUM_REGIONS; i++) {
        s->regions[i].word0 = 0;
        s->regions[i].word1 = 0;
        s->regions[i].word2 = 0;
        s->regions[i].word3 = 0;
    }

    for (int i = 0; i < KINETIS_MPU_NUM_SLAVES; i++) {
        s->ear[i] = 0;
        s->edr[i] = 0;
    }
}

static void kinetis_mpu_init(Object *obj)
{
    KinetisMPUState *s = KINETIS_MPU(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &kinetis_mpu_ops, s,
                          TYPE_KINETIS_MPU, 0x1000);
    sysbus_init_mmio(sbd, &s->iomem);
}

static const VMStateDescription vmstate_kinetis_mpu_region = {
    .name = "kinetis_mpu_region",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (VMStateField[]) {
        VMSTATE_UINT32(word0, KinetisMPURegion),
        VMSTATE_UINT32(word1, KinetisMPURegion),
        VMSTATE_UINT32(word2, KinetisMPURegion),
        VMSTATE_UINT32(word3, KinetisMPURegion),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_kinetis_mpu = {
    .name = TYPE_KINETIS_MPU,
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (VMStateField[]) {
        VMSTATE_UINT32(cesr, KinetisMPUState),
        VMSTATE_UINT32_ARRAY(ear, KinetisMPUState, KINETIS_MPU_NUM_SLAVES),
        VMSTATE_UINT32_ARRAY(edr, KinetisMPUState, KINETIS_MPU_NUM_SLAVES),
        VMSTATE_STRUCT_ARRAY(regions, KinetisMPUState, KINETIS_MPU_NUM_REGIONS, 1,
                             vmstate_kinetis_mpu_region, KinetisMPURegion),
        VMSTATE_END_OF_LIST()
    }
};

static void kinetis_mpu_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, kinetis_mpu_reset);
    dc->vmsd = &vmstate_kinetis_mpu;
    dc->desc = "NXP Kinetis Memory Protection Unit (MPU)";
}

static const TypeInfo kinetis_mpu_info = {
    .name          = TYPE_KINETIS_MPU,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisMPUState),
    .instance_init = kinetis_mpu_init,
    .class_init    = kinetis_mpu_class_init,
};

static void kinetis_mpu_register_types(void)
{
    type_register_static(&kinetis_mpu_info);
}

type_init(kinetis_mpu_register_types)
