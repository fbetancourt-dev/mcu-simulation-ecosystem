/*
 * Microchip SAMD PORT (I/O Pin Controller & Pin Multiplexer) Model for QEMU
 *
 * Implements PORT for ATSAMD20 / ATSAMD21 / ATSAMD51:
 * - Base address: 0x41004400, Size: 0x200
 * - Groups: Port A (Group 0, 0x00..0x7F), Port B (Group 1, 0x80..0xFF)
 * - Atomic DIRSET/DIRCLR/DIRTGL and OUTSET/OUTCLR/OUTTGL
 * - Gated IN register (via PINCFG.INEN and pull-up/down)
 * - PMUX (Peripheral Multiplexing) functions A..H (PMUXE/PMUXO)
 * - PINCFG (PMUXEN, INEN, PULLEN, DRVSTR) with 0x47 mask
 * - Batch atomic WRCONFIG register supporting lower/upper pin groups
 *
 * Conforms strictly to Microchip DS60001504 §21 and SAMD20 CMSIS component/port.h.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_port.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

void samd_port_set_pin_input(SAMDPortState *s, int group, int pin, bool level)
{
    if (group < 0 || group >= SAMD_PORT_NUM_GROUPS || pin < 0 || pin >= SAMD_PORT_PINS_PER_GROUP) {
        return;
    }
    s->groups[group].in_ext_driven |= (1U << pin);
    if (level) {
        s->groups[group].in_ext |= (1U << pin);
    } else {
        s->groups[group].in_ext &= ~(1U << pin);
    }

    /* Propagate stimulus to EIC if pin is on Port A [15:0] */
    if (group == 0 && pin < 16) {
        qemu_set_irq(s->extint[pin], level ? 1 : 0);
    }
}

void samd_port_release_pin_input(SAMDPortState *s, int group, int pin)
{
    if (group < 0 || group >= SAMD_PORT_NUM_GROUPS || pin < 0 || pin >= SAMD_PORT_PINS_PER_GROUP) {
        return;
    }
    s->groups[group].in_ext_driven &= ~(1U << pin);

    /* If pin was driving EXTINT on Port A, re-evaluate level from pull resistor / output */
    if (group == 0 && pin < 16) {
        SAMDPortGroup *grp0 = &s->groups[0];
        int level;
        if (grp0->dir & (1U << pin)) {
            level = (grp0->out >> pin) & 1;
        } else if (grp0->pincfg[pin] & PORT_PINCFG_PULLEN) {
            level = (grp0->out >> pin) & 1;
        } else {
            level = 0;
        }
        qemu_set_irq(s->extint[pin], level);
    }
}

static uint32_t samd_port_calc_in(SAMDPortGroup *grp)
{
    uint32_t in_val = 0;
    for (int i = 0; i < SAMD_PORT_PINS_PER_GROUP; i++) {
        uint8_t cfg = grp->pincfg[i];
        if (!(cfg & PORT_PINCFG_INEN)) {
            /* Input buffer disabled: bit reads strictly as 0 per §21.8.9 */
            continue;
        }

        if (grp->dir & (1U << i)) {
            /* Pin is configured as output: IN reflects driven OUT value */
            if (grp->out & (1U << i)) {
                in_val |= (1U << i);
            }
        } else {
            /* Pin is configured as input */
            if (grp->in_ext_driven & (1U << i)) {
                /*
                 * Silicon Truth (DS60001504 §21.5.1):
                 * External active driver overrides internal weak pull resistor (~30 kΩ)
                 * for both driven LOW and driven HIGH.
                 */
                if (grp->in_ext & (1U << i)) {
                    in_val |= (1U << i);
                }
            } else if (cfg & PORT_PINCFG_PULLEN) {
                /* Floating externally: internal pull resistor steers level */
                if (grp->out & (1U << i)) {
                    in_val |= (1U << i);
                }
            }
        }
    }
    return in_val;
}

