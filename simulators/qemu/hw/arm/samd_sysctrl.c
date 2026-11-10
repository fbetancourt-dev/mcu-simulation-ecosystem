/*
 * Microchip SAMD SYSCTRL (System Controller) Model for QEMU
 *
 * Implements SYSCTRL for ATSAMD20 / ATSAMD21:
 * - Base address: 0x40000800, Size: 0x100, IRQ 1
 * - Power and Clocks Status Register (PCLKSR)
 * - Oscillators: XOSC, XOSC32K, OSC32K, OSCULP32K, OSC8M, DFLL48M
 * - Brown-Out Detector (BOD33)
 * - Voltage Regulator (VREG) and Voltage Reference (VREF)
 *
 * Conforms strictly to Microchip DS60001504 §17 and SAMD20 CMSIS component/sysctrl.h.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_sysctrl.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* Pure virtual-time stabilization delays */
#define SAMD_SYSCTRL_XOSC_DELAY_NS     50000ULL   /* 50 µs */
#define SAMD_SYSCTRL_XOSC32K_DELAY_NS  100000ULL  /* 100 µs */
#define SAMD_SYSCTRL_OSC32K_DELAY_NS   100000ULL  /* 100 µs */
#define SAMD_SYSCTRL_DFLL_DELAY_NS     200000ULL  /* 200 µs */

static void samd_sysctrl_update_irq(SAMDSysctrlState *s)
{
    bool level = ((s->intflag & s->inten) & SYSCTRL_INT_MASK) != 0;
    qemu_set_irq(s->irq, level);
}

static void samd_sysctrl_xosc_timer_cb(void *opaque)
{
    SAMDSysctrlState *s = opaque;
    s->pclksr |= SYSCTRL_PCLKSR_XOSCRDY;
    s->intflag |= SYSCTRL_INT_XOSCRDY;
    s->intflag &= SYSCTRL_INT_MASK;
    samd_sysctrl_update_irq(s);
}

static void samd_sysctrl_xosc32k_timer_cb(void *opaque)
{
    SAMDSysctrlState *s = opaque;
    s->pclksr |= SYSCTRL_PCLKSR_XOSC32KRDY;
    s->intflag |= SYSCTRL_INT_XOSC32KRDY;
    s->intflag &= SYSCTRL_INT_MASK;
    samd_sysctrl_update_irq(s);
}

static void samd_sysctrl_osc32k_timer_cb(void *opaque)
{
    SAMDSysctrlState *s = opaque;
    s->pclksr |= SYSCTRL_PCLKSR_OSC32KRDY;
    s->intflag |= SYSCTRL_INT_OSC32KRDY;
    s->intflag &= SYSCTRL_INT_MASK;
    samd_sysctrl_update_irq(s);
}

static void samd_sysctrl_dfll_timer_cb(void *opaque)
{
    SAMDSysctrlState *s = opaque;
    s->pclksr |= (SYSCTRL_PCLKSR_DFLLRDY |
                  SYSCTRL_PCLKSR_DFLLLCKC |
                  SYSCTRL_PCLKSR_DFLLLCKF);
    s->intflag |= (SYSCTRL_INT_DFLLRDY |
                   SYSCTRL_INT_DFLLLCKC |
                   SYSCTRL_INT_DFLLLCKF);
    s->intflag &= SYSCTRL_INT_MASK;
    samd_sysctrl_update_irq(s);
}

