/*
 * NXP Kinetis Flash Memory Controller (FTFE) Emulation Model
 *
 * Implements Flash command execution, status monitoring, and Dual-Bank Swap Control (0x46)
 * for K64 (MK64FN1M0) and K66 (MK66FN2M0).
 *
 * Reference: NXP K64/K66 Reference Manual (FTFE Chapter)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/kinetis_ftfe.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* FTFE Register Offsets */
#define FTFE_FSTAT_OFFSET   0x00
#define FTFE_FCNFG_OFFSET   0x01
#define FTFE_FSEC_OFFSET    0x02
#define FTFE_FOPT_OFFSET    0x03
#define FTFE_FCCOB_BASE     0x04
#define FTFE_FPROT_BASE     0x10

/* FSTAT Bits */
#define FTFE_FSTAT_CCIF     (1U << 7)
#define FTFE_FSTAT_RDCOLERR (1U << 6)
#define FTFE_FSTAT_ACCERR   (1U << 5)
#define FTFE_FSTAT_FPVIOL   (1U << 4)
#define FTFE_FSTAT_MGSTAT0  (1U << 0)

/* Helper to map byte offset to FCCOB index (big-endian inside each 32-bit word) */
static int ftfe_offset_to_fccob_index(hwaddr offset)
{
    hwaddr word_base = (offset - FTFE_FCCOB_BASE) & ~0x3;
    int byte_in_word = (offset - FTFE_FCCOB_BASE) & 0x3;
    /* Word 0 (0x04..0x07): 3, 2, 1, 0 */
    /* Word 1 (0x08..0x0B): 7, 6, 5, 4 */
    /* Word 2 (0x0C..0x0F): 11, 10, 9, 8 */
    return word_base + (3 - byte_in_word);
}

static void kinetis_ftfe_update_irq(KinetisFTFEState *s)
{
    bool level = ((s->fstat & FTFE_FSTAT_CCIF) != 0) && ((s->fcnfg & (1U << 7)) != 0);
    qemu_set_irq(s->irq, level ? 1 : 0);
}

static void kinetis_ftfe_execute_command(KinetisFTFEState *s)
{
    uint8_t cmd = s->fccob[0];

    switch (cmd) {
    case 0x46: /* Swap Control */
    {
        uint8_t subcmd = s->fccob[4];
        switch (subcmd) {
        case FTFE_SWAP_CTRL_INIT:
            if (s->swap_mode == FTFE_SWAP_MODE_UNINITIALIZED) {
                s->swap_mode = FTFE_SWAP_MODE_READY;
            }
            break;
        case FTFE_SWAP_CTRL_UPDATE:
            if (s->swap_mode == FTFE_SWAP_MODE_READY) {
                s->swap_mode = FTFE_SWAP_MODE_UPDATE;
            }
            break;
        case FTFE_SWAP_CTRL_COMPLETE:
            s->swap_mode = FTFE_SWAP_MODE_COMPLETE;
            s->next_swap_block = !s->current_swap_block;
            break;
        case FTFE_SWAP_CTRL_REPORT:
            s->fccob[5] = s->swap_mode;
            s->fccob[6] = s->current_swap_block;
            s->fccob[7] = s->next_swap_block;
            break;
        default:
            s->fstat |= FTFE_FSTAT_ACCERR;
            qemu_log_mask(LOG_GUEST_ERROR,
                          "FTFE: unknown Swap Control sub-command 0x%02x\n", subcmd);
            break;
        }
        break;
    }
    case 0x01: /* Erase Flash Block */
    case 0x02: /* Erase Flash Sector */
    case 0x06: /* Program Flash */
        /* Deterministic completion */
        break;
    default:
        s->fstat |= FTFE_FSTAT_ACCERR;
        qemu_log_mask(LOG_UNIMP, "FTFE: unsupported command 0x%02x\n", cmd);
        break;
    }

    /* Command completed: assert CCIF and evaluate IRQ output */
    s->fstat |= FTFE_FSTAT_CCIF;
    kinetis_ftfe_update_irq(s);
}

static uint64_t kinetis_ftfe_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisFTFEState *s = opaque;

    if (size == 1) {
        switch (offset) {
        case FTFE_FSTAT_OFFSET:
            return s->fstat;
        case FTFE_FCNFG_OFFSET:
            return s->fcnfg | (s->swap_mode == FTFE_SWAP_MODE_COMPLETE ? (1U << 5) : 0);
        case FTFE_FSEC_OFFSET:
            return s->fsec;
        case FTFE_FOPT_OFFSET:
            return s->fopt;
        default:
            if (offset >= FTFE_FCCOB_BASE && offset < FTFE_FCCOB_BASE + FTFE_FCCOB_COUNT) {
                int idx = ftfe_offset_to_fccob_index(offset);
                return s->fccob[idx];
            } else if (offset >= FTFE_FPROT_BASE && offset < FTFE_FPROT_BASE + 4) {
                return s->fprot[3 - (offset - FTFE_FPROT_BASE)];
            }
            break;
        }
    } else {
        /* Multi-byte reads */
        uint64_t val = 0;
        for (unsigned i = 0; i < size; i++) {
            val |= (kinetis_ftfe_read(opaque, offset + i, 1) << (8 * i));
        }
        return val;
    }

    return 0;
}

