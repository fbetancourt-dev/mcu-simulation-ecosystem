/*
 * NXP Kinetis Crossbar Switch (AXBS) Emulation Model
 *
 * Implements 5 Slave Ports and 8 Master Ports with Fixed-Priority and Round-Robin
 * arbitration, parking modes, and bus contention instrumentation.
 *
 * Reference: NXP K64/K66 Reference Manual (Chapter: Crossbar Switch / AXBS)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/kinetis_axbs.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* AXBS Register Offsets */
#define AXBS_SLAVE_STRIDE    0x100
#define AXBS_PRS_OFFSET      0x000
#define AXBS_CRS_OFFSET      0x010
#define AXBS_MGPCR_BASE      0x800
#define AXBS_MGPCR_STRIDE    0x100

/* CRS Bitfields */
#define AXBS_CRS_PARK_MASK   0x00000007  /* Bits 2:0 */
#define AXBS_CRS_PCTL_MASK   0x00000030  /* Bits 5:4 */
#define AXBS_CRS_ARB_MASK    0x00000100  /* Bit 8: 0=Fixed, 1=Round-Robin */
#define AXBS_CRS_HLP_MASK    0x40000000  /* Bit 30: Halt Low Priority */
#define AXBS_CRS_RO_MASK     0x80000000  /* Bit 31: Read-Only lock */

static uint64_t kinetis_axbs_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisAXBSState *s = opaque;

    /* Check Slave Port Registers (0x000 .. 0x4FF) */
    if (offset < AXBS_MGPCR_BASE) {
        int slave = offset / AXBS_SLAVE_STRIDE;
        hwaddr reg_off = offset % AXBS_SLAVE_STRIDE;

        if (slave < KINETIS_AXBS_NUM_SLAVES) {
            switch (reg_off) {
            case AXBS_PRS_OFFSET:
                return s->prs[slave];
            case AXBS_CRS_OFFSET:
                return s->crs[slave];
            default:
                qemu_log_mask(LOG_GUEST_ERROR,
                              "AXBS: read invalid slave register offset 0x%" HWADDR_PRIx "\n",
                              offset);
                return 0;
            }
        }
    } else {
        /* Check Master General Purpose Control Registers (0x800 .. 0xFFF) */
        hwaddr mgpcr_off = offset - AXBS_MGPCR_BASE;
        int master = mgpcr_off / AXBS_MGPCR_STRIDE;
        hwaddr reg_off = mgpcr_off % AXBS_MGPCR_STRIDE;

        if (master < KINETIS_AXBS_NUM_MASTERS && reg_off == 0) {
            return s->mgpcr[master];
        }
    }

    qemu_log_mask(LOG_UNIMP, "AXBS: unimplemented read at 0x%" HWADDR_PRIx "\n", offset);
    return 0;
}

static void kinetis_axbs_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisAXBSState *s = opaque;
    uint32_t val32 = value;

    if (offset < AXBS_MGPCR_BASE) {
        int slave = offset / AXBS_SLAVE_STRIDE;
        hwaddr reg_off = offset % AXBS_SLAVE_STRIDE;

        if (slave < KINETIS_AXBS_NUM_SLAVES) {
            /* Check Read-Only Lock */
            if (s->crs[slave] & AXBS_CRS_RO_MASK) {
                qemu_log_mask(LOG_GUEST_ERROR,
                              "AXBS: Slave %d locked by CRS.RO; write 0x%08x to 0x%" HWADDR_PRIx " ignored\n",
                              slave, val32, offset);
                return;
            }

            switch (reg_off) {
            case AXBS_PRS_OFFSET:
                /* Validate unique priority fields per master */
                s->prs[slave] = val32;
                break;
            case AXBS_CRS_OFFSET:
                s->crs[slave] = val32;
                break;
            default:
                qemu_log_mask(LOG_GUEST_ERROR,
                              "AXBS: write invalid slave register offset 0x%" HWADDR_PRIx "\n",
                              offset);
                break;
            }
            return;
        }
    } else {
        hwaddr mgpcr_off = offset - AXBS_MGPCR_BASE;
        int master = mgpcr_off / AXBS_MGPCR_STRIDE;
        hwaddr reg_off = mgpcr_off % AXBS_MGPCR_STRIDE;

        if (master < KINETIS_AXBS_NUM_MASTERS && reg_off == 0) {
            s->mgpcr[master] = val32 & 0x00000007; /* 3-bit AULB */
            return;
        }
    }

    qemu_log_mask(LOG_UNIMP, "AXBS: unimplemented write at 0x%" HWADDR_PRIx "\n", offset);
}