static uint64_t samd_sysctrl_read(void *opaque, hwaddr offset, unsigned size)
{
    SAMDSysctrlState *s = opaque;
    uint32_t val32 = 0;

    /* 32-bit: INTENCLR / INTENSET */
    if (offset < 0x08) {
        val32 = (s->inten & SYSCTRL_INT_MASK) >> ((offset & 3) * 8);
    }
    /* 32-bit: INTFLAG */
    else if (offset >= 0x08 && offset < 0x0C) {
        val32 = (s->intflag & SYSCTRL_INT_MASK) >> ((offset - 0x08) * 8);
    }
    /* 32-bit: PCLKSR */
    else if (offset >= 0x0C && offset < 0x10) {
        val32 = (s->pclksr & SYSCTRL_PCLKSR_MASK) >> ((offset - 0x0C) * 8);
    }
    /* 16-bit: XOSC at 0x10 */
    else if (offset >= 0x10 && offset < 0x12) {
        val32 = (s->xosc & SYSCTRL_XOSC_MASK) >> ((offset - 0x10) * 8);
    }
    /* Reserved 0x12..0x13 */
    else if (offset >= 0x12 && offset < 0x14) {
        val32 = 0;
    }
    /* 16-bit: XOSC32K at 0x14 */
    else if (offset >= 0x14 && offset < 0x16) {
        val32 = (s->xosc32k & SYSCTRL_XOSC32K_MASK) >> ((offset - 0x14) * 8);
    }
    /* Reserved 0x16..0x17 */
    else if (offset >= 0x16 && offset < 0x18) {
        val32 = 0;
    }
    /* 32-bit: OSC32K at 0x18 */
    else if (offset >= 0x18 && offset < 0x1C) {
        val32 = (s->osc32k & SYSCTRL_OSC32K_MASK) >> ((offset - 0x18) * 8);
    }
    /* 8-bit: OSCULP32K at 0x1C */
    else if (offset == 0x1C) {
        val32 = s->osculp32k & SYSCTRL_OSCULP32K_MASK;
    }
    /* Reserved 0x1D..0x1F */
    else if (offset >= 0x1D && offset < 0x20) {
        val32 = 0;
    }
    /* 32-bit: OSC8M at 0x20 */
    else if (offset >= 0x20 && offset < 0x24) {
        val32 = (s->osc8m & SYSCTRL_OSC8M_MASK) >> ((offset - 0x20) * 8);
    }
    /* 16-bit: DFLLCTRL at 0x24 */
    else if (offset >= 0x24 && offset < 0x26) {
        val32 = (s->dfllctrl & SYSCTRL_DFLLCTRL_MASK) >> ((offset - 0x24) * 8);
    }
    /* Reserved 0x26..0x27 */
    else if (offset >= 0x26 && offset < 0x28) {
        val32 = 0;
    }
    /* 32-bit: DFLLVAL at 0x28 */
    else if (offset >= 0x28 && offset < 0x2C) {
        val32 = (s->dfllval & SYSCTRL_DFLLVAL_MASK) >> ((offset - 0x28) * 8);
    }
    /* 32-bit: DFLLMUL at 0x2C */
    else if (offset >= 0x2C && offset < 0x30) {
        val32 = (s->dfllmul & SYSCTRL_DFLLMUL_MASK) >> ((offset - 0x2C) * 8);
    }
    /* 8-bit: DFLLSYNC at 0x30 */
    else if (offset == 0x30) {
        val32 = s->dfllsync & 0x80;
    }
    /* Reserved 0x31..0x33 */
    else if (offset >= 0x31 && offset < 0x34) {
        val32 = 0;
    }
    /* 32-bit: BOD33 at 0x34 */
    else if (offset >= 0x34 && offset < 0x38) {
        val32 = (s->bod33 & SYSCTRL_BOD33_MASK) >> ((offset - 0x34) * 8);
    }
    /* Reserved 0x38..0x3B */
    else if (offset >= 0x38 && offset < 0x3C) {
        val32 = 0;
    }
    /* 16-bit: VREG at 0x3C */
    else if (offset >= 0x3C && offset < 0x3E) {
        val32 = (s->vreg & SYSCTRL_VREG_MASK) >> ((offset - 0x3C) * 8);
    }
    /* Reserved 0x3E..0x3F */
    else if (offset >= 0x3E && offset < 0x40) {
        val32 = 0;
    }
    /* 32-bit: VREF at 0x40 */
    else if (offset >= 0x40 && offset < 0x44) {
        val32 = (s->vref & SYSCTRL_VREF_MASK) >> ((offset - 0x40) * 8);
    }
    else {
        val32 = 0;
    }

    if (size == 1) {
        return (uint8_t)val32;
    } else if (size == 2) {
        return (uint16_t)val32;
    }
    return val32;
}

