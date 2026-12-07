/*
 * Microchip SAM Pulse Width Modulation (PWM) Controller Model for QEMU
 *
 * Compatible with PWM0 on ATSAME70Q21B.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/sam_pwm.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* Global Registers */
#define PWM_CLK   0x00
#define PWM_ENA   0x04
#define PWM_DIS   0x08
#define PWM_SR    0x0C
#define PWM_IER1  0x10
#define PWM_IDR1  0x14
#define PWM_IMR1  0x18
#define PWM_ISR1  0x1C
#define PWM_WPCR  0xE4
#define PWM_WPSR  0xE8

#define PWM_WPKEY 0x50574D00U /* "PWM" in bits [31:8] */

/* Channel Offsets */
#define PWM_CH_BASE 0x200
#define PWM_CH_SIZE 0x20

#define CH_CMR      0x00
#define CH_CDTY     0x04
#define CH_CDTYUPD  0x08
#define CH_CPRD     0x0C
#define CH_CPRDUPD  0x10
#define CH_CCNT     0x14
#define CH_DT       0x18
#define CH_DTUPD    0x1C

static void sam_pwm_log_channel(SamPwmState *s, int ch)
{
    uint32_t cprd = s->channels[ch].cprd;
    uint32_t cdty = s->channels[ch].cdty;
    float duty_pct = 0.0f;

    if (cprd > 0) {
        duty_pct = ((float)cdty / (float)cprd) * 100.0f;
    }

    printf("\n>>> [QEMU PWM0] Channel %d Active -> CPRD=%u, CDTY=%u (Duty: %.1f%%)\n",
           ch, cprd, cdty, duty_pct);
    fflush(stdout);
}

static uint64_t sam_pwm_read(void *opaque, hwaddr offset, unsigned size)
{
    SamPwmState *s = opaque;
    uint32_t val = 0;

    if (offset >= 0x130 && offset < 0x1B0) {
        int n = (offset - 0x130) >> 4;
        hwaddr sub = (offset - 0x130) & 0x0F;
        if (sub == 0x00) {
            return s->cmpv[n];
        } else if (sub == 0x08) {
            return s->cmpm[n];
        }
        return 0;
    }

    if (offset < PWM_CH_BASE) {
        switch (offset) {
        case PWM_CLK:
            val = s->clk;
            break;
        case PWM_SR:
            val = s->sr;
            break;
        case PWM_IMR1:
            val = s->imr1;
            break;
        case PWM_ISR1:
            val = s->isr1;
            s->isr1 = 0;
            qemu_set_irq(s->irq, (s->isr2 & s->imr2) != 0);
            break;
        case 0x20: val = s->scm; break;
        case 0x28: val = s->scuc; break;
        case 0x2C: val = s->scup; break;
        case 0x3C: /* PWM_IMR2 */
            val = s->imr2;
            break;
        case 0x40: /* PWM_ISR2 */
            val = s->isr2;
            s->isr2 = 0;
            qemu_set_irq(s->irq, (s->isr1 & s->imr1) != 0);
            break;
        case 0x54: val = s->os; break;
        case 0x58: val = s->oov; break;
        case 0x5C: val = s->fmr; break;
        case 0x60: val = s->fsr; break;
        case 0x68: val = s->fpv1; break;
        case 0x6C: val = s->fpe; break;
        case 0x7C: val = s->elmr[0]; break;
        case 0x80: val = s->elmr[1]; break;
        case 0xC0: val = s->fpv2; break;
        case 0xFC: /* PWM_VERSION */
            val = 0x00000511U;
            break;
        case PWM_WPSR:
            val = (s->wpcr & 0x3FU) | (s->wpsr & 0xFFFF0080U);
            s->wpsr = 0; /* Clear WPVS/WPVSRC; keep WPSWS */
            break;
        default:
            break;
        }
    } else {
        int ch = (offset - PWM_CH_BASE) / PWM_CH_SIZE;
        hwaddr ch_offset = (offset - PWM_CH_BASE) % PWM_CH_SIZE;

        if (ch >= 0 && ch < 4) {
            switch (ch_offset) {
            case CH_CMR:
                val = s->channels[ch].cmr;
                break;
            case CH_CDTY:
                val = s->channels[ch].cdty;
                break;
            case CH_CPRD:
                val = s->channels[ch].cprd;
                break;
            case CH_CCNT:
                if ((s->sr & (1U << ch)) && s->channels[ch].cprd > 0) {
                    s->channels[ch].ccnt = (s->channels[ch].ccnt + 1U) % s->channels[ch].cprd;
                    if (s->channels[ch].ccnt == 0) {
                        s->isr1 |= (1U << ch);
                        qemu_set_irq(s->irq, (s->isr1 & s->imr1) != 0);
                    }
                }
                val = s->channels[ch].ccnt;
                break;
            case CH_DT:
                val = s->channels[ch].dt;
                break;
            default:
                break;
            }
        }
    }

    return val;
}

