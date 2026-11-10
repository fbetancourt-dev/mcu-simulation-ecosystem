/*
 * Microchip SAMD External Interrupt Controller (EIC) Model for QEMU
 *
 * Implements EIC for ATSAMD20 / ATSAMD21:
 * - 16 external interrupt lines (EXTINT[15:0])
 * - Sense modes: NONE (0), RISE (1), FALL (2), BOTH (3), HIGH (4), LOW (5)
 * - Continuous level detection (HIGH / LOW persistent re-latch while level active)
 * - Persistent pin_level tracking across ENABLE toggles
 * - Byte/halfword access decoding (8-bit, 16-bit, 32-bit MMIO) across 0x00..0x1C
 * - Atomic INTENSET / INTENCLR
 * - W1C INTFLAG semantics
 * - Enable-protected registers (EVCTRL, CONFIG0, CONFIG1, NMICTRL, WAKEUP) per DS60001504 sec 20.8.5 / 21.6.5
 * - Dedicated NMI interrupt line (nmi_irq) driving Cortex-M0+ NMI exception
 * - Architectural Boundaries & Refinements (DS60001504 §26.6.2 / §29.6.3.1):
 *   CONFIG0/1.FILTENx and NMICTRL.NMIFILTEN bits are faithfully stored and read
 *   back (Refinement 1). Full periodic 3-sample majority voting clocked by
 *   GCLK_EIC requires a cycle-level clock model; in this event-driven QEMU
 *   model, 0->1 transitions emit LOG_GUEST_ERROR (Refinement 2) and propagate
 *   unfiltered to preserve deterministic edge detection (Refinement 3).
 * - STATUS.SYNCBUSY reads as constant 0 (instantaneous bus sync)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_eic.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

#define EIC_CTRL     0x00
#define EIC_STATUS   0x01
#define EIC_NMICTRL  0x02
#define EIC_NMIFLAG  0x03
#define EIC_EVCTRL   0x04
#define EIC_INTENCLR 0x08
#define EIC_INTENSET 0x0C
#define EIC_INTFLAG  0x10
#define EIC_WAKEUP   0x14
#define EIC_CONFIG0  0x18
#define EIC_CONFIG1  0x1C

static void samd_eic_warn_filter_unsupported(uint32_t old_cfg, uint32_t new_cfg,
                                             const char *reg_name)
{
    /*
     * Each 4-bit CONFIG slice has FILTEN at bit 3 (mask 0x88888888).
     * Fire the warning only on the 0->1 transition of any FILTEN bit.
     */
    uint32_t filten_mask = 0x88888888;
    if ((new_cfg & filten_mask) & ~(old_cfg & filten_mask)) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "SAMD EIC: %s.FILTENx set to 1 but GCLK_EIC-clocked "
                      "majority-vote filtering is not modeled in this build; "
                      "inputs are passed through unfiltered. "
                      "See DS60001504 §26.6.2.\n", reg_name);
    }
}

static void samd_eic_evaluate_level_sense(SAMDEICState *s)
{
    if (!(s->ctrl & 0x02)) {
        return; /* EIC disabled */
    }

    for (int line = 0; line < SAMD_EIC_NUM_LINES; line++) {
        uint32_t cfg = (line < 8) ? s->config[0] : s->config[1];
        int shift = (line % 8) * 4;
        int sense = (cfg >> shift) & 0x7;
        int pin_val = (s->pin_level >> line) & 1;

        if (sense == SAMD_EIC_SENSE_HIGH && pin_val == 1) {
            s->intflag |= (1 << line);
        } else if (sense == SAMD_EIC_SENSE_LOW && pin_val == 0) {
            s->intflag |= (1 << line);
        }
    }
}

static void samd_eic_update_irq(SAMDEICState *s)
{
    samd_eic_evaluate_level_sense(s);
    if (s->is_v2) {
        for (int i = 0; i < SAMD_EIC_NUM_LINES; i++) {
            bool line_irq = (s->intflag & (1U << i)) && (s->inten & (1U << i));
            qemu_set_irq(s->extint_irq[i], line_irq ? 1 : 0);
        }
    } else {
        bool level = (s->intflag & s->inten) != 0;
        qemu_set_irq(s->irq, level ? 1 : 0);
    }
}