static uint64_t samd_port_read(void *opaque, hwaddr offset, unsigned size)
{
    SAMDPortState *s = opaque;
    int group = offset / 0x80;
    hwaddr reg_off = offset & 0x7F;

    if (group >= SAMD_PORT_NUM_GROUPS) {
        /* Groups 2 and 3 (Port C/D) are unimplemented on SAMD20E/G -> return 0 */
        return 0;
    }

    SAMDPortGroup *grp = &s->groups[group];
    uint32_t val32 = 0;

    switch (reg_off & ~3) {
    case 0x00: /* DIR */
        val32 = grp->dir;
        break;
    case 0x04: /* DIRCLR */
    case 0x08: /* DIRSET */
    case 0x0C: /* DIRTGL */
        val32 = 0; /* Write-only per DS60001504 Table 21-4 */
        break;
    case 0x10: /* OUT */
        val32 = grp->out;
        break;
    case 0x14: /* OUTCLR */
    case 0x18: /* OUTSET */
    case 0x1C: /* OUTTGL */
        val32 = 0; /* Write-only per DS60001504 Table 21-4 */
        break;
    case 0x20: /* IN */
        val32 = samd_port_calc_in(grp);
        break;
    case 0x24: /* CTRL */
        val32 = grp->ctrl;
        break;
    case 0x28: /* WRCONFIG (Write-Only per DS60001504 §21.8.11) */
        val32 = 0;
        break;
    case 0x2C: /* Reserved 0x2C..0x2F */
        val32 = 0;
        break;
    default:
        /* PMUX array: 0x30..0x3F (16 bytes) with strict bounds checking */
        if (reg_off >= 0x30 && reg_off < 0x40) {
            unsigned idx = reg_off - 0x30;
            uint32_t res = 0;
            for (unsigned b = 0; b < size && (idx + b) < 16; b++) {
                res |= ((uint32_t)grp->pmux[idx + b]) << (b * 8);
            }
            return res;
        }
        /* PINCFG array: 0x40..0x5F (32 bytes) with strict bounds checking */
        if (reg_off >= 0x40 && reg_off < 0x60) {
            unsigned idx = reg_off - 0x40;
            uint32_t res = 0;
            for (unsigned b = 0; b < size && (idx + b) < 32; b++) {
                res |= ((uint32_t)(grp->pincfg[idx + b] & PORT_PINCFG_MASK)) << (b * 8);
            }
            return res;
        }
        /* Reserved 0x60..0x7F */
        val32 = 0;
        break;
    }

    if (size == 1) {
        return (uint8_t)(val32 >> ((reg_off & 3) * 8));
    } else if (size == 2) {
        return (uint16_t)(val32 >> ((reg_off & 2) * 8));
    }
    return val32;
}

static void samd_port_check_extint_transition(SAMDPortState *s, int group,
                                              uint32_t old_out, uint32_t new_out)
{
    if (group == 0 && old_out != new_out) {
        uint32_t diff = old_out ^ new_out;
        for (int pin = 0; pin < 16; pin++) {
            if (diff & (1U << pin)) {
                qemu_set_irq(s->extint[pin], (new_out >> pin) & 1);
            }
        }
    }
}

static void samd_port_execute_wrconfig(SAMDPortGroup *grp, uint32_t value)
{
    uint16_t pinmask = value & PORT_WRCONFIG_PINMASK_MASK;
    bool hwsel = (value & PORT_WRCONFIG_HWSEL) != 0;
    int base_pin = hwsel ? 16 : 0;
    bool wrpinconfig = (value & PORT_WRCONFIG_WRPINCFG) != 0;
    bool wrpmux = (value & PORT_WRCONFIG_WRPMUX) != 0;
    uint8_t pmux_val = (value >> PORT_WRCONFIG_PMUX_POS) & 0x0F;

    uint8_t pincfg_val = ((value & PORT_WRCONFIG_PMUXEN) ? PORT_PINCFG_PMUXEN : 0) |
                         ((value & PORT_WRCONFIG_INEN)   ? PORT_PINCFG_INEN   : 0) |
                         ((value & PORT_WRCONFIG_PULLEN) ? PORT_PINCFG_PULLEN : 0) |
                         ((value & PORT_WRCONFIG_DRVSTR) ? PORT_PINCFG_DRVSTR : 0);

    for (int i = 0; i < 16; i++) {
        if (pinmask & (1U << i)) {
            int pin = base_pin + i;
            if (wrpinconfig) {
                grp->pincfg[pin] = pincfg_val & PORT_PINCFG_MASK;
            }
            if (wrpmux) {
                int pmux_idx = pin / 2;
                if (pin % 2 == 0) {
                    grp->pmux[pmux_idx] = (grp->pmux[pmux_idx] & PORT_PMUX_PMUXO_MASK) |
                                          (pmux_val & PORT_PMUX_PMUXE_MASK);
                } else {
                    grp->pmux[pmux_idx] = (grp->pmux[pmux_idx] & PORT_PMUX_PMUXE_MASK) |
                                          ((pmux_val << 4) & PORT_PMUX_PMUXO_MASK);
                }
            }
        }
    }
}