/* Helper to merge sub-word writes into 16-bit registers */
static inline uint16_t samd_sysctrl_merge_u16(uint16_t old_val, hwaddr offset,
                                              uint64_t value, unsigned size)
{
    if (size >= 2) {
        return (uint16_t)value;
    }
    unsigned shift = (offset & 1) * 8;
    uint16_t mask = 0xFFU << shift;
    return (old_val & ~mask) | (((uint16_t)value & 0xFFU) << shift);
}

/* Helper to merge sub-word writes into 32-bit registers */
static inline uint32_t samd_sysctrl_merge_u32(uint32_t old_val, hwaddr offset,
                                              uint64_t value, unsigned size)
{
    if (size >= 4) {
        return (uint32_t)value;
    }
    unsigned shift = (offset & 3) * 8;
    uint32_t mask = ((1ULL << (size * 8)) - 1) << shift;
    return (old_val & ~mask) | (((uint32_t)value << shift) & mask);
}

static void samd_sysctrl_write(void *opaque, hwaddr offset,
                               uint64_t value, unsigned size)
{
    SAMDSysctrlState *s = opaque;

    /* 0x00..0x03: INTENCLR (Atomic clear) */
    if (offset < 0x04) {
        uint32_t shift = (offset & 3) * 8;
        uint32_t mask = ((1ULL << (size * 8)) - 1) << shift;
        s->inten &= ~(((uint32_t)value << shift) & mask & SYSCTRL_INT_MASK);
        s->inten &= SYSCTRL_INT_MASK;
        samd_sysctrl_update_irq(s);
        return;
    }

    /* 0x04..0x07: INTENSET (Atomic set) */
    if (offset >= 0x04 && offset < 0x08) {
        uint32_t shift = (offset & 3) * 8;
        uint32_t mask = ((1ULL << (size * 8)) - 1) << shift;
        s->inten |= (((uint32_t)value << shift) & mask & SYSCTRL_INT_MASK);
        s->inten &= SYSCTRL_INT_MASK;
        samd_sysctrl_update_irq(s);
        return;
    }

    /* 0x08..0x0B: INTFLAG (W1C semantics) */
    if (offset >= 0x08 && offset < 0x0C) {
        uint32_t shift = (offset & 3) * 8;
        uint32_t mask = ((1ULL << (size * 8)) - 1) << shift;
        s->intflag &= ~(((uint32_t)value << shift) & mask & SYSCTRL_INT_MASK);
        s->intflag &= SYSCTRL_INT_MASK;
        samd_sysctrl_update_irq(s);
        return;
    }

    /* 0x0C..0x0F: PCLKSR (Read-Only per DS60001504 §17.8.4) */
    if (offset >= 0x0C && offset < 0x10) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "samd_sysctrl: write to read-only PCLKSR at 0x%" HWADDR_PRIx " ignored\n",
                      offset);
        return;
    }

    /* 0x10..0x11: XOSC (16-bit register) */
    if (offset >= 0x10 && offset < 0x12) {
        uint16_t old_val = s->xosc;
        uint16_t merged = samd_sysctrl_merge_u16(old_val, offset - 0x10, value, size);
        s->xosc = merged & SYSCTRL_XOSC_MASK;
        bool old_en = (old_val & 0x02) != 0;
        bool new_en = (s->xosc & 0x02) != 0;
        if (new_en && !old_en) {
            s->pclksr &= ~SYSCTRL_PCLKSR_XOSCRDY;
            timer_mod(s->xosc_timer,
                      qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + SAMD_SYSCTRL_XOSC_DELAY_NS);
        } else if (!new_en && old_en) {
            s->pclksr &= ~SYSCTRL_PCLKSR_XOSCRDY;
            timer_del(s->xosc_timer);
        }
        return;
    }

    /* Reserved 0x12..0x13 */
    if (offset >= 0x12 && offset < 0x14) {
        return;
    }

    /* 0x14..0x15: XOSC32K (16-bit register) */
    if (offset >= 0x14 && offset < 0x16) {
        uint16_t old_val = s->xosc32k;
        uint16_t merged = samd_sysctrl_merge_u16(old_val, offset - 0x14, value, size);
        s->xosc32k = merged & SYSCTRL_XOSC32K_MASK;
        bool old_en = (old_val & 0x02) != 0;
        bool new_en = (s->xosc32k & 0x02) != 0;
        if (new_en && !old_en) {
            s->pclksr &= ~SYSCTRL_PCLKSR_XOSC32KRDY;
            timer_mod(s->xosc32k_timer,
                      qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + SAMD_SYSCTRL_XOSC32K_DELAY_NS);
        } else if (!new_en && old_en) {
            s->pclksr &= ~SYSCTRL_PCLKSR_XOSC32KRDY;
            timer_del(s->xosc32k_timer);
        }
        return;
    }

    /* Reserved 0x16..0x17 */
    if (offset >= 0x16 && offset < 0x18) {
        return;
    }

    /* 0x18..0x1B: OSC32K (32-bit register) */
    if (offset >= 0x18 && offset < 0x1C) {
        uint32_t old_val = s->osc32k;
        uint32_t merged = samd_sysctrl_merge_u32(old_val, offset - 0x18, value, size);
        s->osc32k = merged & SYSCTRL_OSC32K_MASK;
        bool old_en = (old_val & 0x02) != 0;
        bool new_en = (s->osc32k & 0x02) != 0;
        if (new_en && !old_en) {
            s->pclksr &= ~SYSCTRL_PCLKSR_OSC32KRDY;
            timer_mod(s->osc32k_timer,
                      qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + SAMD_SYSCTRL_OSC32K_DELAY_NS);
        } else if (!new_en && old_en) {
            s->pclksr &= ~SYSCTRL_PCLKSR_OSC32KRDY;
            timer_del(s->osc32k_timer);
        }
        return;
    }

    /* 0x1C: OSCULP32K (8-bit register) */
    if (offset == 0x1C) {
        s->osculp32k = (uint8_t)(value & SYSCTRL_OSCULP32K_MASK);
        return;
    }

    /* Reserved 0x1D..0x1F */
    if (offset >= 0x1D && offset < 0x20) {
        return;
    }

    /* 0x20..0x23: OSC8M (32-bit register) */
    if (offset >= 0x20 && offset < 0x24) {
        uint32_t old_val = s->osc8m;
        uint32_t merged = samd_sysctrl_merge_u32(old_val, offset - 0x20, value, size);
        s->osc8m = merged & SYSCTRL_OSC8M_MASK;
        bool old_en = (old_val & 0x02) != 0;
        bool new_en = (s->osc8m & 0x02) != 0;
        if (new_en && !old_en) {
            s->pclksr |= SYSCTRL_PCLKSR_OSC8MRDY;
            s->intflag |= SYSCTRL_INT_OSC8MRDY;
            s->intflag &= SYSCTRL_INT_MASK;
            samd_sysctrl_update_irq(s);
        } else if (!new_en && old_en) {
            s->pclksr &= ~SYSCTRL_PCLKSR_OSC8MRDY;
        }
        return;
    }

    /* 0x24..0x25: DFLLCTRL (16-bit register) */
    if (offset >= 0x24 && offset < 0x26) {
        uint16_t old_val = s->dfllctrl;
        uint16_t merged = samd_sysctrl_merge_u16(old_val, offset - 0x24, value, size);
        s->dfllctrl = merged & SYSCTRL_DFLLCTRL_MASK;
        bool old_en = (old_val & 0x02) != 0;
        bool new_en = (s->dfllctrl & 0x02) != 0;
        if (new_en && !old_en) {
            s->pclksr &= ~(SYSCTRL_PCLKSR_DFLLRDY |
                           SYSCTRL_PCLKSR_DFLLLCKC |
                           SYSCTRL_PCLKSR_DFLLLCKF);
            timer_mod(s->dfll_timer,
                      qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + SAMD_SYSCTRL_DFLL_DELAY_NS);
        } else if (!new_en && old_en) {
            s->pclksr &= ~(SYSCTRL_PCLKSR_DFLLRDY |
                           SYSCTRL_PCLKSR_DFLLLCKC |
                           SYSCTRL_PCLKSR_DFLLLCKF);
            timer_del(s->dfll_timer);
        }
        return;
    }

    /* Reserved 0x26..0x27 */
    if (offset >= 0x26 && offset < 0x28) {
        return;
    }

    /* 0x28..0x2B: DFLLVAL (32-bit register) */
    if (offset >= 0x28 && offset < 0x2C) {
        uint32_t old_val = s->dfllval;
        uint32_t merged = samd_sysctrl_merge_u32(old_val, offset - 0x28, value, size);
        s->dfllval = merged & SYSCTRL_DFLLVAL_MASK;
        return;
    }

    /* 0x2C..0x2F: DFLLMUL (32-bit register) */
    if (offset >= 0x2C && offset < 0x30) {
        uint32_t old_val = s->dfllmul;
        uint32_t merged = samd_sysctrl_merge_u32(old_val, offset - 0x2C, value, size);
        s->dfllmul = merged & SYSCTRL_DFLLMUL_MASK;
        return;
    }

    /* 0x30: DFLLSYNC (8-bit register, bit 7 READREQ masked) */
    if (offset == 0x30) {
        s->dfllsync = (uint8_t)(value & 0x80);
        return;
    }

    /* Reserved 0x31..0x33 */
    if (offset >= 0x31 && offset < 0x34) {
        return;
    }

    /* 0x34..0x37: BOD33 (32-bit register) */
    if (offset >= 0x34 && offset < 0x38) {
        uint32_t old_val = s->bod33;
        uint32_t merged = samd_sysctrl_merge_u32(old_val, offset - 0x34, value, size);
        s->bod33 = merged & SYSCTRL_BOD33_MASK;
        bool old_en = (old_val & 0x02) != 0;
        bool new_en = (s->bod33 & 0x02) != 0;
        if (new_en && !old_en) {
            s->pclksr |= SYSCTRL_PCLKSR_BOD33RDY;
            s->intflag |= SYSCTRL_INT_BOD33RDY;
            s->intflag &= SYSCTRL_INT_MASK;
            samd_sysctrl_update_irq(s);
        }
        return;
    }

    /* Reserved 0x38..0x3B */
    if (offset >= 0x38 && offset < 0x3C) {
        return;
    }

    /* 0x3C..0x3D: VREG (16-bit register) */
    if (offset >= 0x3C && offset < 0x3E) {
        uint16_t old_val = s->vreg;
        uint16_t merged = samd_sysctrl_merge_u16(old_val, offset - 0x3C, value, size);
        s->vreg = merged & SYSCTRL_VREG_MASK;
        return;
    }

    /* Reserved 0x3E..0x3F */
    if (offset >= 0x3E && offset < 0x40) {
        return;
    }

    /* 0x40..0x43: VREF (32-bit register) */
    if (offset >= 0x40 && offset < 0x44) {
        uint32_t old_val = s->vref;
        uint32_t merged = samd_sysctrl_merge_u32(old_val, offset - 0x40, value, size);
        s->vref = merged & SYSCTRL_VREF_MASK;
        return;
    }
}