void samd_eic_set_extint(SAMDEICState *s, int line, int level)
{
    if (line < 0 || line >= SAMD_EIC_NUM_LINES) {
        return;
    }

    /*
     * Silicon Truth (B1): Pin state tracking must ALWAYS mirror physical pin level,
     * even when EIC is disabled (ENABLE == 0), preventing phase/edge desynchronization.
     * Architectural Refinement 3: FILTENx is stored faithfully in CONFIGn; in this
     * event-driven QEMU model, input levels pass through directly to avoid suppressing
     * discrete pin edges (periodic 3-sample majority filtering requires GCLK_EIC clocking).
     */
    int old_level = (s->pin_level >> line) & 1;
    int new_level = level ? 1 : 0;
    if (new_level) {
        s->pin_level |= (1 << line);
    } else {
        s->pin_level &= ~(1 << line);
    }

    if (!(s->ctrl & 0x02)) {
        /* Detection and flag latching gated while EIC is disabled */
        return;
    }

    /* Extract SENSE configuration */
    uint32_t cfg = (line < 8) ? s->config[0] : s->config[1];
    int shift = (line % 8) * 4;
    int sense = (cfg >> shift) & 0x7;

    bool triggered = false;

    switch (sense) {
    case SAMD_EIC_SENSE_NONE:
        break;
    case SAMD_EIC_SENSE_RISE:
        if (old_level == 0 && new_level == 1) {
            triggered = true;
        }
        break;
    case SAMD_EIC_SENSE_FALL:
        if (old_level == 1 && new_level == 0) {
            triggered = true;
        }
        break;
    case SAMD_EIC_SENSE_BOTH:
        if (old_level != new_level) {
            triggered = true;
        }
        break;
    case SAMD_EIC_SENSE_HIGH:
        if (new_level == 1) {
            triggered = true;
        }
        break;
    case SAMD_EIC_SENSE_LOW:
        if (new_level == 0) {
            triggered = true;
        }
        break;
    default:
        break;
    }

    if (triggered) {
        s->intflag |= (1 << line);
        if (s->evctrl & (1 << line)) {
            qemu_set_irq(s->event_out[line], 1);
            qemu_set_irq(s->event_out[line], 0);
        }
        samd_eic_update_irq(s);
    }
}

static void samd_eic_update_nmi_irq(SAMDEICState *s)
{
    int sense = s->nmictrl & 0x7;
    if (sense == SAMD_EIC_SENSE_HIGH && s->nmi_pin_level == 1) {
        s->nmiflag |= 0x01;
    } else if (sense == SAMD_EIC_SENSE_LOW && s->nmi_pin_level == 0) {
        s->nmiflag |= 0x01;
    }
    if (s->nmi_irq) {
        qemu_set_irq(s->nmi_irq, (s->nmiflag & 0x01) ? 1 : 0);
    }
}

void samd_eic_set_nmi(SAMDEICState *s, int level)
{
    /*
     * DS60001504 §19.6.4.1 / §22.6.4.1 (Non-Maskable Interrupt):
     * "NMI detection is enabled only by the NMICTRL.NMISENSE value,
     *  and the EIC is not required to be enabled. When an NMI is detected,
     *  NMIFLAG.NMI is set and generates an interrupt request."
     * Architectural Refinement 3: NMIFILTEN is stored faithfully; input passes
     * through directly to avoid suppressing discrete pin transitions.
     */
    int old_level = s->nmi_pin_level;
    int new_level = level ? 1 : 0;
    s->nmi_pin_level = new_level;

    int sense = s->nmictrl & 0x7;
    bool triggered = false;

    switch (sense) {
    case SAMD_EIC_SENSE_NONE:
        break;
    case SAMD_EIC_SENSE_RISE:
        if (old_level == 0 && new_level == 1) {
            triggered = true;
        }
        break;
    case SAMD_EIC_SENSE_FALL:
        if (old_level == 1 && new_level == 0) {
            triggered = true;
        }
        break;
    case SAMD_EIC_SENSE_BOTH:
        if (old_level != new_level) {
            triggered = true;
        }
        break;
    case SAMD_EIC_SENSE_HIGH:
        if (new_level == 1) {
            triggered = true;
        }
        break;
    case SAMD_EIC_SENSE_LOW:
        if (new_level == 0) {
            triggered = true;
        }
        break;
    default:
        break;
    }

    if (triggered) {
        s->nmiflag |= 0x01;
    }
    samd_eic_update_nmi_irq(s);
}