static void samd_port_write(void *opaque, hwaddr offset,
                            uint64_t value, unsigned size)
{
    SAMDPortState *s = opaque;
    int group = offset / 0x80;
    hwaddr reg_off = offset & 0x7F;

    if (group >= SAMD_PORT_NUM_GROUPS) {
        /* Unimplemented groups -> safely ignore */
        return;
    }

    SAMDPortGroup *grp = &s->groups[group];
    uint32_t val32 = (uint32_t)value;
    uint32_t old_out = grp->out;

    /* Handle 8-bit / 16-bit sub-word accesses for DIR / OUT / CTRL / WRCONFIG */
    if (reg_off < 0x2C) {
        uint32_t shift = (reg_off & 3) * 8;
        uint32_t mask = ((size == 4) ? 0xFFFFFFFFU : ((1U << (size * 8)) - 1)) << shift;
        uint32_t shifted_val = (val32 << shift) & mask;

        switch (reg_off & ~3) {
        case 0x00: /* DIR */
            grp->dir = (grp->dir & ~mask) | shifted_val;
            break;
        case 0x04: /* DIRCLR */
            grp->dir &= ~shifted_val;
            break;
        case 0x08: /* DIRSET */
            grp->dir |= shifted_val;
            break;
        case 0x0C: /* DIRTGL */
            grp->dir ^= shifted_val;
            break;
        case 0x10: /* OUT */
            grp->out = (grp->out & ~mask) | shifted_val;
            samd_port_check_extint_transition(s, group, old_out, grp->out);
            break;
        case 0x14: /* OUTCLR */
            grp->out &= ~shifted_val;
            samd_port_check_extint_transition(s, group, old_out, grp->out);
            break;
        case 0x18: /* OUTSET */
            grp->out |= shifted_val;
            samd_port_check_extint_transition(s, group, old_out, grp->out);
            break;
        case 0x1C: /* OUTTGL */
            grp->out ^= shifted_val;
            samd_port_check_extint_transition(s, group, old_out, grp->out);
            break;
        case 0x20: /* IN (Read-Only per DS60001504 §21.8.9) */
            qemu_log_mask(LOG_GUEST_ERROR,
                          "samd_port: write to read-only IN register ignored\n");
            break;
        case 0x24: /* CTRL */
            grp->ctrl = (grp->ctrl & ~mask) | shifted_val;
            break;
        case 0x28: /* WRCONFIG (32-bit atomic batch register per DS60001504 §21.8.11) */
            if (size != 4 || (reg_off & 3) != 0) {
                qemu_log_mask(LOG_GUEST_ERROR,
                              "samd_port: sub-word WRCONFIG write rejected per §21.8.11\n");
                break;
            }
            samd_port_execute_wrconfig(grp, (uint32_t)value & PORT_WRCONFIG_MASK);
            break;
        default:
            break;
        }
        return;
    }

    /* PMUX registers: 0x30..0x3F (16 bytes) */
    if (reg_off >= 0x30 && reg_off < 0x40) {
        unsigned idx = reg_off - 0x30;
        if (size == 1) {
            grp->pmux[idx] = (uint8_t)value & PORT_PMUX_MASK;
        } else if (size == 2) {
            grp->pmux[idx] = (uint8_t)value & PORT_PMUX_MASK;
            if (idx + 1 < 16) {
                grp->pmux[idx + 1] = (uint8_t)(value >> 8) & PORT_PMUX_MASK;
            }
        } else if (size == 4) {
            for (int b = 0; b < 4 && (idx + b) < 16; b++) {
                grp->pmux[idx + b] = (uint8_t)(value >> (b * 8)) & PORT_PMUX_MASK;
            }
        }
        return;
    }

    /* PINCFG registers: 0x40..0x5F (32 bytes) */
    if (reg_off >= 0x40 && reg_off < 0x60) {
        unsigned idx = reg_off - 0x40;
        if (size == 1) {
            grp->pincfg[idx] = (uint8_t)value & PORT_PINCFG_MASK;
        } else if (size == 2) {
            grp->pincfg[idx] = (uint8_t)value & PORT_PINCFG_MASK;
            if (idx + 1 < 32) {
                grp->pincfg[idx + 1] = (uint8_t)(value >> 8) & PORT_PINCFG_MASK;
            }
        } else if (size == 4) {
            for (int b = 0; b < 4 && (idx + b) < 32; b++) {
                grp->pincfg[idx + b] = (uint8_t)(value >> (b * 8)) & PORT_PINCFG_MASK;
            }
        }
        return;
    }
}