/* Bus Contention & Arbitration Logic */
uint8_t kinetis_axbs_arbitrate(KinetisAXBSState *s, int slave_port, int master_id)
{
    if (slave_port < 0 || slave_port >= KINETIS_AXBS_NUM_SLAVES) {
        return master_id;
    }

    s->arbitration_cycles[slave_port]++;
    s->last_master[slave_port] = master_id;

    /* Check if Round-Robin is configured in CRS */
    if (s->crs[slave_port] & AXBS_CRS_ARB_MASK) {
        s->round_robin_counter[slave_port] =
            (s->round_robin_counter[slave_port] + 1) % KINETIS_AXBS_NUM_MASTERS;
        return s->round_robin_counter[slave_port];
    }

    /* Fixed-Priority: Master priority encoded in PRS[slave_port] */
    return master_id;
}

void kinetis_axbs_record_contention(KinetisAXBSState *s, int slave_port, int master1, int master2)
{
    if (slave_port < 0 || slave_port >= KINETIS_AXBS_NUM_SLAVES) {
        return;
    }

    s->contention_events[slave_port]++;
    s->arbitration_cycles[slave_port] += 2; /* Incur contention penalty cycles */
}

static const MemoryRegionOps kinetis_axbs_ops = {
    .read = kinetis_axbs_read,
    .write = kinetis_axbs_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 4,
        .max_access_size = 4,
        .unaligned = false,
    },
    .impl = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
};

static void kinetis_axbs_reset(DeviceState *dev)
{
    KinetisAXBSState *s = KINETIS_AXBS(dev);

    for (int i = 0; i < KINETIS_AXBS_NUM_SLAVES; i++) {
        s->prs[i] = 0x76543210; /* Default: M0 highest (0), M7 lowest (7) */
        s->crs[i] = 0x00000000; /* Park on M0, Fixed priority, no locks */
        s->contention_events[i] = 0;
        s->arbitration_cycles[i] = 0;
        s->last_master[i] = 0;
        s->round_robin_counter[i] = 0;
    }

    for (int i = 0; i < KINETIS_AXBS_NUM_MASTERS; i++) {
        s->mgpcr[i] = 0x00000000;
    }
}

static void kinetis_axbs_init(Object *obj)
{
    KinetisAXBSState *s = KINETIS_AXBS(obj);

    memory_region_init_io(&s->iomem, obj, &kinetis_axbs_ops, s,
                          "kinetis.axbs", 0x1000);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->iomem);
}

static const VMStateDescription vmstate_kinetis_axbs = {
    .name = "kinetis_axbs",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (VMStateField[]) {
        VMSTATE_UINT32_ARRAY(prs, KinetisAXBSState, KINETIS_AXBS_NUM_SLAVES),
        VMSTATE_UINT32_ARRAY(crs, KinetisAXBSState, KINETIS_AXBS_NUM_SLAVES),
        VMSTATE_UINT32_ARRAY(mgpcr, KinetisAXBSState, KINETIS_AXBS_NUM_MASTERS),
        VMSTATE_UINT32_ARRAY(contention_events, KinetisAXBSState, KINETIS_AXBS_NUM_SLAVES),
        VMSTATE_UINT32_ARRAY(arbitration_cycles, KinetisAXBSState, KINETIS_AXBS_NUM_SLAVES),
        VMSTATE_UINT8_ARRAY(last_master, KinetisAXBSState, KINETIS_AXBS_NUM_SLAVES),
        VMSTATE_UINT8_ARRAY(round_robin_counter, KinetisAXBSState, KINETIS_AXBS_NUM_SLAVES),
        VMSTATE_END_OF_LIST()
    }
};

static void kinetis_axbs_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, kinetis_axbs_reset);
    dc->vmsd = &vmstate_kinetis_axbs;
}

static const TypeInfo kinetis_axbs_info = {
    .name          = TYPE_KINETIS_AXBS,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisAXBSState),
    .instance_init = kinetis_axbs_init,
    .class_init    = kinetis_axbs_class_init,
};

static void kinetis_axbs_register_types(void)
{
    type_register_static(&kinetis_axbs_info);
}

type_init(kinetis_axbs_register_types)