static uint64_t samd_eic_read(void *opaque, hwaddr offset, unsigned size)
{
    SAMDEICState *s = opaque;

    if (s->is_v2) {
        /* SAM D51 EIC v2 decoding */
        if (offset == 0x00) {
            return s->ctrl;
        } else if (offset == 0x01) {
            return s->nmictrl;
        } else if (offset == 0x02 || offset == 0x03) {
            return (s->nmiflag >> ((offset - 0x02) * 8)) & 0xFF;
        } else if (offset >= 0x04 && offset < 0x08) {
            int shift = (offset - 0x04) * 8;
            return (s->syncbusy >> shift) & ((1ULL << (size * 8)) - 1);
        } else if (offset >= 0x08 && offset < 0x0C) {
            int shift = (offset - 0x08) * 8;
            return (s->evctrl >> shift) & ((1ULL << (size * 8)) - 1);
        } else if ((offset >= 0x0C && offset < 0x10) ||
                   (offset >= 0x10 && offset < 0x14)) {
            int base = (offset < 0x10) ? 0x0C : 0x10;
            int shift = (offset - base) * 8;
            return (s->inten >> shift) & ((1ULL << (size * 8)) - 1);
        } else if (offset >= 0x14 && offset < 0x18) {
            int shift = (offset - 0x14) * 8;
            return (s->intflag >> shift) & ((1ULL << (size * 8)) - 1);
        } else if (offset >= 0x18 && offset < 0x1C) {
            int shift = (offset - 0x18) * 8;
            return (s->asynch >> shift) & ((1ULL << (size * 8)) - 1);
        } else if (offset >= 0x1C && offset < 0x20) {
            int shift = (offset - 0x1C) * 8;
            return (s->config[0] >> shift) & ((1ULL << (size * 8)) - 1);
        } else if (offset >= 0x20 && offset < 0x24) {
            int shift = (offset - 0x20) * 8;
            return (s->config[1] >> shift) & ((1ULL << (size * 8)) - 1);
        } else if (offset >= 0x38 && offset < 0x3C) {
            int shift = (offset - 0x38) * 8;
            return (s->pin_level >> shift) & ((1ULL << (size * 8)) - 1);
        }
        return 0;
    }

    /* Bytes 0x00..0x03: Full size-sensitive multi-byte decoding (B3 fix) */
    if (offset < 4) {
        uint32_t w0 = (uint32_t)s->ctrl |
                      ((uint32_t)s->status << 8) |
                      ((uint32_t)s->nmictrl << 16) |
                      ((uint32_t)s->nmiflag << 24);
        int shift = offset * 8;
        return (w0 >> shift) & ((1ULL << (size * 8)) - 1);
    } else if (offset >= EIC_EVCTRL && offset < EIC_EVCTRL + 4) {
        int shift = (offset - EIC_EVCTRL) * 8;
        return (s->evctrl >> shift) & ((1ULL << (size * 8)) - 1);
    } else if ((offset >= EIC_INTENCLR && offset < EIC_INTENCLR + 4) ||
               (offset >= EIC_INTENSET && offset < EIC_INTENSET + 4)) {
        int base = (offset < EIC_INTENSET) ? EIC_INTENCLR : EIC_INTENSET;
        int shift = (offset - base) * 8;
        return (s->inten >> shift) & ((1ULL << (size * 8)) - 1);
    } else if (offset >= EIC_INTFLAG && offset < EIC_INTFLAG + 4) {
        int shift = (offset - EIC_INTFLAG) * 8;
        return (s->intflag >> shift) & ((1ULL << (size * 8)) - 1);
    } else if (offset >= EIC_WAKEUP && offset < EIC_WAKEUP + 4) {
        int shift = (offset - EIC_WAKEUP) * 8;
        return (s->wakeup >> shift) & ((1ULL << (size * 8)) - 1);
    } else if (offset >= EIC_CONFIG0 && offset < EIC_CONFIG0 + 4) {
        int shift = (offset - EIC_CONFIG0) * 8;
        return (s->config[0] >> shift) & ((1ULL << (size * 8)) - 1);
    } else if (offset >= EIC_CONFIG1 && offset < EIC_CONFIG1 + 4) {
        int shift = (offset - EIC_CONFIG1) * 8;
        return (s->config[1] >> shift) & ((1ULL << (size * 8)) - 1);
    }

    return 0;
}