static void sam_pwm_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    SamPwmState *s = opaque;
    uint32_t val32 = value;

    if (offset >= 0x130 && offset < 0x1B0) {
        int n = (offset - 0x130) >> 4;
        hwaddr sub = (offset - 0x130) & 0x0F;
        if (s->wpcr & (1U << 1)) {
            s->wpsr = (1U << 7) | ((uint32_t)offset << 16);
            return;
        }
        if (sub == 0x00 || sub == 0x04) {
            s->cmpv[n] = val32 & 0x0100FFFFU;
        } else if (sub == 0x08 || sub == 0x0C) {
            s->cmpm[n] = val32 & 0x000F0FF1U;
        }
        return;
    }

    if (offset < PWM_CH_BASE) {
        switch (offset) {
        case PWM_CLK:
            if (s->wpcr & 0x01) { /* Group 0 (PWM_CLK) protected */
                s->wpsr = (1U << 7) | (PWM_CLK << 16);
                qemu_log_mask(LOG_GUEST_ERROR, "sam_pwm: write to PWM_CLK blocked by WP\n");
                return;
            }
            s->clk = val32 & 0x0FFF0FFFU;
            break;
        case PWM_ENA:
            s->sr |= val32;
            for (int i = 0; i < 4; i++) {
                if (val32 & (1U << i)) {
                    if (s->channels[i].cprd > 0) {
                        s->channels[i].ccnt = 1;
                        s->isr1 |= (1U << i);
                        qemu_set_irq(s->irq, (s->isr1 & s->imr1) != 0);
                    }
                    sam_pwm_log_channel(s, i);
                }
            }
            break;
        case PWM_DIS:
            s->sr &= ~val32;
            break;
        case PWM_IER1:
            s->imr1 = (s->imr1 | val32) & 0x000F000FU;
            qemu_set_irq(s->irq, (s->isr1 & s->imr1) != 0);
            break;
        case PWM_IDR1:
            s->imr1 = (s->imr1 & ~val32) & 0x000F000FU;
            qemu_set_irq(s->irq, ((s->isr1 & s->imr1) | (s->isr2 & s->imr2)) != 0);
            break;
        case 0x20: /* PWM_SCM */
            if (s->wpcr & 0x01) { s->wpsr = (1U << 7) | (0x20U << 16); return; }
            s->scm = val32 & 0x00F3000FU;
            break;
        case 0x28: s->scuc = val32 & 0x1U; break;
        case 0x2C: s->scup = val32 & 0xFFU; break;
        case 0x30: s->scup = (s->scup & 0xF0U) | (val32 & 0x0FU); break;
        case 0x34: /* PWM_IER2 */
            s->imr2 = (s->imr2 | val32) & 0x00FFFF09U;
            qemu_set_irq(s->irq, ((s->isr1 & s->imr1) | (s->isr2 & s->imr2)) != 0);
            break;
        case 0x38: /* PWM_IDR2 */
            s->imr2 = (s->imr2 & ~val32) & 0x00FFFF09U;
            qemu_set_irq(s->irq, ((s->isr1 & s->imr1) | (s->isr2 & s->imr2)) != 0);
            break;
        case 0x44: case 0x4C: s->os |= (val32 & 0x000F000FU); break;  /* OSS/OSSUPD */
        case 0x48: case 0x50: s->os &= ~(val32 & 0x000F000FU); break; /* OSC/OSCUPD */
        case 0x58: s->oov = val32 & 0x000F000FU; break;
        case 0x5C:
            if (s->wpcr & 0x20) { s->wpsr = (1U << 7) | (0x5CU << 16); return; }
            s->fmr = val32 & 0x00FFFFFFU;
            break;
        case 0x64: s->fsr &= ~val32; break;
        case 0x68:
            if (s->wpcr & 0x20) { s->wpsr = (1U << 7) | (0x68U << 16); return; }
            s->fpv1 = val32 & 0x000F000FU;
            break;
        case 0x6C:
            if (s->wpcr & 0x20) { s->wpsr = (1U << 7) | (0x6CU << 16); return; }
            s->fpe = val32;
            break;
        case 0x7C:
            if (s->wpcr & (1U << 1)) { s->wpsr = (1U << 7) | (0x7CU << 16); return; }
            s->elmr[0] = val32 & 0x000000FFU;
            break;
        case 0x80:
            if (s->wpcr & (1U << 1)) { s->wpsr = (1U << 7) | (0x80U << 16); return; }
            s->elmr[1] = val32 & 0x000000FFU;
            break;
        case 0xC0:
            if (s->wpcr & (1U << 4)) { s->wpsr = (1U << 7) | (0xC0U << 16); return; }
            s->fpv2 = val32 & 0x000F000FU;
            break;
        case PWM_WPCR:
            if ((val32 & 0xFFFFFF00U) == PWM_WPKEY) {
                uint8_t cmd = val32 & 0x03;
                uint8_t groups = (val32 >> 2) & 0x3F;
                if (cmd == 1) {
                    s->wpcr |= groups;
                } else if (cmd == 0) {
                    s->wpcr &= ~groups;
                }
            } else if (s->wpcr & 0x3FU) {
                /* Silicon Truth: Invalid WPKEY generates violation in WPSR when WP is enabled */
                s->wpsr = (1U << 7) | (PWM_WPCR << 16);
                qemu_log_mask(LOG_GUEST_ERROR,
                              "sam_pwm: invalid WPKEY in WPCR write: 0x%08x\n", val32);
            }
            break;
        default:
            break;
        }
    } else {
        int ch = (offset - PWM_CH_BASE) / PWM_CH_SIZE;
        hwaddr ch_offset = (offset - PWM_CH_BASE) % PWM_CH_SIZE;

        if (ch >= 0 && ch < 4) {
            switch (ch_offset) {
            case CH_CMR:
                if (s->wpcr & (1U << 2)) {
                    s->wpsr = (1U << 7) | ((uint32_t)offset << 16);
                    return;
                }
                s->channels[ch].cmr = val32 & 0x000F3F0FU;
                break;
            case CH_CDTY:
                if (s->wpcr & (1U << 3)) {
                    s->wpsr = (1U << 7) | ((uint32_t)offset << 16);
                    return;
                }
                s->channels[ch].cdty = val32 & 0x0000FFFFU;
                if (s->sr & (1U << ch)) {
                    sam_pwm_log_channel(s, ch);
                }
                break;
            case CH_CDTYUPD:
                if (s->wpcr & (1U << 3)) {
                    s->wpsr = (1U << 7) | ((uint32_t)offset << 16);
                    return;
                }
                s->channels[ch].cdty = val32 & 0x0000FFFFU;
                if (s->sr & (1U << ch)) {
                    sam_pwm_log_channel(s, ch);
                }
                break;
            case CH_CPRD:
                if (s->wpcr & (1U << 3)) {
                    s->wpsr = (1U << 7) | ((uint32_t)offset << 16);
                    return;
                }
                s->channels[ch].cprd = val32 & 0x0000FFFFU;
                if (s->sr & (1U << ch)) {
                    sam_pwm_log_channel(s, ch);
                }
                break;
            case CH_CPRDUPD:
                if (s->wpcr & (1U << 3)) {
                    s->wpsr = (1U << 7) | ((uint32_t)offset << 16);
                    return;
                }
                s->channels[ch].cprd = val32 & 0x0000FFFFU;
                if (s->sr & (1U << ch)) {
                    sam_pwm_log_channel(s, ch);
                }
                break;
            case CH_DT:
            case CH_DTUPD:
                if (s->wpcr & (1U << 4)) {
                    s->wpsr = (1U << 7) | ((uint32_t)offset << 16);
                    return;
                }
                s->channels[ch].dt = val32 & 0x0FFF0FFFU;
                break;
            default:
                break;
            }
        }
    }
}