static void kinetis_ftfe_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisFTFEState *s = opaque;

    if (size == 1) {
        uint8_t val8 = value & 0xFF;

        switch (offset) {
        case FTFE_FSTAT_OFFSET:
            /* W1C for error flags; writing 1 to CCIF clears it and launches command */
            if (val8 & FTFE_FSTAT_ACCERR) {
                s->fstat &= ~FTFE_FSTAT_ACCERR;
            }
            if (val8 & FTFE_FSTAT_FPVIOL) {
                s->fstat &= ~FTFE_FSTAT_FPVIOL;
            }
            if (val8 & FTFE_FSTAT_RDCOLERR) {
                s->fstat &= ~FTFE_FSTAT_RDCOLERR;
            }
            if (val8 & FTFE_FSTAT_CCIF) {
                /* Silicon Truth: Writing 1 to CCIF does NOT launch if ACCERR or FPVIOL is set */
                if (s->fstat & (FTFE_FSTAT_ACCERR | FTFE_FSTAT_FPVIOL)) {
                    qemu_log_mask(LOG_GUEST_ERROR,
                                  "FTFE: Launch blocked! Cannot launch command while ACCERR/FPVIOL set (FSTAT=0x%02x)\n",
                                  s->fstat);
                } else {
                    s->fstat &= ~FTFE_FSTAT_CCIF;
                    kinetis_ftfe_update_irq(s);
                    kinetis_ftfe_execute_command(s);
                }
            }
            break;
        case FTFE_FCNFG_OFFSET:
            s->fcnfg = val8;
            kinetis_ftfe_update_irq(s);
            break;
        default:
            if (offset >= FTFE_FCCOB_BASE && offset < FTFE_FCCOB_BASE + FTFE_FCCOB_COUNT) {
                /* Silicon Truth: Writing to FCCOB while CCIF=0 (command executing) causes ACCERR and is discarded */
                if (!(s->fstat & FTFE_FSTAT_CCIF)) {
                    s->fstat |= FTFE_FSTAT_ACCERR;
                    qemu_log_mask(LOG_GUEST_ERROR,
                                  "FTFE: FCCOB write during execution (CCIF=0) -> ACCERR latched, write discarded\n");
                    return;
                }
                int idx = ftfe_offset_to_fccob_index(offset);
                s->fccob[idx] = val8;
            } else if (offset >= FTFE_FPROT_BASE && offset < FTFE_FPROT_BASE + 4) {
                s->fprot[3 - (offset - FTFE_FPROT_BASE)] = val8;
            }
            break;
        }
    } else {
        for (unsigned i = 0; i < size; i++) {
            kinetis_ftfe_write(opaque, offset + i, (value >> (8 * i)) & 0xFF, 1);
        }
    }
}

static const MemoryRegionOps kinetis_ftfe_ops = {
    .read = kinetis_ftfe_read,
    .write = kinetis_ftfe_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void kinetis_ftfe_reset(DeviceState *dev)
{
    KinetisFTFEState *s = KINETIS_FTFE(dev);

    s->fstat = FTFE_FSTAT_CCIF; /* Ready */
    s->fcnfg = 0x00;
    s->fsec = 0x02;  /* Unsecure */
    s->fopt = 0xFF;
    memset(s->fccob, 0, sizeof(s->fccob));
    memset(s->fprot, 0xFF, sizeof(s->fprot));

    s->swap_mode = FTFE_SWAP_MODE_UNINITIALIZED;
    s->current_swap_block = 0;
    s->next_swap_block = 0;

    kinetis_ftfe_update_irq(s);
}

static int kinetis_ftfe_post_load(void *opaque, int version_id)
{
    KinetisFTFEState *s = opaque;
    kinetis_ftfe_update_irq(s);
    return 0;
}

static void kinetis_ftfe_init(Object *obj)
{
    KinetisFTFEState *s = KINETIS_FTFE(obj);

    memory_region_init_io(&s->iomem, obj, &kinetis_ftfe_ops, s,
                          "kinetis.ftfe", 0x40);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->iomem);
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq);
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->collision_irq);
}

static const VMStateDescription vmstate_kinetis_ftfe = {
    .name = "kinetis_ftfe",
    .version_id = 1,
    .minimum_version_id = 1,
    .post_load = kinetis_ftfe_post_load,
    .fields = (VMStateField[]) {
        VMSTATE_UINT8(fstat, KinetisFTFEState),
        VMSTATE_UINT8(fcnfg, KinetisFTFEState),
        VMSTATE_UINT8(fsec, KinetisFTFEState),
        VMSTATE_UINT8(fopt, KinetisFTFEState),
        VMSTATE_UINT8_ARRAY(fccob, KinetisFTFEState, FTFE_FCCOB_COUNT),
        VMSTATE_UINT8_ARRAY(fprot, KinetisFTFEState, 4),
        VMSTATE_UINT8(swap_mode, KinetisFTFEState),
        VMSTATE_UINT8(current_swap_block, KinetisFTFEState),
        VMSTATE_UINT8(next_swap_block, KinetisFTFEState),
        VMSTATE_END_OF_LIST()
    }
};

static void kinetis_ftfe_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, kinetis_ftfe_reset);
    dc->vmsd = &vmstate_kinetis_ftfe;
}

static const TypeInfo kinetis_ftfe_info = {
    .name          = TYPE_KINETIS_FTFE,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisFTFEState),
    .instance_init = kinetis_ftfe_init,
    .class_init    = kinetis_ftfe_class_init,
};

static void kinetis_ftfe_register_types(void)
{
    type_register_static(&kinetis_ftfe_info);
}

type_init(kinetis_ftfe_register_types)