static const MemoryRegionOps samd_port_ops = {
    .read = samd_port_read,
    .write = samd_port_write,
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

static void samd_port_reset(DeviceState *dev)
{
    SAMDPortState *s = SAMD_PORT(dev);

    for (int g = 0; g < SAMD_PORT_NUM_GROUPS; g++) {
        SAMDPortGroup *grp = &s->groups[g];
        grp->dir = 0;
        grp->out = 0;
        grp->in_ext = 0;
        grp->in_ext_driven = 0;
        grp->ctrl = 0;
        memset(grp->pmux, 0, sizeof(grp->pmux));
        memset(grp->pincfg, 0, sizeof(grp->pincfg));
    }

    for (int i = 0; i < 16; i++) {
        qemu_set_irq(s->extint[i], 0);
    }
}

static void samd_port_init(Object *obj)
{
    SAMDPortState *s = SAMD_PORT(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &samd_port_ops, s,
                          TYPE_SAMD_PORT, 0x200);
    sysbus_init_mmio(sbd, &s->iomem);

    for (int i = 0; i < 16; i++) {
        sysbus_init_irq(sbd, &s->extint[i]);
    }
}

static int samd_port_post_load(void *opaque, int version_id)
{
    SAMDPortState *s = opaque;
    SAMDPortGroup *grp0 = &s->groups[0];

    for (int pin = 0; pin < 16; pin++) {
        int level;
        if (grp0->dir & (1U << pin)) {
            level = (grp0->out >> pin) & 1;
        } else if (grp0->in_ext_driven & (1U << pin)) {
            level = (grp0->in_ext >> pin) & 1;
        } else if (grp0->pincfg[pin] & PORT_PINCFG_PULLEN) {
            level = (grp0->out >> pin) & 1;
        } else {
            level = 0;
        }
        qemu_set_irq(s->extint[pin], level);
    }
    return 0;
}

static const VMStateDescription vmstate_samd_port_group = {
    .name = "samd_port_group",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(dir, SAMDPortGroup),
        VMSTATE_UINT32(out, SAMDPortGroup),
        VMSTATE_UINT32(in_ext, SAMDPortGroup),
        VMSTATE_UINT32(in_ext_driven, SAMDPortGroup),
        VMSTATE_UINT32(ctrl, SAMDPortGroup),
        VMSTATE_UINT8_ARRAY(pmux, SAMDPortGroup, 16),
        VMSTATE_UINT8_ARRAY(pincfg, SAMDPortGroup, 32),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_samd_port = {
    .name = "samd_port",
    .version_id = 1,
    .minimum_version_id = 1,
    .post_load = samd_port_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_STRUCT_ARRAY(groups, SAMDPortState, SAMD_PORT_NUM_GROUPS, 1,
                             vmstate_samd_port_group, SAMDPortGroup),
        VMSTATE_END_OF_LIST()
    }
};

static void samd_port_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, samd_port_reset);
    set_bit(DEVICE_CATEGORY_MISC, dc->categories);
    dc->vmsd = &vmstate_samd_port;
    dc->desc = "Microchip SAMD I/O Pin Controller & Pin Multiplexer (PORT/PMUX)";
}

static const TypeInfo samd_port_info = {
    .name          = TYPE_SAMD_PORT,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMDPortState),
    .instance_init = samd_port_init,
    .class_init    = samd_port_class_init,
};

static void samd_port_register_types(void)
{
    type_register_static(&samd_port_info);
}

type_init(samd_port_register_types)