static const MemoryRegionOps sam_pwm_ops = {
    .read = sam_pwm_read,
    .write = sam_pwm_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
};

static void sam_pwm_reset(DeviceState *dev)
{
    SamPwmState *s = SAM_PWM(dev);
    s->clk = 0;
    s->sr = 0;
    s->imr1 = 0;
    s->isr1 = 0;
    s->imr2 = 0;
    s->isr2 = 0;
    s->wpcr = 0;
    s->wpsr = 0;
    s->scm = 0;
    s->scuc = 0;
    s->scup = 0;
    s->os = 0;
    s->oov = 0;
    s->fmr = 0;
    s->fsr = 0;
    s->fpv1 = 0;
    s->fpe = 0;
    s->elmr[0] = 0;
    s->elmr[1] = 0;
    s->fpv2 = 0;
    memset(s->cmpv, 0, sizeof(s->cmpv));
    memset(s->cmpm, 0, sizeof(s->cmpm));
    memset(s->channels, 0, sizeof(s->channels));
    qemu_set_irq(s->irq, 0);
}

static void sam_pwm_init(Object *obj)
{
    SamPwmState *s = SAM_PWM(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &sam_pwm_ops, s, TYPE_SAM_PWM, 0x480);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);
}

static void sam_pwm_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, sam_pwm_reset);
}

static const TypeInfo sam_pwm_info = {
    .name          = TYPE_SAM_PWM,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamPwmState),
    .instance_init = sam_pwm_init,
    .class_init    = sam_pwm_class_init,
};

static void sam_pwm_register_types(void)
{
    type_register_static(&sam_pwm_info);
}

type_init(sam_pwm_register_types)