static const MemoryRegionOps samd_sysctrl_ops = {
    .read = samd_sysctrl_read,
    .write = samd_sysctrl_write,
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

static void samd_sysctrl_reset(DeviceState *dev)
{
    SAMDSysctrlState *s = SAMD_SYSCTRL(dev);

    s->inten = 0;
    s->intflag = 0;
    s->pclksr = SYSCTRL_PCLKSR_RESET;

    s->xosc = SYSCTRL_XOSC_RESET;
    s->xosc32k = SYSCTRL_XOSC32K_RESET;
    s->osc32k = SYSCTRL_OSC32K_RESET;
    s->osculp32k = SYSCTRL_OSCULP32K_RESET;
    s->osc8m = SYSCTRL_OSC8M_RESET;
    s->dfllctrl = 0;
    s->dfllval = 0;
    s->dfllmul = 0;
    s->dfllsync = 0;
    s->bod33 = 0;
    s->vreg = 0;
    s->vref = 0;

    /* In reset state, OSC8M is enabled by default and ready for CPU execution */
    if (s->osc8m & 0x02) {
        s->pclksr |= SYSCTRL_PCLKSR_OSC8MRDY;
    }

    timer_del(s->xosc_timer);
    timer_del(s->xosc32k_timer);
    timer_del(s->osc32k_timer);
    timer_del(s->dfll_timer);

    samd_sysctrl_update_irq(s);
}

static void samd_sysctrl_init(Object *obj)
{
    SAMDSysctrlState *s = SAMD_SYSCTRL(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &samd_sysctrl_ops, s,
                          TYPE_SAMD_SYSCTRL, 0x100);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);

    s->xosc_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, samd_sysctrl_xosc_timer_cb, s);
    s->xosc32k_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, samd_sysctrl_xosc32k_timer_cb, s);
    s->osc32k_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, samd_sysctrl_osc32k_timer_cb, s);
    s->dfll_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, samd_sysctrl_dfll_timer_cb, s);
}