static void samd_eic_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    SAMDEICState *s = opaque;
    uint32_t val = (uint32_t)value;

    if (s->is_v2) {
        bool enabled = (s->ctrl & 0x02) != 0;
        if (offset == 0x00) {
            if (val & 0x01) { /* SWRST */
                s->ctrl = 0;
                s->status = 0;
                s->nmictrl = 0;
                s->nmiflag = 0;
                s->syncbusy = 0;
                s->evctrl = 0;
                s->inten = 0;
                s->intflag = 0;
                s->asynch = 0;
                s->config[0] = 0;
                s->config[1] = 0;
                s->write_lockout_violation = false;
                samd_eic_update_irq(s);
                return;
            }
            bool prev = (s->ctrl & 0x02) != 0;
            s->ctrl = val & 0x06;
            if (!prev && (s->ctrl & 0x02)) {
                samd_eic_update_irq(s);
            }
        } else if (offset == 0x01) {
            if (enabled) {
                s->write_lockout_violation = true;
            } else {
                s->nmictrl = val & 0x0F;
            }
        } else if (offset == 0x02) {
            s->nmiflag &= ~val;
            samd_eic_update_nmi_irq(s);
        } else if (offset >= 0x08 && offset < 0x0C) {
            if (enabled) {
                s->write_lockout_violation = true;
            } else {
                int shift = (offset - 0x08) * 8;
                uint32_t mask = ((1ULL << (size * 8)) - 1) << shift;
                s->evctrl = (s->evctrl & ~mask) | ((val << shift) & mask);
            }
        } else if (offset >= 0x0C && offset < 0x10) {
            int shift = (offset - 0x0C) * 8;
            uint32_t mask = ((1ULL << (size * 8)) - 1) << shift;
            s->inten &= ~((val << shift) & mask);
            samd_eic_update_irq(s);
        } else if (offset >= 0x10 && offset < 0x14) {
            int shift = (offset - 0x10) * 8;
            uint32_t mask = ((1ULL << (size * 8)) - 1) << shift;
            s->inten |= (val << shift) & mask;
            samd_eic_update_irq(s);
        } else if (offset >= 0x14 && offset < 0x18) {
            int shift = (offset - 0x14) * 8;
            uint32_t mask = ((1ULL << (size * 8)) - 1) << shift;
            s->intflag &= ~((val << shift) & mask);
            samd_eic_update_irq(s);
        } else if (offset >= 0x18 && offset < 0x1C) {
            if (enabled) {
                s->write_lockout_violation = true;
            } else {
                s->asynch = val;
            }
        } else if (offset >= 0x1C && offset < 0x20) {
            if (enabled) {
                s->write_lockout_violation = true;
            } else {
                int shift = (offset - 0x1C) * 8;
                uint32_t mask = ((1ULL << (size * 8)) - 1) << shift;
                s->config[0] = (s->config[0] & ~mask) | ((val << shift) & mask);
            }
        } else if (offset >= 0x20 && offset < 0x24) {
            if (enabled) {
                s->write_lockout_violation = true;
            } else {
                int shift = (offset - 0x20) * 8;
                uint32_t mask = ((1ULL << (size * 8)) - 1) << shift;
                s->config[1] = (s->config[1] & ~mask) | ((val << shift) & mask);
            }
        }
        return;
    }

    /* Bytes 0x00..0x03: Size-sensitive sub-byte unpacking (B3 fix) & atomic bus transaction */
    if (offset < 4) {
        bool initial_enabled = (s->ctrl & 0x02) != 0;
        uint8_t new_ctrl = s->ctrl;
        bool has_ctrl_write = false;

        for (unsigned b = 0; b < size; b++) {
            hwaddr byte_addr = offset + b;
            uint8_t byte_val = (val >> (b * 8)) & 0xFF;

            if (byte_addr == EIC_CTRL) {
                if (byte_val & 0x01) {
                    /*
                     * SWRST: Software Reset
                     * Note: Physical pin levels (s->pin_level) are NOT reset by SWRST;
                     * external pins maintain their real physical states.
                     */
                    s->ctrl = 0;
                    s->status = 0;
                    s->nmictrl = 0;
                    s->nmiflag = 0;
                    s->evctrl = 0;
                    s->inten = 0;
                    s->intflag = 0;
                    s->wakeup = 0;
                    s->config[0] = 0;
                    s->config[1] = 0;
                    s->write_lockout_violation = false;
                    samd_eic_update_irq(s);
                    return;
                }
                new_ctrl = byte_val & 0x02;
                has_ctrl_write = true;
            } else if (byte_addr == EIC_STATUS) {
                /* Read-only status */
            } else if (byte_addr == EIC_NMICTRL) {
                if (initial_enabled) {
                    s->write_lockout_violation = true;
                } else {
                    uint8_t old_nmictrl = s->nmictrl;
                    s->nmictrl = byte_val & 0x0F;
                    if (!(old_nmictrl & 0x08) && (s->nmictrl & 0x08)) {
                        qemu_log_mask(LOG_GUEST_ERROR,
                                      "SAMD EIC: NMICTRL.NMIFILTEN set to 1 but GCLK_EIC-clocked "
                                      "majority-vote filtering is not modeled in this build; "
                                      "inputs are passed through unfiltered. "
                                      "See DS60001504 §26.6.2.\n");
                    }
                }
            } else if (byte_addr == EIC_NMIFLAG) {
                s->nmiflag &= ~(byte_val & 0x01);
                samd_eic_update_nmi_irq(s);
            }
        }

        if (has_ctrl_write) {
            bool prev_enable = (s->ctrl & 0x02) != 0;
            s->ctrl = new_ctrl;
            if (!prev_enable && (s->ctrl & 0x02)) {
                samd_eic_update_irq(s);
            }
        }
        return;
    } else if (offset >= EIC_EVCTRL && offset < EIC_EVCTRL + 4) {
        /*
         * Silicon Truth (DS60001504 sec 20.8.5 / sec 21.6.5):
         * "This register is enable-protected, meaning that it can only be written
         * when the EIC is disabled (CTRL.ENABLE is zero)."
         */
        if (s->ctrl & 0x02) {
            s->write_lockout_violation = true;
            return;
        }
        int shift = (offset - EIC_EVCTRL) * 8;
        uint32_t mask = ((1ULL << (size * 8)) - 1) << shift;
        s->evctrl = (s->evctrl & ~mask) | ((val << shift) & mask);
        s->evctrl &= 0xFFFF;
        return;
    } else if (offset >= EIC_INTENCLR && offset < EIC_INTENCLR + 4) {
        int shift = (offset - EIC_INTENCLR) * 8;
        uint32_t byte_mask = ((1ULL << (size * 8)) - 1) & 0xFFFF;
        uint32_t mask = (val & byte_mask) << shift;
        s->inten &= ~mask;
        samd_eic_update_irq(s);
        return;
    } else if (offset >= EIC_INTENSET && offset < EIC_INTENSET + 4) {
        int shift = (offset - EIC_INTENSET) * 8;
        uint32_t byte_mask = ((1ULL << (size * 8)) - 1) & 0xFFFF;
        uint32_t mask = (val & byte_mask) << shift;
        s->inten |= mask;
        s->inten &= 0xFFFF;
        samd_eic_update_irq(s);
        return;
    } else if (offset >= EIC_INTFLAG && offset < EIC_INTFLAG + 4) {
        /* W1C: writing 1 clears corresponding flag with exact sub-word mask */
        int shift = (offset - EIC_INTFLAG) * 8;
        uint32_t byte_mask = ((1ULL << (size * 8)) - 1) & 0xFFFF;
        uint32_t mask = (val & byte_mask) << shift;
        s->intflag &= ~mask;
        samd_eic_update_irq(s);
        return;
    } else if (offset >= EIC_WAKEUP && offset < EIC_WAKEUP + 4) {
        /*
         * DS60001504 §22.8.9: WAKEUP is enable-protected in silicon.
         */
        if (s->ctrl & 0x02) {
            s->write_lockout_violation = true;
            return;
        }
        int shift = (offset - EIC_WAKEUP) * 8;
        uint32_t mask = ((1ULL << (size * 8)) - 1) << shift;
        s->wakeup = (s->wakeup & ~mask) | ((val << shift) & mask);
        s->wakeup &= 0xFFFF;
        return;
    } else if (offset >= EIC_CONFIG0 && offset < EIC_CONFIG0 + 4) {
        if (s->ctrl & 0x02) {
            s->write_lockout_violation = true;
            return;
        }
        int shift = (offset - EIC_CONFIG0) * 8;
        uint32_t mask = ((1ULL << (size * 8)) - 1) << shift;
        uint32_t old_cfg = s->config[0];
        s->config[0] = (s->config[0] & ~mask) | ((val << shift) & mask);
        samd_eic_warn_filter_unsupported(old_cfg, s->config[0], "CONFIG0");
        return;
    } else if (offset >= EIC_CONFIG1 && offset < EIC_CONFIG1 + 4) {
        if (s->ctrl & 0x02) {
            s->write_lockout_violation = true;
            return;
        }
        int shift = (offset - EIC_CONFIG1) * 8;
        uint32_t mask = ((1ULL << (size * 8)) - 1) << shift;
        uint32_t old_cfg = s->config[1];
        s->config[1] = (s->config[1] & ~mask) | ((val << shift) & mask);
        samd_eic_warn_filter_unsupported(old_cfg, s->config[1], "CONFIG1");
        return;
    }
}

static const MemoryRegionOps samd_eic_ops = {
    .read = samd_eic_read,
    .write = samd_eic_write,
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

static void samd_eic_extint_handler(void *opaque, int n, int level)
{
    SAMDEICState *s = SAMD_EIC(opaque);
    samd_eic_set_extint(s, n, level);
}

static void samd_eic_nmi_gpio_handler(void *opaque, int n, int level)
{
    SAMDEICState *s = SAMD_EIC(opaque);
    samd_eic_set_nmi(s, level);
}

static void samd_eic_init(Object *obj)
{
    SAMDEICState *s = SAMD_EIC(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &samd_eic_ops, s,
                          TYPE_SAMD_EIC, 0x40);
    sysbus_init_mmio(sbd, &s->iomem);

    /* IRQ index 0: v1 multiplexed IRQ */
    sysbus_init_irq(sbd, &s->irq);

    /* IRQ indices 1..16: v2 discrete EXTINT[15:0] IRQs */
    for (int i = 0; i < SAMD_EIC_NUM_LINES; i++) {
        sysbus_init_irq(sbd, &s->extint_irq[i]);
    }

    /* IRQ index 17: NMI IRQ */
    sysbus_init_irq(sbd, &s->nmi_irq);

    /* Event outputs */
    for (int i = 0; i < SAMD_EIC_NUM_LINES; i++) {
        sysbus_init_irq(sbd, &s->event_out[i]);
    }

    qdev_init_gpio_in(DEVICE(s), samd_eic_extint_handler, SAMD_EIC_NUM_LINES);
    qdev_init_gpio_in_named(DEVICE(s), samd_eic_nmi_gpio_handler, "nmi-in", 1);
}

static void samd_eic_reset(DeviceState *dev)
{
    SAMDEICState *s = SAMD_EIC(dev);
    s->ctrl = 0;
    s->status = 0;
    s->nmictrl = 0;
    s->nmiflag = 0;
    s->syncbusy = 0;
    s->evctrl = 0;
    s->inten = 0;
    s->intflag = 0;
    s->wakeup = 0;
    s->asynch = 0;
    s->config[0] = 0;
    s->config[1] = 0;
    s->pin_level = 0;
    s->nmi_pin_level = 0;
    s->pinstate = 0;
    s->write_lockout_violation = false;
    samd_eic_update_irq(s);
    samd_eic_update_nmi_irq(s);
}

static const VMStateDescription vmstate_samd_eic = {
    .name = "samd_eic",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(is_v2, SAMDEICState),
        VMSTATE_UINT8(ctrl, SAMDEICState),
        VMSTATE_UINT8(status, SAMDEICState),
        VMSTATE_UINT8(nmictrl, SAMDEICState),
        VMSTATE_UINT8(nmiflag, SAMDEICState),
        VMSTATE_UINT32(syncbusy, SAMDEICState),
        VMSTATE_UINT32(evctrl, SAMDEICState),
        VMSTATE_UINT32(inten, SAMDEICState),
        VMSTATE_UINT32(intflag, SAMDEICState),
        VMSTATE_UINT32(wakeup, SAMDEICState),
        VMSTATE_UINT32(asynch, SAMDEICState),
        VMSTATE_UINT32_ARRAY(config, SAMDEICState, 2),
        VMSTATE_UINT16(pin_level, SAMDEICState),
        VMSTATE_UINT8(nmi_pin_level, SAMDEICState),
        VMSTATE_UINT32(pinstate, SAMDEICState),
        VMSTATE_BOOL(write_lockout_violation, SAMDEICState),
        VMSTATE_END_OF_LIST()
    }
};

static const Property samd_eic_properties[] = {
    DEFINE_PROP_BOOL("is-v2", SAMDEICState, is_v2, false),
};

static void samd_eic_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, samd_eic_reset);
    device_class_set_props(dc, samd_eic_properties);
    set_bit(DEVICE_CATEGORY_MISC, dc->categories);
    dc->vmsd = &vmstate_samd_eic;
}

static const TypeInfo samd_eic_info = {
    .name          = TYPE_SAMD_EIC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMDEICState),
    .instance_init = samd_eic_init,
    .class_init    = samd_eic_class_init,
};

static void samd_eic_register_types(void)
{
    type_register_static(&samd_eic_info);
}

type_init(samd_eic_register_types)