static int samd_sysctrl_post_load(void *opaque, int version_id)
{
    SAMDSysctrlState *s = opaque;
    samd_sysctrl_update_irq(s);
    return 0;
}

static const VMStateDescription vmstate_samd_sysctrl = {
    .name = "samd_sysctrl",
    .version_id = 1,
    .minimum_version_id = 1,
    .post_load = samd_sysctrl_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(inten, SAMDSysctrlState),
        VMSTATE_UINT32(intflag, SAMDSysctrlState),
        VMSTATE_UINT32(pclksr, SAMDSysctrlState),
        VMSTATE_UINT16(xosc, SAMDSysctrlState),
        VMSTATE_UINT16(xosc32k, SAMDSysctrlState),
        VMSTATE_UINT32(osc32k, SAMDSysctrlState),
        VMSTATE_UINT8(osculp32k, SAMDSysctrlState),
        VMSTATE_UINT32(osc8m, SAMDSysctrlState),
        VMSTATE_UINT16(dfllctrl, SAMDSysctrlState),
        VMSTATE_UINT32(dfllval, SAMDSysctrlState),
        VMSTATE_UINT32(dfllmul, SAMDSysctrlState),
        VMSTATE_UINT8(dfllsync, SAMDSysctrlState),
        VMSTATE_UINT32(bod33, SAMDSysctrlState),
        VMSTATE_UINT16(vreg, SAMDSysctrlState),
        VMSTATE_UINT32(vref, SAMDSysctrlState),
        VMSTATE_TIMER_PTR(xosc_timer, SAMDSysctrlState),
        VMSTATE_TIMER_PTR(xosc32k_timer, SAMDSysctrlState),
        VMSTATE_TIMER_PTR(osc32k_timer, SAMDSysctrlState),
        VMSTATE_TIMER_PTR(dfll_timer, SAMDSysctrlState),
        VMSTATE_END_OF_LIST()
    }
};

static void samd_sysctrl_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, samd_sysctrl_reset);
    set_bit(DEVICE_CATEGORY_MISC, dc->categories);
    dc->vmsd = &vmstate_samd_sysctrl;
    dc->desc = "Microchip SAMD System Controller (SYSCTRL)";
}

static const TypeInfo samd_sysctrl_info = {
    .name          = TYPE_SAMD_SYSCTRL,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMDSysctrlState),
    .instance_init = samd_sysctrl_init,
    .class_init    = samd_sysctrl_class_init,
};

static void samd_sysctrl_register_types(void)
{
    type_register_static(&samd_sysctrl_info);
}

type_init(samd_sysctrl_register_types)
