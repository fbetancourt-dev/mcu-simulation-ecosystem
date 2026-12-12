/*
 * STMicroelectronics STR71x SoC Model Implementation (RM0002 / STR710RZ)
 *
 * Copyright (c) 2026 Francisco Betancourt
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Silicon Limitations & Errata Notes (STR71xF Datasheet Rev 12 / RM0002):
 * - No standalone Errata Sheet: STMicroelectronics documented STR71x silicon
 *   limitations directly inside RM0002 revisions, the STR71xF Datasheet, and
 *   Application Notes (AN1782 for I2C, AN2100 for power management, and the
 *   STR7 Flash Programming Reference Manual).
 * - HDLC Peripheral: Deprecated/removed from later RM0002 revisions ("Refer to
 *   separate HDLC reference manual") due to silicon implementation issues
 *   (e.g. inverted REN/TEN readback bits and FM0/Manchester limitations).
 * - I2C/BSPI/HDLC Pin Multiplexing (Datasheet Sec. 3.1): I2C0 shares pins
 *   with HDLC (P1.13/P1.14) and I2C1 is multiplexed with BSPI; physical silicon
 *   supports at most 2x SPI + 1x I2C or 1x SPI + 2x I2C simultaneously.
 * - JTAG / Debug Recovery: If firmware repurposes JTAG pins, debugger
 *   recovery requires selecting an alternate BOOT mode or holding RESET.
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "system/address-spaces.h"
#include "system/system.h"
#include "system/runstate.h"
#include "hw/core/cpu.h"
#include "hw/arm/str71x_soc.h"
#include "hw/core/qdev-properties-system.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* ========================================================================== */
/* Silicon Mapping Tables (RM0002 / NuttX str71x_map.h & str71x_apb.h)        */
/* ========================================================================== */

static const uint32_t str71x_uart_ck_bits[STR71X_NUM_UART] = {
    STR71X_APB1_CK_UART0, STR71X_APB1_CK_UART1,
    STR71X_APB1_CK_UART2, STR71X_APB1_CK_UART3
};

static const int str71x_uart_irqs[STR71X_NUM_UART] = {
    STR71X_IRQ_UART0, STR71X_IRQ_UART1,
    STR71X_IRQ_UART2, STR71X_IRQ_UART3
};

static const uint32_t str71x_i2c_ck_bits[STR71X_NUM_I2C] = {
    STR71X_APB1_CK_I2C0, STR71X_APB1_CK_I2C1
};

static const int str71x_i2c_irqs[STR71X_NUM_I2C] = {
    STR71X_IRQ_I2C0, STR71X_IRQ_I2C1
};

static const uint32_t str71x_bspi_ck_bits[STR71X_NUM_BSPI] = {
    STR71X_APB1_CK_BSPI0, STR71X_APB1_CK_BSPI1
};

static const int str71x_bspi_irqs[STR71X_NUM_BSPI] = {
    STR71X_IRQ_BSPI0, STR71X_IRQ_BSPI1
};

static const uint32_t str71x_ioport_ck_bits[STR71X_NUM_IOPORT] = {
    STR71X_APB2_CK_IOPORT0, STR71X_APB2_CK_IOPORT1, STR71X_APB2_CK_IOPORT2
};

static const uint32_t str71x_tim_ck_bits[STR71X_NUM_TIM] = {
    STR71X_APB2_CK_TIM0, STR71X_APB2_CK_TIM1,
    STR71X_APB2_CK_TIM2, STR71X_APB2_CK_TIM3
};

static const int str71x_tim_irqs[STR71X_NUM_TIM] = {
    STR71X_IRQ_T0TIMI, STR71X_IRQ_T1TIMI,
    STR71X_IRQ_T2TIMI, STR71X_IRQ_T3TIMI
};

/* Forward declarations */
static void str71x_rtc_check_alarm(STR71xSoCState *s);
static uint32_t str71x_rtc_get_cnt(STR71xSoCState *s);
static void str71x_tim_reschedule(STR71xTIMState *t);
static uint16_t str71x_tim_get_cntr(STR71xTIMState *t);
static void str71x_adc_update_irq(STR71xSoCState *s);
static void str71x_adc_reschedule(STR71xSoCState *s);
static void str71x_update_irq(STR71xSoCState *s);

/* Helper for 8-bit / 16-bit / 32-bit partial MMIO reads on 16-bit registers */
static inline uint64_t str71x_reg16_read(uint16_t reg, hwaddr off, unsigned size)
{
    if (off & 2U) {
        return 0;
    }
    if (size == 1 && (off & 1U)) {
        return (reg >> 8) & 0xFFU;
    }
    if (size == 1) {
        return reg & 0xFFU;
    }
    return reg;
}

/* Helper for 8-bit / 16-bit / 32-bit partial MMIO writes on 16-bit registers */
static inline uint16_t str71x_reg16_merge(uint16_t cur, uint64_t val, hwaddr off, unsigned size)
{
    if (off & 2U) {
        return cur;
    }
    if (size == 1) {
        if (off & 1U) {
            return (cur & 0x00FFU) | (((uint16_t)val & 0xFFU) << 8);
        }
        return (cur & 0xFF00U) | ((uint16_t)val & 0xFFU);
    }
    return (uint16_t)val;
}

static inline uint64_t str71x_reg32_read(uint32_t reg, hwaddr off, unsigned size)
{
    uint32_t shift = (off & 3U) * 8U;
    uint32_t mask = (size == 1) ? 0xFFU : (size == 2) ? 0xFFFFU : 0xFFFFFFFFU;
    return (reg >> shift) & mask;
}

static inline uint32_t str71x_reg32_merge(uint32_t cur, uint64_t val, hwaddr off, unsigned size)
{
    if (size >= 4 && (off & 3U) == 0) {
        return (uint32_t)val;
    }
    uint32_t shift = (off & 3U) * 8U;
    uint32_t mask = (size == 1) ? 0xFFU : 0xFFFFU;
    uint32_t shifted_mask = mask << shift;
    return (cur & ~shifted_mask) | (((uint32_t)val & mask) << shift);
}

/* ========================================================================== */
/* EIC Arbitration (Single Source of Truth for IRQ & IVR)                     */
/* ========================================================================== */

static void str71x_eic_best_irq(STR71xSoCState *s, int *out_ch, uint8_t *out_prio)
{
    uint32_t active_irqs = s->eic_ipr & s->eic_ier;
    int best_ch = -1;
    uint8_t best_prio = 0;

    for (int ch = 0; ch < STR71X_NUM_EIC_IRQS; ch++) {
        if (active_irqs & (1U << ch)) {
            uint8_t prio = s->eic_sir[ch] & 0x0F;
            if (prio > best_prio || (prio == best_prio && ch > best_ch)) {
                best_prio = prio;
                best_ch = ch;
            }
        }
    }
    *out_ch = best_ch;
    *out_prio = best_prio;
}

static void str71x_update_irq(STR71xSoCState *s)
{
    /* FIQ output: EIC_ICR.FIQ_EN (bit 1) & EIC_FIR pending/enable (bits [1:0] / [3:2]) */
    bool fiq_active = (s->eic_icr & 0x0002) && ((s->eic_fir & 0x0003) & ((s->eic_fir >> 2) & 0x0003));
    if (s->fiq) {
        qemu_set_irq(s->fiq, fiq_active ? 1 : 0);
    }

    if (!(s->eic_icr & 0x0001)) { /* Master EIC IRQ enable */
        qemu_set_irq(s->irq, 0);
        return;
    }

    int best_ch = -1;
    uint8_t best_prio = 0;
    str71x_eic_best_irq(s, &best_ch, &best_prio);

    uint8_t cur_prio = s->eic_cipr & 0x0F;
    if (best_ch >= 0 && best_prio > cur_prio) {
        s->eic_nirq_asserted = true;
        qemu_set_irq(s->irq, 1);
    } else {
        s->eic_nirq_asserted = false;
        qemu_set_irq(s->irq, 0);
    }
}

static void str71x_eic_raise(STR71xSoCState *s, int ch)
{
    if (ch == STR71X_IRQ_T0TIMI && (s->eic_fir & 0x0001U)) {
        /* FIQ0 is wired to TIM0 global interrupt when FIE0=1 */
        s->eic_fir |= 0x0004U;
        s->ivr_read_since_pending = false;
        str71x_update_irq(s);
        return;
    }
    if (ch == STR71X_IRQ_WDG && (s->eic_fir & 0x0002U)) {
        /* FIQ1 is wired to WDG interrupt when FIE1=1 */
        s->eic_fir |= 0x0008U;
        s->ivr_read_since_pending = false;
        str71x_update_irq(s);
        return;
    }
    if (ch >= 0 && ch < STR71X_NUM_EIC_IRQS) {
        s->eic_ipr |= (1U << ch);
        s->ivr_read_since_pending = false;
        str71x_update_irq(s);
    }
}

/* ========================================================================== */
/* Peripheral Reset Helpers                                                   */
/* ========================================================================== */

static void str71x_uart_reset(STR71xUARTState *u)
{
    u->br = 0x0024;
    u->cr = 0x0000; /* RM0002 §11.4.4 reset value */
    u->ier = 0;
    u->sr = 0x0006; /* TxEmpty (bit 1) | TxHalfEmpty (bit 2) */
    u->rx_timeout_expired = false;
    u->gtr = 0;
    u->tor = 0;
    u->rx_head = 0;
    u->rx_tail = 0;
    u->rx_count = 0;
    u->tx_head = 0;
    u->tx_tail = 0;
    u->tx_count = 0;
    memset(u->rx_buf, 0, sizeof(u->rx_buf));
    memset(u->tx_buf, 0, sizeof(u->tx_buf));
    if (u->tx_timer) {
        timer_del(u->tx_timer);
    }
    if (u->rx_timeout_timer) {
        timer_del(u->rx_timeout_timer);
    }
}

static void str71x_i2c_reset(STR71xI2CState *i2c, int idx)
{
    i2c->cr = 0;
    i2c->sr1 = 0;
    i2c->sr2 = 0;
    i2c->ccr = 0;
    i2c->dr = (idx == 0) ? 0xC7 : 0xA5; /* Virtual sensor / EEPROM ID */
    i2c->oar1 = 0;
    i2c->oar2 = 0;
    i2c->eccr = 0;
    i2c->sr1_read_latched = false;
    i2c->sr2_read_latched = false;
}

static void str71x_bspi_reset(STR71xBSPIState *b)
{
    b->csr1 = 0;
    b->csr2 = 0x0040;
    b->clk = 0x0006;
    b->rx_count = 0;
    b->rx_head = 0;
    b->rx_tail = 0;
    b->tx_count = 0;
    b->jedec_idx = 0;
    b->csr2_read_latched = false;
    memset(b->rx_fifo, 0, sizeof(b->rx_fifo));
    memset(b->tx_fifo, 0, sizeof(b->tx_fifo));
    b->sd_spi.active = false;
    b->sd_spi.receiving_data = false;
    b->sd_spi.cmd_idx = 0;
    b->sd_spi.resp_idx = 0;
    b->sd_spi.resp_len = 0;
}

static void str71x_tim_reset(STR71xTIMState *t)
{
    t->icar = 0;
    t->icbr = 0;
    t->cr1 = 0;
    t->cr2 = 0;
    t->sr = 0;
    t->ocar = 0;
    t->ocbr = 0;
    t->epoch_val = 0;
    t->epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    if (t->timer) {
        timer_del(t->timer);
    }
}

static void str71x_ioport_reset(STR71xIOPortState *p, int idx)
{
    p->pc0 = 0xFFFF;
    p->pc1 = 0xFFFF;
    p->pc2 = 0;
    if (idx == 0) {
        p->pd = (1U << 12) | (1U << 13); /* SW0 & SW1 released on P0 */
    } else if (idx == 2) {
        /* P2.0 / CS0 forced push-pull output 1 at reset (PC0=1, PC1=0, PC2=1, PD.0=1) */
        p->pc0 = 0xFFFFU;
        p->pc1 = 0xFFFEU;
        p->pc2 = 0x0001U;
        p->pd = 0x0001U;
    } else {
        p->pd = 0;
    }
}

static void str71x_hdlc_reset(STR71xHDLCState *h)
{
    memset(h, 0, sizeof(*h));
}

static void str71x_can_reset(STR71xSoCState *s)
{
    s->can_cr = 0x0001;
    s->can_sr = 0x0000;
    s->can_err = 0x0000;
    s->can_btr = 0x2301;
    s->can_idr = 0x0000;
    s->can_testr = 0x0000;
    s->can_brpe = 0x0000;
    memset(s->can_if, 0, sizeof(s->can_if));
    memset(s->can_msg_ram, 0, sizeof(s->can_msg_ram));
    s->eic_ipr &= ~(1U << STR71X_IRQ_CAN);
    str71x_update_irq(s);
}

static void str71x_usb_reset(STR71xSoCState *s)
{
    s->usb_cntr = 0x0003;
    s->usb_istr = 0x0000;
    s->usb_fnr = 0x0000;
    s->usb_daddr = 0x0000;
    s->usb_btable = 0x0000;
    memset(s->usb_epr, 0, sizeof(s->usb_epr));
    memset(s->usb_packet_ram, 0, sizeof(s->usb_packet_ram));
    s->eic_ipr &= ~((1U << STR71X_IRQ_USBLP) | (1U << STR71X_IRQ_USBHP));
    str71x_update_irq(s);
}

static void str71x_xti_reset(STR71xSoCState *s)
{
    s->xti_sr = 0;
    s->xti_ctrl = 0;
    s->xti_stop_seq = 0;
    s->xti_mr = 0;
    s->xti_tr = 0;
    s->xti_pr = 0;
    s->xti_pin_state = 0;
    s->eic_ipr &= ~(1U << STR71X_IRQ_XTI);
    str71x_update_irq(s);
}

static void str71x_adc_reset(STR71xSoCState *s)
{
    s->adc_csr = 0x0000;
    s->adc_cpr = 0x0005;
    s->adc_data0 = 0x0000;
    s->adc_data1 = 0x0000;
    s->adc_data2 = 0x0000;
    s->adc_data3 = 0x0000;
    s->adc_rr_ch = 0;
    if (s->adc_timer) {
        timer_del(s->adc_timer);
    }
    s->eic_ipr &= ~(1U << STR71X_IRQ_ADC);
    str71x_update_irq(s);
}

static void str71x_rtc_reset(STR71xSoCState *s)
{
    s->rtc_crh = 0x0000;
    s->rtc_crl = 0x0028;
    s->rtc_prlh = 0x0000;
    s->rtc_prll = 0x7FFF;
    s->rtc_divh = 0x0000;
    s->rtc_divl = 0x8000;
    s->rtc_cnth = 0x0000;
    s->rtc_cntl = 0x0000;
    s->rtc_alrh = 0xFFFF;
    s->rtc_alrl = 0xFFFF;
    s->rtc_epoch_cnt = 0;
    s->rtc_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    if (s->rtc_timer) {
        timer_del(s->rtc_timer);
    }
    s->eic_ipr &= ~(1U << STR71X_IRQ_RTC);
    str71x_update_irq(s);
}

static void str71x_eic_reset(STR71xSoCState *s)
{
    s->eic_icr = 0;
    s->eic_cicr = 0;
    s->eic_cipr = 0;
    s->eic_ivr = 0;
    s->eic_fir = 0;
    s->eic_ier = 0;
    s->eic_ipr = 0;
    memset(s->eic_sir, 0, sizeof(s->eic_sir));
    memset(s->eic_prio_stack, 0, sizeof(s->eic_prio_stack));
    memset(s->eic_cicr_stack, 0, sizeof(s->eic_cicr_stack));
    s->eic_sp = 0;
    s->eic_nirq_asserted = false;
    s->ivr_read_since_pending = false;
    str71x_update_irq(s);
}

static void str71x_xti_set_line(STR71xSoCState *s, int line, bool level)
{
    if (line < 0 || line >= 16) {
        return;
    }
    uint16_t bit = (uint16_t)(1U << line);
    bool prev = (s->xti_pin_state & bit) != 0;
    if (level) {
        s->xti_pin_state |= bit;
    } else {
        s->xti_pin_state &= ~bit;
    }
    bool rising_cfg = (s->xti_tr & bit) != 0;
    bool edge = (!prev && level && rising_cfg) || (prev && !level && !rising_cfg);
    if (edge) {
        s->xti_pr |= bit;
        if ((s->xti_pr & s->xti_mr) && (s->xti_ctrl & 0x02U)) {
            s->xti_sr |= 0x01U;
            str71x_eic_raise(s, STR71X_IRQ_XTI);
        }
    }
}

/* ========================================================================== */
/* PRCCU Clock Tree & Operations (0xA0000000)                                 */
/* ========================================================================== */

static uint64_t str71x_get_rclk_hz(STR71xSoCState *s)
{
    uint64_t clk2 = (s->rccu_cfr & (1U << 15)) ? 4000000ULL : 8000000ULL; /* DIV2: bit 15 */
    if (!(s->rccu_cfr & (1U << 3))) { /* CK2_16: bit 3 == 0 -> CLK2 / 16 */
        clk2 /= 16ULL;
    }
    if ((s->rccu_cfr & 0x0003U) == 0x0003U) { /* CSU_CKSEL=1 && LOCK=1 */
        static const uint32_t mx_table[4] = { 20, 12, 24, 16 };
        uint32_t mx = mx_table[(s->rccu_pll1cr >> 4) & 0x3U];
        uint32_t dx = (s->rccu_pll1cr & 0x7U) + 1U;
        if (dx < 8U) {
            return (clk2 * mx) / dx;
        }
    }
    return clk2;
}

static uint64_t str71x_get_pclk2_hz(STR71xSoCState *s)
{
    uint32_t div = 1U << ((s->pcu_pdivr >> 8) & 0x3U);
    uint64_t hz = str71x_get_rclk_hz(s) / div;
    return (hz > 0) ? hz : 250000ULL;
}

static uint64_t str71x_pclk2_step_ns(STR71xSoCState *s)
{
    uint64_t ns = 1000000000ULL / str71x_get_pclk2_hz(s);
    return (ns >= 10ULL) ? ns : 10ULL;
}

static uint64_t str71x_wdg_step_ns(STR71xSoCState *s)
{
    uint64_t base_ns = (s->wdg_cr & 0x0004U) ? 30518ULL : str71x_pclk2_step_ns(s);
    return base_ns * ((s->wdg_pr & 0x00FFU) + 1ULL);
}

static uint16_t str71x_wdg_get_cnt(STR71xSoCState *s)
{
    if (s->wdg_cr & 0x0003U) {
        int64_t now_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        int64_t elapsed_ns = now_ns - s->wdg_epoch_ns;
        uint64_t step_ns = str71x_wdg_step_ns(s);
        uint64_t dec = (elapsed_ns > 0) ? ((uint64_t)elapsed_ns / step_ns) : 0;
        return (dec >= s->wdg_epoch_cnt) ? 0 : (uint16_t)(s->wdg_epoch_cnt - dec);
    }
    return s->wdg_cnt;
}

static void str71x_snapshot_timers_before_reclock(STR71xSoCState *s)
{
    int64_t now_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    for (int i = 0; i < STR71X_NUM_TIM; i++) {
        if ((s->tim[i].cr1 & 0x8000U) && !(s->apb2_ckdis & str71x_tim_ck_bits[i])) {
            s->tim[i].epoch_val = str71x_tim_get_cntr(&s->tim[i]);
            s->tim[i].epoch_ns = now_ns;
        }
    }
    if (s->wdg_cr & 0x0003U) {
        s->wdg_cnt = str71x_wdg_get_cnt(s);
        s->wdg_epoch_cnt = s->wdg_cnt;
        s->wdg_epoch_ns = now_ns;
    }
}

static void str71x_reclock_timers(STR71xSoCState *s)
{
    for (int i = 0; i < STR71X_NUM_TIM; i++) {
        if ((s->tim[i].cr1 & 0x8000U) && !(s->apb2_ckdis & str71x_tim_ck_bits[i])) {
            str71x_tim_reschedule(&s->tim[i]);
        }
    }
    if ((s->wdg_cr & 0x0003U) && s->wdg_timer) {
        uint64_t step_ns = str71x_wdg_step_ns(s);
        uint16_t ticks = (s->wdg_epoch_cnt > 0) ? s->wdg_epoch_cnt : 1;
        timer_mod_ns(s->wdg_timer, s->wdg_epoch_ns + (int64_t)(ticks * step_ns));
    }
}

static void str71x_emi_update_banks(STR71xSoCState *s)
{
    memory_region_set_enabled(&s->emi_boot_mem, (s->emi_bcon[0] & 0x8000U) != 0);
}

static void str71x_pcu_wren_tick(void *opaque)
{
    STR71xSoCState *s = STR71X_SOC(opaque);
    s->pcu_pwrcr &= ~0x8000U;
}

static void str71x_pll2_lock_tick(void *opaque)
{
    STR71xSoCState *s = STR71X_SOC(opaque);
    if ((s->pcu_pll2cr & (1U << 7)) && ((s->pcu_pll2cr & 0x000FU) != 0x0007U)) {
        s->pcu_pll2cr |= (1U << 15);
    }
}

static uint64_t str71x_prccu_read(void *opaque, hwaddr offset, unsigned size)
{
    STR71xSoCState *s = opaque;
    hwaddr reg = offset & ~3U;
    uint32_t val = 0;
    switch (reg) {
    case 0x00: val = s->rccu_ccr; break;
    case 0x08: val = s->rccu_cfr; break;
    case 0x18: val = s->rccu_pll1cr; break;
    case 0x1C: val = s->rccu_per; break;
    case 0x20: val = s->rccu_smr; break;
    case 0x40: val = s->pcu_mdivr; break;
    case 0x44: val = s->pcu_pdivr; break;
    case 0x48: val = s->pcu_rstr; break;
    case 0x4C: val = s->pcu_pll2cr; break;
    case 0x50: val = s->bootcr; break;
    case 0x54: val = s->pcu_pwrcr; break;
    default:   return 0;
    }
    return str71x_reg32_read(val, offset, size);
}

static void str71x_apply_bootcr(STR71xSoCState *s)
{
    uint32_t boot_mode = s->bootcr & 0x3U;
    bool sram_boot = (boot_mode == 0x2U);
    bool emi_boot = (boot_mode == 0x3U) || (!s->has_internal_flash && boot_mode == 0x0U);
    bool flash_boot = s->has_internal_flash && !sram_boot && !emi_boot;

    memory_region_transaction_begin();
    if (s->has_internal_flash) {
        memory_region_set_enabled(&s->flash_alias, flash_boot);
    }
    memory_region_set_enabled(&s->sram_alias, sram_boot);
    memory_region_set_enabled(&s->emi_boot_alias, emi_boot);
    memory_region_transaction_commit();
}

static void str71x_prccu_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    STR71xSoCState *s = opaque;
    hwaddr reg = offset & ~3U;
    uint32_t cur = (uint32_t)str71x_prccu_read(opaque, reg, 4);
    uint32_t val = str71x_reg32_merge(cur, value, offset, size);

    switch (reg) {
    case 0x00: /* RCCU_CCR */
        s->rccu_ccr = val;
        break;
    case 0x08: /* RCCU_CFR */
        str71x_snapshot_timers_before_reclock(s);
        if (!(val & (1U << 3))) {
            val &= ~(1U << 0); /* CK2_16 = 0 selects CK/16 bypass (no PLL) */
        }
        if ((val & (1U << 0)) && (!(s->rccu_cfr & (1U << 1)) || ((s->rccu_pll1cr & 7) == 7))) {
            val &= ~(1U << 0); /* Keep CSU_CKSEL = 0 until LOCK=1 */
        }
        {
            /* Bits [14:11] are W1C interrupt flags; bit 1 (LOCK) is RO */
            uint32_t w1c_mask = 0x00007800U;
            uint32_t w1c_bits = (s->rccu_cfr & w1c_mask) & ~(val & w1c_mask);
            s->rccu_cfr = (s->rccu_cfr & 0x00000002U) | w1c_bits |
                          (val & ~(0x00000002U | w1c_mask));
        }
        str71x_reclock_timers(s);
        break;
    case 0x18: /* RCCU_PLL1CR */
        str71x_snapshot_timers_before_reclock(s);
        s->rccu_pll1cr = val;
        if ((val & 7) != 7) {
            s->rccu_cfr |= (1U << 1); /* CFR.LOCK = 1 */
        } else {
            s->rccu_cfr &= ~(1U << 1);
            s->rccu_cfr &= ~(1U << 0);
        }
        str71x_reclock_timers(s);
        break;
    case 0x1C: /* RCCU_PER */
        s->rccu_per = val;
        break;
    case 0x20: /* RCCU_SMR: WFI / Low-power control */
        {
            uint32_t next_smr = val & 0x0003U;
            if (next_smr & 0x0002U) {
                /* STR710 erratum: block HALT if IRQ or FIQ is pending and EIC_IVR is unread */
                bool irq_pending = (s->eic_ipr & s->eic_ier) != 0;
                bool fiq_pending = ((s->eic_fir & 0x0003U) & ((s->eic_fir >> 2) & 0x0003U)) != 0;
                if ((irq_pending || fiq_pending) && !s->ivr_read_since_pending) {
                    qemu_log_mask(LOG_GUEST_ERROR,
                                  "STR710 RCCU_SMR: HALT blocked while IRQ/FIQ pending and EIC_IVR unread\n");
                    next_smr &= ~0x0002U;
                }
            }
            s->rccu_smr = next_smr;
        }
        break;
    case 0x40: /* PCU_MDIVR: only bits [1:0] FACT are writable */
        str71x_snapshot_timers_before_reclock(s);
        s->pcu_mdivr = val & 0x0003U;
        str71x_reclock_timers(s);
        break;
    case 0x44: /* PCU_PDIVR: APB1 [1:0], APB2 [9:8] */
        str71x_snapshot_timers_before_reclock(s);
        s->pcu_pdivr = val & 0x0303U;
        str71x_reclock_timers(s);
        break;
    case 0x48: /* PCU_RSTR: EMIRST bit 2 */
        s->pcu_rstr = val & 0x0004U;
        if (s->pcu_rstr & 0x0004U) {
            s->emi_bcon[0] = 0x803D;
            s->emi_bcon[1] = 0x003D;
            s->emi_bcon[2] = 0x003E;
            s->emi_bcon[3] = 0x003C;
            str71x_emi_update_banks(s);
        }
        break;
    case 0x4C: /* PCU_PLL2CR: [3:0] DX, [5:4] MX, [6] FRQRNG, [7] PLLEN, [8] USBEN, [10:9] IRQ, [15] LOCK (RO) */
        {
            uint32_t prev_lock = s->pcu_pll2cr & (1U << 15);
            s->pcu_pll2cr = (val & 0x07FFU);
            if ((s->pcu_pll2cr & (1U << 7)) && ((s->pcu_pll2cr & 0x000FU) != 0x0007U)) {
                if (prev_lock) {
                    s->pcu_pll2cr |= (1U << 15);
                } else if (s->pll2_lock_timer) {
                    int64_t now_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                    timer_mod_ns(s->pll2_lock_timer, now_ns + 10000LL); /* 10 us lock time */
                }
            } else {
                if (s->pll2_lock_timer) {
                    timer_del(s->pll2_lock_timer);
                }
            }
        }
        break;
    case 0x50: /* PCU_BOOTCR (RM0002 §2.6.10): [15:10] reserved RAZ/WI, bit 9 PKG64 RO,
                * bit 8 reserved RO fixed 1, bits 7:6 HDLC/CAN RO, bits 5:0 R/W */
        {
            uint32_t old = s->bootcr;
            uint32_t next = (old & 0x02C0U) | 0x0100U | (val & 0x003FU);
            bool adc_was = (old & 0x0020U) != 0;
            bool adc_now = (next & 0x0020U) != 0;
            s->bootcr = next;
            str71x_apply_bootcr(s);
            str71x_adc_update_irq(s);
            /* Only an ADC_EN (bit 5) transition may start/stop the converter; unrelated
             * BOOTCR writes (e.g. NC-107 remap) must not postpone conversions. */
            if (adc_was != adc_now) {
                str71x_adc_reschedule(s);
            }
        }
        break;
    case 0x54: /* PCU_PWRCR: bit 15 WREN, bit 6 PWRDWN (Standby) */
        {
            bool was_wren = (s->pcu_pwrcr & (1U << 15)) != 0;
            if (!was_wren) {
                /* WREN=0: every bit except WREN itself is write-protected. */
                if (val & (1U << 15)) {
                    s->pcu_pwrcr |= 0x8000U;
                    if (s->pcu_wren_timer) {
                        uint64_t rclk_hz = str71x_get_rclk_hz(s);
                        uint64_t win_ns = (64ULL * 1000000000ULL) / (rclk_hz ? rclk_hz : 1ULL);
                        /* QEMU_CLOCK_VIRTUAL advances with host time across MMIO slow
                         * paths (~100 us per access on this host), so a literal
                         * 64-MCLK window (8 us at MCLK=8 MHz) expires between two
                         * consecutive STR instructions. Keep the set-only/auto-clear
                         * semantics with a floor that software can actually meet. */
                        if (win_ns < 500000ULL) {
                            win_ns = 500000ULL; /* 500 us */
                        }
                        timer_mod_ns(s->pcu_wren_timer,
                                     qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + (int64_t)win_ns);
                    }
                }
                break;
            }
            /* WREN=1: bits 14:10 are read-only, 9:3 are writable, and WREN itself is
             * set-only: software cannot clear it (hardware does after 64 MCLK cycles). */
            s->pcu_pwrcr = (s->pcu_pwrcr & 0x7C00U) | (val & 0x03F8U) | 0x8000U;
            if (val & (1U << 6)) {
                uint32_t prl = (((uint32_t)s->rtc_prlh & 0x0FU) << 16) | s->rtc_prll;
                uint32_t alr = ((uint32_t)s->rtc_alrh << 16) | s->rtc_alrl;
                bool alarm_armed = (alr != 0xFFFFFFFFU) && (prl != 0U);
                if (alarm_armed && !s->standby_pending) {
                    /* RM0002 §2.5.5: PWRDWN powers down the V18 domain. The RTC alarm
                     * in the backup domain is the only deterministic wake source in
                     * this platform, so halt the core and let the RTC timer deliver
                     * the wake (immediately if the alarm is already due). */
                    s->standby_pending = true;
                    if (first_cpu) {
                        first_cpu->halted = 1;
                    }
                    str71x_rtc_check_alarm(s);
                } else if (!alarm_armed) {
                    qemu_log_mask(LOG_UNIMP,
                                  "STR710 PCU: STANDBY without an armed RTC alarm "
                                  "(no deterministic wake source); core keeps running\n");
                }
            }
        }
        break;
    default:
        break;
    }
}

static const MemoryRegionOps str71x_prccu_ops = {
    .read = str71x_prccu_read,
    .write = str71x_prccu_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

/* ========================================================================== */
/* Bosch C_CAN Internal Message RAM Transaction Execution                     */
/* ========================================================================== */

static void str71x_ccan_update_irq(STR71xSoCState *s)
{
    uint16_t idr = 0;
    for (int i = 0; i < 32; i++) {
        if (s->can_msg_ram[i].mcr & 0x2000) { /* IntPnd */
            idr = (uint16_t)(i + 1);
            break;
        }
    }
    s->can_idr = idr;
    if (idr != 0 && (s->can_cr & 0x0002)) { /* CAN_CR.IE */
        str71x_eic_raise(s, STR71X_IRQ_CAN);
    } else {
        s->eic_ipr &= ~(1U << STR71X_IRQ_CAN);
        str71x_update_irq(s);
    }
}

static void str71x_ccan_execute_if(STR71xSoCState *s, int if_idx)
{
    CCanIF *cif = &s->can_if[if_idx];
    uint8_t msg_num = cif->crr & 0x3F;
    if (msg_num == 0) {
        msg_num = 32;
    } else if (msg_num > 32) {
        msg_num -= 32; /* 33..63 -> 1..31 */
    }
    int obj_idx = msg_num - 1;
    CCanMsgObj *obj = &s->can_msg_ram[obj_idx];
    uint16_t cmr = cif->cmr;
    bool is_write = (cmr & 0x0080) != 0;

    if (is_write) {
        if (cmr & 0x0040) {
            obj->mask = ((uint32_t)cif->msk2 << 16) | cif->msk1; /* [31]=MXtd, [30]=MDir, [28:0]=Msk */
        }
        if (cmr & 0x0020) {
            obj->xtd = (cif->arb2 & 0x4000) != 0;
            obj->dir = (cif->arb2 & 0x2000) != 0;
            obj->valid = (cif->arb2 & 0x8000) != 0;
            if (obj->xtd) {
                obj->id = ((uint32_t)(cif->arb2 & 0x1FFF) << 16) | cif->arb1;
            } else {
                obj->id = (cif->arb2 >> 2) & 0x07FF;
            }
        }
        if (cmr & 0x0010) {
            obj->mcr = cif->mcr;
        }
        if (cmr & 0x0002) { /* DataA (RM0002 bit 1) */
            obj->data[0] = cif->da1 & 0xFF;
            obj->data[1] = (cif->da1 >> 8) & 0xFF;
            obj->data[2] = cif->da2 & 0xFF;
            obj->data[3] = (cif->da2 >> 8) & 0xFF;
        }
        if (cmr & 0x0001) { /* DataB (RM0002 bit 0) */
            obj->data[4] = cif->db1 & 0xFF;
            obj->data[5] = (cif->db1 >> 8) & 0xFF;
            obj->data[6] = cif->db2 & 0xFF;
            obj->data[7] = (cif->db2 >> 8) & 0xFF;
        }
        if (!(s->can_cr & 0x0001U) && (cmr & 0x0004) && obj->valid && obj->dir) { /* TxRqst (RM0002 bit 2) blocked while CR.Init=1 */
            obj->mcr |= 0x0100;
            s->can_sr |= 0x0008; /* TxOk */
            if ((s->can_cr & 0x0080) && (s->can_testr & 0x0010)) {
                for (int i = 0; i < 32; i++) {
                    CCanMsgObj *rx_obj = &s->can_msg_ram[i];
                    if (rx_obj->valid && !rx_obj->dir) {
                        bool use_mask = (rx_obj->mcr & 0x1000) != 0; /* UMask */
                        bool m_xtd = (rx_obj->mask & 0x80000000U) != 0;
                        bool id_match = true;
                        uint32_t tx_arb = obj->xtd ? (obj->id & 0x1FFFFFFFU) : ((obj->id & 0x7FFU) << 18);
                        uint32_t rx_arb = rx_obj->xtd ? (rx_obj->id & 0x1FFFFFFFU) : ((rx_obj->id & 0x7FFU) << 18);
                        if (use_mask) {
                            if (m_xtd && (obj->xtd != rx_obj->xtd)) {
                                id_match = false;
                            } else {
                                uint32_t eff_mask = rx_obj->mask & 0x1FFFFFFFU;
                                if (!obj->xtd && !rx_obj->xtd) {
                                    eff_mask &= 0x1FFC0000U;
                                }
                                id_match = ((tx_arb ^ rx_arb) & eff_mask) == 0;
                            }
                        } else {
                            if (obj->xtd != rx_obj->xtd) {
                                id_match = false;
                            } else {
                                uint32_t id_mask = obj->xtd ? 0x1FFFFFFFU : 0x1FFC0000U;
                                id_match = ((tx_arb ^ rx_arb) & id_mask) == 0;
                            }
                        }
                        if (id_match) {
                            bool occupied = (rx_obj->mcr & 0x8000) != 0; /* NewDat */
                            bool eob = (rx_obj->mcr & 0x0080) != 0;      /* MCTRL.EoB (bit 7) */
                            if (occupied && !eob) {
                                continue; /* Advance through occupied non-terminal RX FIFO object */
                            }
                            uint16_t msg_lst = occupied ? 0x4000 : 0x0000;
                            memcpy(rx_obj->data, obj->data, 8);
                            rx_obj->mcr = (rx_obj->mcr & ~0x000F) | (obj->mcr & 0x000F) | 0x8000 | msg_lst;
                            s->can_sr |= 0x0010; /* RxOk */
                            if (rx_obj->mcr & 0x0400) { /* RxIE */
                                rx_obj->mcr |= 0x2000; /* IntPnd (RM0002 bit 13) */
                            }
                            break;
                        }
                    }
                }
            }
            obj->mcr &= ~0x0100;
            if (obj->mcr & 0x0800) { /* TxIE */
                obj->mcr |= 0x2000; /* IntPnd */
            }
            str71x_ccan_update_irq(s);
        } else if (cmr & 0x0010) {
            str71x_ccan_update_irq(s);
        }
    } else {
        if (cmr & 0x0040) {
            cif->msk1 = obj->mask & 0xFFFF;
            cif->msk2 = (obj->mask >> 16) & 0xFFFF;
        }
        if (cmr & 0x0020) {
            if (obj->xtd) {
                cif->arb1 = obj->id & 0xFFFF;
                cif->arb2 = ((obj->id >> 16) & 0x1FFF) | 0x4000;
            } else {
                cif->arb1 = 0;
                cif->arb2 = (obj->id & 0x07FF) << 2;
            }
            if (obj->dir) cif->arb2 |= 0x2000;
            if (obj->valid) cif->arb2 |= 0x8000;
        }
        if (cmr & 0x0010) {
            cif->mcr = obj->mcr;
        }
        if (cmr & 0x0002) { /* DataA (RM0002 bit 1) */
            cif->da1 = (uint16_t)obj->data[0] | ((uint16_t)obj->data[1] << 8);
            cif->da2 = (uint16_t)obj->data[2] | ((uint16_t)obj->data[3] << 8);
        }
        if (cmr & 0x0001) { /* DataB (RM0002 bit 0) */
            cif->db1 = (uint16_t)obj->data[4] | ((uint16_t)obj->data[5] << 8);
            cif->db2 = (uint16_t)obj->data[6] | ((uint16_t)obj->data[7] << 8);
        }
        if (cmr & 0x0008) { /* ClrIntPnd (RM0002 bit 3): clears IntPnd, preserves NewDat */
            if (obj->mcr & 0x2000) {
                obj->mcr &= ~0x2000;
                str71x_ccan_update_irq(s);
            }
        }
        if (cmr & 0x0004) { /* Clear NewDat when requested */
            obj->mcr &= ~0x8000;
        }
    }

    cif->crr &= ~0x8000;
}

/* ========================================================================== */
/* Parameterized APB1 Peripheral Handlers                                     */
/* ========================================================================== */

static inline uint8_t str71x_uart_fifo_cap(const STR71xUARTState *u)
{
    return (u->cr & 0x0400U) ? 16 : 1; /* CR.FifoEnable (bit 10) */
}

static uint16_t str71x_uart_compute_sr(const STR71xUARTState *u)
{
    bool fifo_en = (u->cr & 0x0400U) != 0;
    uint8_t cap = fifo_en ? 16 : 1;
    uint16_t sr = u->sr & ~0x0307U;

    if (u->rx_count > 0) {
        sr |= 0x0001U; /* RxBufNotEmpty (bit 0) */
    }
    if (u->tx_count == 0) {
        sr |= 0x0002U; /* TxEmpty (bit 1) */
    }
    if (fifo_en ? (u->tx_count <= 8) : (u->tx_count == 0)) {
        sr |= 0x0004U; /* TxHalfEmpty (bit 2) */
    }
    if (fifo_en && u->rx_count >= 9) {
        sr |= 0x0100U; /* RxHalfFull (bit 8) */
    }
    if (u->tx_count >= cap) {
        sr |= 0x0200U; /* TxFull (bit 9) */
    }
    /* RM0002 §11.3.3: TimeoutNotEmpty = FIFO not empty AND counter zero;
     * TimeoutIdle = FIFO empty AND counter zero. Both are derived, never latched stale. */
    sr &= ~0x00C0U;
    if (u->rx_timeout_expired) {
        sr |= (u->rx_count > 0) ? 0x0040U : 0x0080U;
    }
    return sr;
}

static void str71x_uart_update_irq(STR71xSoCState *s, int idx)
{
    STR71xUARTState *u = &s->uart[idx];
    uint16_t sr = str71x_uart_compute_sr(u);
    if (sr & u->ier & 0x03FFU) {
        str71x_eic_raise(s, str71x_uart_irqs[idx]);
    } else {
        s->eic_ipr &= ~(1U << str71x_uart_irqs[idx]);
        str71x_update_irq(s);
    }
}

/* Reload the 8-bit timeout counter (RM0002 §11.3.3): RxBUFR read, start of a
 * received character, or a UART_TOR write. The counter also runs while the RX
 * FIFO is empty, which is what eventually sets TimeoutIdle. */
static void str71x_uart_schedule_rx_timeout(STR71xUARTState *u)
{
    if (!u->rx_timeout_timer) {
        return;
    }
    u->rx_timeout_expired = false;
    if (u->tor == 0 || !(u->cr & 0x0080U)) {
        timer_del(u->rx_timeout_timer);
        return;
    }
    uint64_t bit_ns = str71x_pclk2_step_ns(u->soc) * 16ULL * (u->br ? (uint64_t)u->br : 1ULL);
    uint64_t tout_ns = bit_ns * (uint64_t)u->tor;
    if (tout_ns < 1000ULL) {
        tout_ns = 1000ULL;
    }
    timer_mod_ns(u->rx_timeout_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + (int64_t)tout_ns);
}

static void str71x_uart_rx_timeout_tick(void *opaque)
{
    STR71xUARTState *u = opaque;
    u->rx_timeout_expired = true;
    str71x_uart_update_irq(u->soc, u->index);
}

static void str71x_uart_push_rx(STR71xUARTState *u, uint8_t ch)
{
    uint8_t cap = str71x_uart_fifo_cap(u);
    if (u->rx_count < cap) {
        u->rx_buf[u->rx_head] = ch;
        u->rx_head = (u->rx_head + 1U) % sizeof(u->rx_buf);
        u->rx_count++;
        str71x_uart_schedule_rx_timeout(u);
    } else {
        u->sr |= 0x0020U; /* OverrunError (bit 5), without overwriting queued data */
    }
}

static void str71x_uart_tx_tick(void *opaque)
{
    STR71xUARTState *u = opaque;
    STR71xSoCState *s = u->soc;
    if ((s->apb1_ckdis & str71x_uart_ck_bits[u->index]) ||
        !(u->cr & 0x0080U) || u->tx_count == 0) {
        return;
    }
    uint8_t ch = u->tx_buf[u->tx_tail];
    u->tx_tail = (u->tx_tail + 1U) % sizeof(u->tx_buf);
    u->tx_count--;

    if ((u->cr & 0x0040U) && (u->cr & 0x0100U)) { /* LoopBack=1 & RxEnable=1 */
        str71x_uart_push_rx(u, ch);
    } else if (qemu_chr_fe_backend_connected(&u->chr)) {
        qemu_chr_fe_write_all(&u->chr, &ch, 1);
    }
    str71x_uart_update_irq(s, u->index);
    if (u->tx_count > 0 && u->tx_timer) {
        timer_mod_ns(u->tx_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + 1000LL);
    }
}

static uint64_t str71x_uart_read(STR71xSoCState *s, int idx, hwaddr uoff, unsigned size)
{
    if (uoff & 2U) {
        return 0;
    }
    STR71xUARTState *u = &s->uart[idx];
    hwaddr reg = uoff & ~3U;

    if (reg == 0x00) {
        return str71x_reg16_read(u->br, uoff, size);
    }
    if (reg == 0x08) { /* RxBUFR */
        uint8_t ch = 0;
        if (size == 1 && (uoff & 1U)) {
            return 0;
        }
        if (u->rx_count > 0) {
            ch = u->rx_buf[u->rx_tail];
            u->rx_tail = (u->rx_tail + 1U) % sizeof(u->rx_buf);
            u->rx_count--;
        }
        u->sr &= ~0x0020U; /* Clear OverrunError (bit 5) */
        str71x_uart_schedule_rx_timeout(u); /* RM0002: RxBUFR read reloads the counter */
        str71x_uart_update_irq(s, idx);
        qemu_chr_fe_accept_input(&u->chr);
        return ch;
    }
    if (reg == 0x0C) {
        return str71x_reg16_read(u->cr, uoff, size);
    }
    if (reg == 0x10) {
        return str71x_reg16_read(u->ier, uoff, size);
    }
    if (reg == 0x14) {
        return str71x_reg16_read(str71x_uart_compute_sr(u), uoff, size);
    }
    if (reg == 0x18) { /* UART_GTR: Guard Time */
        return str71x_reg16_read(u->gtr, uoff, size);
    }
    if (reg == 0x1C) { /* UART_TOR: Timeout */
        return str71x_reg16_read(u->tor, uoff, size);
    }
    return 0;
}

static void str71x_uart_write(STR71xSoCState *s, int idx, hwaddr uoff, uint64_t val64, unsigned size)
{
    if (uoff & 2U) {
        return;
    }
    if (s->apb1_ckdis & str71x_uart_ck_bits[idx]) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "STR710 UART%d: MMIO write discarded while clock-gated (APB1_CKDIS=0x%08x)\n",
                      idx, s->apb1_ckdis);
        return;
    }

    STR71xUARTState *u = &s->uart[idx];
    hwaddr reg = uoff & ~3U;

    if (reg == 0x00) {
        u->br = str71x_reg16_merge(u->br, val64, uoff, size);
        return;
    }
    if (reg == 0x04) { /* TxBUFR */
        if (!(u->cr & 0x0080)) { /* Run=0 */
            qemu_log_mask(LOG_GUEST_ERROR,
                          "STR710 UART%d: TxBUFR write discarded while Run=0 (CR=0x%04x)\n",
                          idx, u->cr);
            return;
        }
        uint8_t ch = (uint8_t)(val64 & 0xFF);
        uint8_t cap = str71x_uart_fifo_cap(u);
        if (u->tx_count < cap) {
            u->tx_buf[u->tx_head] = ch;
            u->tx_head = (u->tx_head + 1U) % sizeof(u->tx_buf);
            u->tx_count++;
            if (u->tx_count == 1 && u->tx_timer) {
                timer_mod_ns(u->tx_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + 1000LL);
            }
        }
        str71x_uart_update_irq(s, idx);
        return;
    }
    if (reg == 0x0C) {
        u->cr = str71x_reg16_merge(u->cr, val64, uoff, size);
        if (!(u->cr & 0x0080U) && u->rx_timeout_timer) {
            timer_del(u->rx_timeout_timer); /* Run=0 freezes the baud clock */
        }
        str71x_uart_update_irq(s, idx);
        if ((u->cr & 0x0080) && (u->cr & 0x0100)) {
            qemu_chr_fe_accept_input(&u->chr);
        }
        return;
    }
    if (reg == 0x10) {
        u->ier = str71x_reg16_merge(u->ier, val64, uoff, size);
        str71x_uart_update_irq(s, idx);
        return;
    }
    if (reg == 0x14) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "STR710 UART%d: Direct write to read-only UART_SR ignored (val=0x%04x)\n",
                      idx, (uint16_t)val64);
        return;
    }
    if (reg == 0x18) { /* UART_GTR: bits [7:0] GuardTime, upper byte reserved (0) */
        u->gtr = str71x_reg16_merge(u->gtr, val64 & 0x00FFU, uoff, size) & 0x00FFU;
        return;
    }
    if (reg == 0x1C) { /* UART_TOR: bits [7:0] Timeout, upper byte reserved (0) */
        u->tor = str71x_reg16_merge(u->tor, val64 & 0x00FFU, uoff, size) & 0x00FFU;
        str71x_uart_schedule_rx_timeout(u);
        return;
    }
    if (reg == 0x20) { /* TxRSTR: flush TX FIFO on any write */
        u->tx_head = 0;
        u->tx_tail = 0;
        u->tx_count = 0;
        if (u->tx_timer) {
            timer_del(u->tx_timer);
        }
        str71x_uart_update_irq(s, idx);
        return;
    }
    if (reg == 0x24) { /* RxRSTR: flush RX FIFO on any write */
        u->rx_head = 0;
        u->rx_tail = 0;
        u->rx_count = 0;
        u->sr &= ~0x00F8U; /* Clear PE (3), FE (4), OE (5), TimeOutNotEmpty (6), TimeOutIdle (7) */
        u->rx_timeout_expired = false;
        if (u->rx_timeout_timer) {
            timer_del(u->rx_timeout_timer);
        }
        str71x_uart_update_irq(s, idx);
        return;
    }
}

/* BSPIn_CSR2 status bits (RM0002 §10.10.2) */
#define STR71X_BSPI_RFNE (1U << 3)
#define STR71X_BSPI_RFF  (1U << 4)
#define STR71X_BSPI_ROFL (1U << 5)
#define STR71X_BSPI_TFE  (1U << 6)
#define STR71X_BSPI_TUFL (1U << 7)
#define STR71X_BSPI_TFF  (1U << 8)
#define STR71X_BSPI_TFNE (1U << 9)

/* RFE[3:0] / TFE[3:0]: 0 -> 1 word, 9 -> 10 words, 10..15 -> default 1 word. */
static uint8_t str71x_bspi_rx_depth(const STR71xBSPIState *b)
{
    uint8_t rfe = (b->csr1 >> 12) & 0x0FU;
    return (rfe <= 9) ? (uint8_t)(rfe + 1U) : 1U;
}

static uint8_t str71x_bspi_tx_depth(const STR71xBSPIState *b)
{
    uint8_t tfe = (b->csr2 >> 10) & 0x0FU;
    return (tfe <= 9) ? (uint8_t)(tfe + 1U) : 1U;
}

static void str71x_bspi_refresh_flags(STR71xBSPIState *b)
{
    uint16_t csr2 = b->csr2 & ~(STR71X_BSPI_RFNE | STR71X_BSPI_RFF |
                                STR71X_BSPI_TFE | STR71X_BSPI_TFF | STR71X_BSPI_TFNE);
    if (b->rx_count > 0) {
        csr2 |= STR71X_BSPI_RFNE;
    }
    if (b->rx_count >= str71x_bspi_rx_depth(b)) {
        csr2 |= STR71X_BSPI_RFF;
    }
    if (b->tx_count == 0) {
        csr2 |= STR71X_BSPI_TFE;
    }
    if (b->tx_count > 0) {
        csr2 |= STR71X_BSPI_TFNE;
    }
    if (b->tx_count >= str71x_bspi_tx_depth(b)) {
        csr2 |= STR71X_BSPI_TFF;
    }
    b->csr2 = csr2;
}

static void str71x_bspi_update_irq(STR71xSoCState *s, int idx)
{
    STR71xBSPIState *b = &s->bspi[idx];
    uint16_t rie = b->csr1 & 0x000CU;
    bool irq = false;

    if (rie == 0x0004U && (b->csr2 & STR71X_BSPI_RFNE)) {
        irq = true; /* RIE=01: interrupt on RX FIFO not empty */
    } else if (rie == 0x000CU && (b->csr2 & STR71X_BSPI_RFF)) {
        irq = true; /* RIE=11: interrupt on RX FIFO full */
    }
    if ((b->csr1 & 0x0010U) && (b->csr2 & STR71X_BSPI_ROFL)) {
        irq = true; /* REIE: receive overflow */
    }
    if (irq) {
        str71x_eic_raise(s, str71x_bspi_irqs[idx]);
    } else {
        s->eic_ipr &= ~(1U << str71x_bspi_irqs[idx]);
        str71x_update_irq(s);
    }
}

static uint64_t str71x_bspi_read(STR71xSoCState *s, int idx, hwaddr boff, unsigned size)
{
    if (boff & 2U) {
        return 0;
    }
    STR71xBSPIState *b = &s->bspi[idx];
    hwaddr reg = boff & ~3U;

    if (reg == 0x00) { /* RxR */
        if (size == 1 && (boff & 1U)) {
            return (b->rx_count > 0) ? ((b->rx_fifo[b->rx_tail] >> 8) & 0xFFU) : 0;
        }
        if (b->rx_count > 0) {
            uint16_t val = b->rx_fifo[b->rx_tail];
            if (size == 1) {
                return val & 0xFFU; /* Byte read of low byte does not corrupt FIFO */
            }
            b->rx_tail = (b->rx_tail + 1) % 10;
            b->rx_count--;
            if (b->csr2_read_latched) {
                b->csr2 &= ~STR71X_BSPI_ROFL; /* ROFL clears after CSR2 read + FIFO read */
                b->csr2_read_latched = false;
            }
            if (b->rx_count == 0) {
                b->rx_head = 0;
                b->rx_tail = 0;
            }
            str71x_bspi_refresh_flags(b);
            str71x_bspi_update_irq(s, idx);
            return val;
        }
        return 0;
    }
    if (reg == 0x08) {
        return str71x_reg16_read(b->csr1, boff, size);
    }
    if (reg == 0x0C) {
        b->csr2_read_latched = true;
        return str71x_reg16_read(b->csr2, boff, size);
    }
    if (reg == 0x10) {
        return str71x_reg16_read(b->clk, boff, size);
    }
    return 0;
}

static void str71x_bspi_write(STR71xSoCState *s, int idx, hwaddr boff, uint64_t val64, unsigned size)
{
    if (boff & 2U) {
        return;
    }
    if (s->apb1_ckdis & str71x_bspi_ck_bits[idx]) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "STR710 BSPI%d: MMIO write discarded while clock-gated (APB1_CKDIS=0x%08x)\n",
                      idx, s->apb1_ckdis);
        return;
    }

    STR71xBSPIState *b = &s->bspi[idx];
    hwaddr reg = boff & ~3U;

    if (reg == 0x04) { /* TxR */
        if (!(b->csr1 & 0x0001)) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "STR710 BSPI%d: TxR write discarded while BSPE=0 (CSR1=0x%04x)\n",
                          idx, b->csr1);
            return;
        }
        uint16_t tx = (uint16_t)(val64 & 0xFFFF);
        uint8_t tx_depth = str71x_bspi_tx_depth(b);
        if (b->tx_count >= tx_depth) {
            b->csr2 |= STR71X_BSPI_TFF;
            qemu_log_mask(LOG_GUEST_ERROR,
                          "STR710 BSPI%d: Tx FIFO full (depth %u), word 0x%04x discarded\n",
                          idx, tx_depth, tx);
            str71x_bspi_update_irq(s, idx);
            return;
        }
        b->tx_count++;
        str71x_bspi_refresh_flags(b);

        if (tx == 0x9F && !(idx == 0 && virtual_sd_spi_is_active(&b->sd_spi))) {
            /* JEDEC ID model shortcut: preload the three response bytes. */
            b->rx_fifo[0] = 0xEF;
            b->rx_fifo[1] = 0x40;
            b->rx_fifo[2] = 0x18;
            b->rx_count = 3;
            b->rx_head = 3;
            b->rx_tail = 0;
        } else {
            uint16_t rx_word = tx;
            /* Only route 8-bit SD-SPI traffic on BSPI0 when tx fits in 8 bits */
            if (idx == 0 && tx <= 0x00FF) {
                bool sd_handled = false;
                uint8_t sd_rx = virtual_sd_spi_transfer(&b->sd_spi, (uint8_t)tx, &sd_handled);
                if (sd_handled || virtual_sd_spi_is_active(&b->sd_spi)) {
                    rx_word = sd_rx;
                }
            }
            uint8_t cap = str71x_bspi_rx_depth(b);
            if (b->rx_count < cap) {
                b->rx_fifo[b->rx_head] = rx_word;
                b->rx_head = (b->rx_head + 1) % 10;
                b->rx_count++;
            } else {
                b->csr2 |= STR71X_BSPI_ROFL; /* RM0002 §10.10.2: FIFO full, word lost */
                qemu_log_mask(LOG_GUEST_ERROR,
                              "STR710 BSPI%d: RX FIFO overrun (depth %u)! Word 0x%04x dropped, ROFL set\n",
                              idx, cap, tx);
            }
        }
        if (b->tx_count > 0) {
            b->tx_count--; /* word consumed by the shift register (instant model) */
        }
        str71x_bspi_refresh_flags(b);
        str71x_bspi_update_irq(s, idx);
        return;
    }
    if (reg == 0x08) {
        b->csr1 = str71x_reg16_merge(b->csr1, val64, boff, size);
        if (!(b->csr1 & 0x0001)) {
            b->rx_count = 0;
            b->rx_head = 0;
            b->rx_tail = 0;
            b->tx_count = 0;
            b->csr2 &= ~(STR71X_BSPI_RFNE | STR71X_BSPI_RFF | STR71X_BSPI_ROFL |
                         STR71X_BSPI_TFNE | STR71X_BSPI_TFF | STR71X_BSPI_TUFL);
            b->csr2 |= STR71X_BSPI_TFE;
            b->sd_spi.active = false;
            b->sd_spi.receiving_data = false;
            b->sd_spi.cmd_idx = 0;
            b->sd_spi.resp_idx = 0;
            b->sd_spi.resp_len = 0;
        }
        str71x_bspi_refresh_flags(b);
        str71x_bspi_update_irq(s, idx);
        return;
    }
    if (reg == 0x0C) { /* BSPI_CSR2: TIE[15:14] and TFE[13:10] are R/W, DFIFO is W/self-clear */
        uint16_t merged = str71x_reg16_merge(b->csr2, val64, boff, size);
        b->csr2 = (b->csr2 & ~0xFC01U) | (merged & 0xFC01U);
        if (b->csr2 & 0x0001U) {
            /* DFIFO: reset FIFO pointers, force RFE=0 (one word), data is lost, bit self-clears */
            b->rx_count = 0;
            b->rx_head = 0;
            b->rx_tail = 0;
            b->tx_count = 0;
            b->csr1 &= ~0xF000U;
            b->csr2 &= ~(STR71X_BSPI_RFNE | STR71X_BSPI_RFF | STR71X_BSPI_ROFL |
                         STR71X_BSPI_TFNE | STR71X_BSPI_TFF | STR71X_BSPI_TUFL | 0x0001U);
            b->csr2 |= STR71X_BSPI_TFE;
        }
        str71x_bspi_refresh_flags(b);
        str71x_bspi_update_irq(s, idx);
        return;
    }
    if (reg == 0x10) {
        b->clk = str71x_reg16_merge(b->clk, val64, boff, size);
        return;
    }
}

static uint64_t str71x_i2c_read(STR71xSoCState *s, int idx, hwaddr ioff, unsigned size)
{
    if (ioff & 2U) {
        return 0;
    }

    STR71xI2CState *i2c = &s->i2c[idx];
    hwaddr reg = ioff & ~3U;

    if (reg == 0x00) return str71x_reg16_read(i2c->cr, ioff, size);
    if (reg == 0x04) {
        i2c->sr1_read_latched = true;
        return str71x_reg16_read(i2c->sr1, ioff, size);
    }
    if (reg == 0x08) {
        i2c->sr2_read_latched = true;
        return str71x_reg16_read(i2c->sr2, ioff, size);
    }
    if (reg == 0x0C) return str71x_reg16_read(i2c->ccr, ioff, size);
    if (reg == 0x10) return str71x_reg16_read(i2c->oar1, ioff, size);
    if (reg == 0x14) return str71x_reg16_read(i2c->oar2, ioff, size);
    if (reg == 0x18) {
        uint64_t val = str71x_reg16_read(i2c->dr, ioff, size);
        if (i2c->sr1_read_latched) {
            i2c->sr1 &= ~(0x0088U); /* Reading DR after SR1 clears BTF | EVF */
            i2c->sr1_read_latched = false;
            if (!(i2c->sr1 & 0x0089U)) {
                s->eic_ipr &= ~(1U << str71x_i2c_irqs[idx]);
                str71x_update_irq(s);
            }
        }
        return val;
    }
    if (reg == 0x1C) return str71x_reg16_read(i2c->eccr, ioff, size);
    return 0;
}

static void str71x_i2c_write(STR71xSoCState *s, int idx, hwaddr ioff, uint64_t val64, unsigned size)
{
    if (s->apb1_ckdis & str71x_i2c_ck_bits[idx]) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "STR710 I2C%d: MMIO write discarded while clock-gated (APB1_CKDIS=0x%08x)\n",
                      idx, s->apb1_ckdis);
        return;
    }

    if (ioff & 2U) {
        return;
    }

    STR71xI2CState *i2c = &s->i2c[idx];
    hwaddr reg = ioff & ~3U;

    if (reg == 0x00) {
        i2c->cr = str71x_reg16_merge(i2c->cr, val64, ioff, size);
        if (i2c->sr2_read_latched) {
            i2c->sr2 &= ~0x0020; /* Writing CR after SR2 read clears ENDAD */
            i2c->sr2_read_latched = false;
        }
        if (!(i2c->cr & 0x0020)) { /* PE=0 resets peripheral state */
            i2c->sr1 = 0;
            i2c->sr2 = 0;
            i2c->sr1_read_latched = false;
            i2c->sr2_read_latched = false;
            return;
        }
        if (i2c->cr & 0x0002) { /* STOP */
            i2c->cr &= ~0x0002; /* Hardware clears STOP once condition completes */
            i2c->sr1 = 0;
            i2c->sr2 = 0;
            return;
        }
        if (i2c->cr & 0x0008) { /* START */
            i2c->sr1 |= 0x0093; /* SB | MSL | BUSY | EVF (RM0002 §9.5) */
            if (i2c->cr & 0x0001) { /* ITE */
                str71x_eic_raise(s, str71x_i2c_irqs[idx]);
            }
        }
        return;
    }
    if (reg == 0x04 || reg == 0x08) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "STR710 I2C%d: Direct write to read-only SR%d ignored (val=0x%04x)\n",
                      idx, (reg == 0x04) ? 1 : 2, (uint16_t)val64);
        return;
    }
    if (reg == 0x0C) {
        i2c->ccr = str71x_reg16_merge(i2c->ccr, val64, ioff, size);
        return;
    }
    if (reg == 0x10) {
        i2c->oar1 = str71x_reg16_merge(i2c->oar1, val64, ioff, size);
        return;
    }
    if (reg == 0x14) {
        i2c->oar2 = str71x_reg16_merge(i2c->oar2, val64, ioff, size);
        return;
    }
    if (reg == 0x18) {
        if (!(i2c->cr & 0x0020)) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "STR710 I2C%d: DR write discarded while PE=0\n", idx);
            return;
        }
        if (i2c->sr1 & 0x0001) {
            i2c->cr &= ~0x0008;  /* Hardware clears START once address phase begins */
            if (i2c->sr1_read_latched) {
                i2c->sr1 = (i2c->sr1 & ~0x0001) | 0x009A; /* Clear SB after SR1 read; set MSL | BTF | BUSY | EVF */
                i2c->sr1_read_latched = false;
            } else {
                i2c->sr1 |= 0x009A; /* Keep SB if SR1 was not read first */
            }
            i2c->sr2 |= 0x0020;  /* ENDAD (End of address transmission) */
            i2c->dr = (idx == 0) ? 0xC7 : 0xA5;
            if (i2c->cr & 0x0001) { /* ITE */
                str71x_eic_raise(s, str71x_i2c_irqs[idx]);
            }
            return;
        }
        if (i2c->sr1_read_latched) {
            i2c->sr1 &= ~0x0088U; /* Clear BTF | EVF after SR1 read */
            i2c->sr1_read_latched = false;
        }
        if (((uint16_t)val64 & 0xFF) == 0x0D) { /* WHO_AM_I */
            i2c->dr = (idx == 0) ? 0xC7 : 0xA5;
        } else if (((uint16_t)val64 & 0x01) == 0) {
            i2c->dr = str71x_reg16_merge(i2c->dr, val64, ioff, size);
        }
        i2c->sr1 |= 0x0088; /* EVF | BTF */
        if (i2c->cr & 0x0001) { /* ITE */
            str71x_eic_raise(s, str71x_i2c_irqs[idx]);
        }
        return;
    }
    if (reg == 0x1C) {
        i2c->eccr = str71x_reg16_merge(i2c->eccr, val64, ioff, size);
        return;
    }
}

static uint64_t str71x_hdlc_read(STR71xSoCState *s, hwaddr hoff, unsigned size)
{
    if (hoff >= 0x800 && hoff < 0x1000) {
        hwaddr r = hoff - 0x800;
        uint64_t v = 0;
        for (unsigned i = 0; i < size && (r + i) < sizeof(s->hdlc_ram); i++) {
            v |= ((uint64_t)s->hdlc_ram[r + i]) << (i * 8U);
        }
        return v;
    }
    STR71xHDLCState *h = &s->hdlc;
    switch (hoff & ~3U) {
    case 0x00: return str71x_reg16_read(h->oar, hoff, size); /* HDLC_PARH */
    case 0x38: return str71x_reg16_read(h->txr, hoff, size); /* HDLC TX */
    case 0x3C: return str71x_reg16_read(h->rxr, hoff, size); /* HDLC RX */
    case 0x40: return str71x_reg16_read(h->csr, hoff, size); /* HDLC_TFBCR */
    case 0x48: return str71x_reg16_read(h->ccr, hoff, size); /* HDLC_PCR */
    case 0x4C: return str71x_reg16_read(h->isr, hoff, size); /* HDLC_ISR */
    case 0x50: return str71x_reg16_read(h->ier, hoff, size); /* HDLC_IMR */
    default:   return 0;
    }
}

static void str71x_hdlc_write(STR71xSoCState *s, hwaddr hoff, uint64_t val64, unsigned size)
{
    if (hoff >= 0x800 && hoff < 0x1000) {
        if (s->apb1_ckdis & STR71X_APB1_CK_HDLC) {
            return;
        }
        hwaddr r = hoff - 0x800;
        for (unsigned i = 0; i < size && (r + i) < sizeof(s->hdlc_ram); i++) {
            s->hdlc_ram[r + i] = (uint8_t)((val64 >> (i * 8U)) & 0xFFU);
        }
        return;
    }
    if (s->apb1_ckdis & STR71X_APB1_CK_HDLC) {
        return;
    }
    STR71xHDLCState *h = &s->hdlc;
    switch (hoff & ~3U) {
    case 0x00: h->oar = str71x_reg16_merge(h->oar, val64, hoff, size); break;
    case 0x38:
        h->txr = str71x_reg16_merge(h->txr, val64, hoff, size);
        if (h->ccr & 0x0001) { /* Loopback/Echo via HDLC_PCR.0 */
            h->rxr = h->txr;
            h->isr |= 0x0001;
            if (h->ier & 0x0001) {
                str71x_eic_raise(s, STR71X_IRQ_HDLC);
            }
        }
        break;
    case 0x40: h->csr = str71x_reg16_merge(h->csr, val64, hoff, size); break;
    case 0x48: h->ccr = str71x_reg16_merge(h->ccr, val64, hoff, size); break;
    case 0x4C:
        h->isr &= str71x_reg16_merge(0xFFFF, val64, hoff, size); /* rc_w0 */
        if (!((h->isr & h->ier) & 0x0001U)) {
            s->eic_ipr &= ~(1U << STR71X_IRQ_HDLC);
            str71x_update_irq(s);
        }
        break;
    case 0x50:
        h->ier = str71x_reg16_merge(h->ier, val64, hoff, size);
        if ((h->isr & h->ier) & 0x0001U) {
            str71x_eic_raise(s, STR71X_IRQ_HDLC);
        } else {
            s->eic_ipr &= ~(1U << STR71X_IRQ_HDLC);
            str71x_update_irq(s);
        }
        break;
    default: break;
    }
}

/* ========================================================================== */
/* APB1 Bus Dispatcher (0xC0000000 - 0xC0010000)                              */
/* ========================================================================== */

static uint64_t str71x_apb1_read(void *opaque, hwaddr offset, unsigned size)
{
    STR71xSoCState *s = opaque;

    if (offset == 0x10) return s->apb1_ckdis;
    if (offset == 0x14) return s->apb1_swres;

    if (offset >= 0x1000 && offset < 0x3000) {
        int idx = (offset - 0x1000) / 0x1000;
        return str71x_i2c_read(s, idx, offset & 0xFFFU, size);
    }

    if (offset >= 0x4000 && offset < 0x8000) {
        int idx = (offset - 0x4000) / 0x1000;
        return str71x_uart_read(s, idx, offset & 0xFFFU, size);
    }

    if (offset >= 0x8000 && offset < 0x8400) { /* USB PMA (256 x 16-bit words) */
        if ((s->apb1_ckdis & STR71X_APB1_CK_USB) || !(s->pcu_pll2cr & (1U << 8))) {
            return 0;
        }
        hwaddr poff = offset - 0x8000;
        return str71x_reg16_read(s->usb_packet_ram[poff >> 2], poff, size);
    }

    if (offset >= 0x8800 && offset < 0x9000) {
        if ((s->apb1_ckdis & STR71X_APB1_CK_USB) || !(s->pcu_pll2cr & (1U << 8))) {
            return 0;
        }
        hwaddr uoff = offset - 0x8800;
        if (uoff < 0x40) return str71x_reg16_read(s->usb_epr[uoff >> 2], uoff, size);
        if (uoff == 0x40) return s->usb_cntr;
        if (uoff == 0x44) return s->usb_istr;
        if (uoff == 0x48) {
            if ((s->usb_cntr & 0x0003U) == 0) {
                uint64_t ms = (uint64_t)(qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) / 1000000ULL);
                return (uint16_t)(ms & 0x07FFU);
            }
            return s->usb_fnr;
        }
        if (uoff == 0x4C) return s->usb_daddr;
        if (uoff == 0x50) return s->usb_btable;
        return 0;
    }

    if (offset >= 0x9000 && offset < 0xA000) {
        hwaddr coff = offset - 0x9000;
        if (coff == 0x00) return s->can_cr;
        if (coff == 0x04) return s->can_sr;
        if (coff == 0x08) return s->can_err;
        if (coff == 0x0C) return s->can_btr;
        if (coff == 0x10) return s->can_idr;
        if (coff == 0x14) return s->can_testr;
        if (coff == 0x18) return s->can_brpe;
        if (coff == 0x20) return s->can_if[0].crr;
        if (coff == 0x24) return s->can_if[0].cmr;
        if (coff == 0x28) return s->can_if[0].msk1;
        if (coff == 0x2C) return s->can_if[0].msk2;
        if (coff == 0x30) return s->can_if[0].arb1;
        if (coff == 0x34) return s->can_if[0].arb2;
        if (coff == 0x38) return s->can_if[0].mcr;
        if (coff == 0x3C) return s->can_if[0].da1;
        if (coff == 0x40) return s->can_if[0].da2;
        if (coff == 0x44) return s->can_if[0].db1;
        if (coff == 0x48) return s->can_if[0].db2;
        if (coff == 0x80) return s->can_if[1].crr;
        if (coff == 0x84) return s->can_if[1].cmr;
        if (coff == 0x88) return s->can_if[1].msk1;
        if (coff == 0x8C) return s->can_if[1].msk2;
        if (coff == 0x90) return s->can_if[1].arb1;
        if (coff == 0x94) return s->can_if[1].arb2;
        if (coff == 0x98) return s->can_if[1].mcr;
        if (coff == 0x9C) return s->can_if[1].da1;
        if (coff == 0xA0) return s->can_if[1].da2;
        if (coff == 0xA4) return s->can_if[1].db1;
        if (coff == 0xA8) return s->can_if[1].db2;
        if (coff == 0x100 || coff == 0x104 || coff == 0x120 || coff == 0x124 ||
            coff == 0x140 || coff == 0x144 || coff == 0x160 || coff == 0x164) {
            uint16_t bmp = 0;
            int base = (coff & 0x04) ? 16 : 0;
            hwaddr kind = coff & ~0x04ULL;
            for (int i = 0; i < 16; i++) {
                const CCanMsgObj *m = &s->can_msg_ram[base + i];
                bool set = false;
                if (kind == 0x100) set = (m->mcr & 0x0100U) != 0;      /* TxRqst */
                else if (kind == 0x120) set = (m->mcr & 0x8000U) != 0; /* NewDat */
                else if (kind == 0x140) set = (m->mcr & 0x2000U) != 0; /* IntPnd */
                else if (kind == 0x160) set = m->valid;                /* MsgVal */
                if (set) bmp |= (uint16_t)(1U << i);
            }
            return bmp;
        }
        return 0;
    }

    if (offset >= 0xA000 && offset < 0xC000) {
        int idx = (offset - 0xA000) / 0x1000;
        return str71x_bspi_read(s, idx, offset & 0xFFFU, size);
    }

    if (offset >= 0xE000 && offset < 0xF000) {
        return str71x_hdlc_read(s, offset & 0xFFFU, size);
    }

    return 0;
}

static void str71x_apb1_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    STR71xSoCState *s = opaque;
    uint32_t val32 = (uint32_t)value;

    if (offset == 0x10) { /* APB1_CKDIS */
        s->apb1_ckdis = val32;
        for (int i = 0; i < STR71X_NUM_UART; i++) {
            if (!(val32 & str71x_uart_ck_bits[i])) {
                qemu_chr_fe_accept_input(&s->uart[i].chr);
            }
        }
        return;
    }
    if (offset == 0x14) { /* APB1_SWRES */
        s->apb1_swres = val32;
        for (int i = 0; i < STR71X_NUM_I2C; i++) {
            if (val32 & str71x_i2c_ck_bits[i]) str71x_i2c_reset(&s->i2c[i], i);
        }
        for (int i = 0; i < STR71X_NUM_UART; i++) {
            if (val32 & str71x_uart_ck_bits[i]) str71x_uart_reset(&s->uart[i]);
        }
        for (int i = 0; i < STR71X_NUM_BSPI; i++) {
            if (val32 & str71x_bspi_ck_bits[i]) str71x_bspi_reset(&s->bspi[i]);
        }
        if (val32 & STR71X_APB1_CK_HDLC) {
            str71x_hdlc_reset(&s->hdlc);
        }
        if (val32 & STR71X_APB1_CK_USB) {
            str71x_usb_reset(s);
        }
        if (val32 & STR71X_APB1_CK_CAN) {
            str71x_can_reset(s);
        }
        return;
    }

    if (offset >= 0x1000 && offset < 0x3000) {
        int idx = (offset - 0x1000) / 0x1000;
        str71x_i2c_write(s, idx, offset & 0xFFFU, value, size);
        return;
    }

    if (offset >= 0x4000 && offset < 0x8000) {
        int idx = (offset - 0x4000) / 0x1000;
        str71x_uart_write(s, idx, offset & 0xFFFU, value, size);
        return;
    }

    if (offset >= 0x8000 && offset < 0x8400) { /* USB PMA (512B, 4-byte strided) */
        if ((s->apb1_ckdis & STR71X_APB1_CK_USB) || !(s->pcu_pll2cr & (1U << 8))) {
            return;
        }
        hwaddr poff = offset - 0x8000;
        s->usb_packet_ram[poff >> 2] = str71x_reg16_merge(s->usb_packet_ram[poff >> 2], value, poff, size);
        return;
    }

    if (offset >= 0x8800 && offset < 0x9000) {
        if ((s->apb1_ckdis & STR71X_APB1_CK_USB) || !(s->pcu_pll2cr & (1U << 8))) {
            return;
        }
        hwaddr uoff = offset - 0x8800;
        bool usb_gated = (s->usb_cntr & 0x0003) != 0;
        if (uoff == 0x40) {
            uint16_t old_cntr = s->usb_cntr;
            s->usb_cntr = (uint16_t)val32;
            if (s->usb_cntr & 0x0001) {
                s->usb_istr = 0;
                s->usb_daddr = 0;
                s->usb_btable = 0;
                memset(s->usb_epr, 0, sizeof(s->usb_epr));
                s->eic_ipr &= ~(1U << STR71X_IRQ_USBLP);
                str71x_update_irq(s);
            } else {
                if ((old_cntr & 0x0001) && (s->usb_cntr & 0x0400)) { /* FRES cleared with RESETM */
                    s->usb_istr |= 0x0400; /* RESET */
                }
                if (!(s->usb_cntr & 0x0003) && ((s->usb_istr & s->usb_cntr) & 0x8400U)) {
                    str71x_eic_raise(s, STR71X_IRQ_USBLP);
                } else {
                    s->eic_ipr &= ~(1U << STR71X_IRQ_USBLP);
                    str71x_update_irq(s);
                }
            }
            return;
        }
        if (uoff == 0x44) {
            uint16_t v = (uint16_t)val32;
            s->usb_istr = (s->usb_istr & 0x801FU) | (s->usb_istr & v & 0x7F00U);
            if (!(s->usb_istr & 0x8400)) {
                s->eic_ipr &= ~(1U << STR71X_IRQ_USBLP);
                str71x_update_irq(s);
            }
            return;
        }
        if (usb_gated) {
            return;
        }
        if (uoff < 0x40 && !(uoff & 2U)) {
            int ep = uoff >> 2;
            uint16_t cur = s->usb_epr[ep];
            uint16_t v = str71x_reg16_merge(cur, val32, uoff, size);
            /* ST USB FS EPnR: [15,7]=rc_w0, [14:12,6:4]=toggle, [11]=RO SETUP, [10:8,3:0]=rw */
            uint16_t rw = v & 0x070FU;
            uint16_t ro_setup = cur & 0x0800U;
            uint16_t toggle = (cur ^ v) & 0x7070U;
            uint16_t rc_w0 = (cur & v) & 0x8080U;
            s->usb_epr[ep] = rw | ro_setup | toggle | rc_w0;
            /* If STAT_TX == VALID (0x0030) and DADDR.EF is set, complete virtual TX */
            if (((s->usb_epr[ep] & 0x0030U) == 0x0030U) && (s->usb_daddr & 0x0080U)) {
                uint16_t btable_idx = (uint16_t)((s->usb_btable >> 1) + ep * 4);
                if (btable_idx + 1 < 256) {
                    /* Read COUNT_TX from BTABLE[ep].COUNT0_TX (PMA word btable_idx + 1) */
                    (void)s->usb_packet_ram[btable_idx + 1];
                }
                s->usb_epr[ep] = ((s->usb_epr[ep] & ~0x0030U) ^ 0x0040U) | 0x0020U | 0x0080U; /* NAK + DTOG_TX + CTR_TX */
                s->usb_istr = (s->usb_istr & ~0x001FU) | 0x8000U | (uint16_t)ep; /* CTR + EP_ID */
                if (s->usb_cntr & 0x8000U) { /* CTRM */
                    uint16_t ep_val = s->usb_epr[ep];
                    bool is_hp = ((ep_val & 0x0600U) == 0x0600U) || ((ep_val & 0x0700U) == 0x0100U);
                    str71x_eic_raise(s, is_hp ? STR71X_IRQ_USBHP : STR71X_IRQ_USBLP);
                }
            } else {
                /* Recompute ISTR.CTR from all endpoints' CTR_RX / CTR_TX */
                int active_ep = -1;
                for (int i = 0; i < 16; i++) {
                    if (s->usb_epr[i] & 0x8080U) {
                        active_ep = i;
                        break;
                    }
                }
                if (active_ep >= 0) {
                    s->usb_istr = (s->usb_istr & ~0x000FU) | 0x8000U | (uint16_t)active_ep;
                } else {
                    s->usb_istr &= ~0x8000U;
                    if (!(s->usb_istr & 0x0400U)) {
                        s->eic_ipr &= ~(1U << STR71X_IRQ_USBLP);
                        str71x_update_irq(s);
                    }
                }
            }
        } else if (uoff == 0x4C) {
            s->usb_daddr = (uint16_t)(val32 & 0x00FF);
        } else if (uoff == 0x50) {
            s->usb_btable = (uint16_t)(val32 & 0xFFF8);
        }
        return;
    }

    if (offset >= 0x9000 && offset < 0xA000) {
        if (s->apb1_ckdis & STR71X_APB1_CK_CAN) {
            return;
        }
        hwaddr coff = offset - 0x9000;
        if (coff == 0x00) {
            uint16_t cr = (uint16_t)val32;
            if (!(cr & 0x0001)) cr &= ~0x0040;
            s->can_cr = cr;
            str71x_ccan_update_irq(s);
            return;
        }
        if (coff == 0x04) {
            uint16_t v = (uint16_t)val32;
            s->can_sr = (s->can_sr & 0xFFE0U) | (s->can_sr & v & 0x0018U) | (v & 0x0007U);
            return;
        }
        if (coff == 0x0C) {
            /* BTR writable only when Init=1 and CCE=1 */
            if ((s->can_cr & 0x0041) == 0x0041) s->can_btr = (uint16_t)(val32 & 0x7FFFU);
            return;
        }
        if (coff == 0x14) {
            if (s->can_cr & 0x0080) s->can_testr = (uint16_t)(val32 & 0x007CU);
            return;
        }
        if (coff == 0x18) {
            /* BRPE writable only when Init=1 and CCE=1 */
            if ((s->can_cr & 0x0041) == 0x0041) s->can_brpe = (uint16_t)(val32 & 0x000FU);
            return;
        }
        if (coff == 0x20) { s->can_if[0].crr = (uint16_t)val32; str71x_ccan_execute_if(s, 0); return; }
        if (coff == 0x24) { s->can_if[0].cmr = (uint16_t)val32; return; }
        if (coff == 0x28) { s->can_if[0].msk1 = (uint16_t)val32; return; }
        if (coff == 0x2C) { s->can_if[0].msk2 = (uint16_t)val32; return; }
        if (coff == 0x30) { s->can_if[0].arb1 = (uint16_t)val32; return; }
        if (coff == 0x34) { s->can_if[0].arb2 = (uint16_t)val32; return; }
        if (coff == 0x38) { s->can_if[0].mcr = (uint16_t)val32; return; }
        if (coff == 0x3C) { s->can_if[0].da1 = (uint16_t)val32; return; }
        if (coff == 0x40) { s->can_if[0].da2 = (uint16_t)val32; return; }
        if (coff == 0x44) { s->can_if[0].db1 = (uint16_t)val32; return; }
        if (coff == 0x48) { s->can_if[0].db2 = (uint16_t)val32; return; }
        if (coff == 0x80) { s->can_if[1].crr = (uint16_t)val32; str71x_ccan_execute_if(s, 1); return; }
        if (coff == 0x84) { s->can_if[1].cmr = (uint16_t)val32; return; }
        if (coff == 0x88) { s->can_if[1].msk1 = (uint16_t)val32; return; }
        if (coff == 0x8C) { s->can_if[1].msk2 = (uint16_t)val32; return; }
        if (coff == 0x90) { s->can_if[1].arb1 = (uint16_t)val32; return; }
        if (coff == 0x94) { s->can_if[1].arb2 = (uint16_t)val32; return; }
        if (coff == 0x98) { s->can_if[1].mcr = (uint16_t)val32; return; }
        if (coff == 0x9C) { s->can_if[1].da1 = (uint16_t)val32; return; }
        if (coff == 0xA0) { s->can_if[1].da2 = (uint16_t)val32; return; }
        if (coff == 0xA4) { s->can_if[1].db1 = (uint16_t)val32; return; }
        if (coff == 0xA8) { s->can_if[1].db2 = (uint16_t)val32; return; }
        return;
    }

    if (offset >= 0xA000 && offset < 0xC000) {
        int idx = (offset - 0xA000) / 0x1000;
        str71x_bspi_write(s, idx, offset & 0xFFFU, value, size);
        return;
    }

    if (offset >= 0xE000 && offset < 0xF000) {
        str71x_hdlc_write(s, offset & 0xFFFU, value, size);
        return;
    }
}

static const MemoryRegionOps str71x_apb1_ops = {
    .read = str71x_apb1_read,
    .write = str71x_apb1_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

/* ========================================================================== */
/* RTC 32-bit Virtual Time & Alarm Scheduling                                 */
/* ========================================================================== */

static uint64_t str71x_rtc_tick_ns(STR71xSoCState *s)
{
    uint32_t prl = (((uint32_t)s->rtc_prlh & 0x0FU) << 16) | s->rtc_prll;
    if (prl == 0x7FFFU) {
        return 1000000000ULL;
    }
    return ((uint64_t)prl + 1ULL) * 30518ULL;
}

static uint32_t str71x_rtc_get_cnt(STR71xSoCState *s)
{
    int64_t now_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int64_t elapsed_ns = now_ns - s->rtc_epoch_ns;
    if (elapsed_ns <= 0) {
        return s->rtc_epoch_cnt;
    }
    uint64_t sec_ns = str71x_rtc_tick_ns(s);
    return (uint32_t)(s->rtc_epoch_cnt + (elapsed_ns / sec_ns));
}

static void str71x_rtc_check_alarm(STR71xSoCState *s)
{
    uint32_t prl = (((uint32_t)s->rtc_prlh & 0x0FU) << 16) | s->rtc_prll;
    if (prl == 0) {
        /* PRL == 0 halts prescaler and suppresses RTC IRQ */
        if (s->rtc_timer) {
            timer_del(s->rtc_timer);
        }
        return;
    }

    uint32_t cnt = str71x_rtc_get_cnt(s);
    uint32_t alr = ((uint32_t)s->rtc_alrh << 16) | s->rtc_alrl;

    if (cnt >= alr) {
        s->rtc_crl |= 0x0002;
        if (s->rtc_crh & 0x0002) { /* ALRIE */
            str71x_eic_raise(s, STR71X_IRQ_RTC);
            str71x_xti_set_line(s, 15, true);
        }
        if (s->standby_pending) {
            /* RTC alarm wake from STANDBY (RM0002 §2.5.5/§2.6.2): the V18 domain
             * restarts from reset, the backup domain (RTC + alarm) is retained and
             * CFR latches the RTC_ALARM reset cause (0x00008088). */
            s->standby_pending = false;
            s->pcu_pwrcr &= ~(1U << 6);
            s->rccu_cfr = 0x00008088;
            qemu_system_reset_request(SHUTDOWN_CAUSE_GUEST_RESET);
        }
    } else {
        uint64_t diff_ticks = alr - cnt;
        int64_t now_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        timer_mod_ns(s->rtc_timer, now_ns + (int64_t)(diff_ticks * str71x_rtc_tick_ns(s)));
    }
}

static void str71x_rtc_tick(void *opaque)
{
    str71x_rtc_check_alarm(STR71X_SOC(opaque));
}

/* ========================================================================== */
/* Parameterized TIM0..3 Virtual Time & Event Scheduling                      */
/* ========================================================================== */

static uint16_t str71x_tim_get_cntr(STR71xTIMState *t)
{
    STR71xSoCState *s = t->soc;
    if (!(t->cr1 & 0x8000) || (s->apb2_ckdis & str71x_tim_ck_bits[t->index])) {
        return t->epoch_val;
    }
    int64_t now_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int64_t elapsed_ns = now_ns - t->epoch_ns;
    if (elapsed_ns <= 0) {
        return t->epoch_val;
    }
    uint64_t period_ns = str71x_pclk2_step_ns(s) * ((t->cr2 & 0x00FFU) + 1U);
    uint64_t ticks = elapsed_ns / period_ns;
    if ((t->cr1 & 0x0030U) != 0) { /* PWM (bit 4) or OPM (bit 5): OCBR match restarts CNTR to 0xFFFC */
        uint64_t dist_b = (uint16_t)(t->ocbr - t->epoch_val);
        if (dist_b == 0) {
            dist_b = 0x10000ULL;
        }
        if (ticks >= dist_b) {
            uint64_t period_ticks = (uint16_t)(t->ocbr - 0xFFFCU);
            if (period_ticks == 0) {
                period_ticks = 0x10000ULL;
            }
            uint64_t rem = (ticks - dist_b) % period_ticks;
            return (uint16_t)((0xFFFCU + rem) & 0xFFFFU);
        }
    }
    return (uint16_t)((t->epoch_val + ticks) & 0xFFFF);
}

static void str71x_tim_reschedule(STR71xTIMState *t)
{
    STR71xSoCState *s = t->soc;
    if (!(t->cr1 & 0x8000) || (s->apb2_ckdis & str71x_tim_ck_bits[t->index])) {
        timer_del(t->timer);
        return;
    }
    uint16_t cntr = str71x_tim_get_cntr(t);
    uint32_t next_ticks = 0x10000U - cntr;

    if (t->ocar != cntr) {
        uint32_t d = (uint16_t)(t->ocar - cntr);
        if (d > 0 && d < next_ticks) {
            next_ticks = d;
        }
    }
    if (t->ocbr != cntr) {
        uint32_t d = (uint16_t)(t->ocbr - cntr);
        if (d > 0 && d < next_ticks) {
            next_ticks = d;
        }
    }
    if (next_ticks == 0) {
        next_ticks = 0x10000U;
    }
    uint64_t period_ns = str71x_pclk2_step_ns(s) * ((t->cr2 & 0x00FFU) + 1U);
    int64_t now_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    timer_mod_ns(t->timer, now_ns + (int64_t)(next_ticks * period_ns));
}

static void G_GNUC_UNUSED str71x_tim_capture_input(STR71xTIMState *t, int ch, uint16_t val)
{
    STR71xSoCState *s = t->soc;
    if (!(t->cr1 & 0x8000U) || (s->apb2_ckdis & str71x_tim_ck_bits[t->index])) {
        return;
    }
    bool pwmi_en = (t->cr1 & (1U << 14)) != 0;
    if (ch == 0) {
        if (!pwmi_en && !(t->cr2 & (1U << 15))) { /* IC1IE / capture A enable */
            return;
        }
        t->icar = val;
        t->sr |= (1U << 15); /* ICFA */
        if (t->cr2 & (1U << 15)) {
            str71x_eic_raise(s, str71x_tim_irqs[t->index]);
        }
    } else if (ch == 1) {
        if (!pwmi_en && !(t->cr2 & (1U << 12))) { /* IC2IE / capture B enable */
            return;
        }
        t->icbr = val;
        t->sr |= (1U << 12); /* ICFB */
        if (t->cr2 & (1U << 12)) {
            str71x_eic_raise(s, str71x_tim_irqs[t->index]);
        }
    }
}

static void str71x_tim_tick(void *opaque)
{
    STR71xTIMState *t = opaque;
    STR71xSoCState *s = t->soc;
    int64_t now_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int64_t elapsed_ns = now_ns - t->epoch_ns;
    uint64_t period_ns = str71x_pclk2_step_ns(s) * ((t->cr2 & 0x00FFU) + 1U);
    uint64_t ticks = (elapsed_ns > 0) ? ((uint64_t)elapsed_ns / period_ns) : 0;
    uint16_t prev = t->epoch_val;
    uint16_t cntr = (uint16_t)((prev + ticks) & 0xFFFFU);
    uint64_t dist_a = (uint16_t)(t->ocar - prev);
    uint64_t dist_b = (uint16_t)(t->ocbr - prev);
    if (dist_a == 0) { dist_a = 0x10000ULL; }
    if (dist_b == 0) { dist_b = 0x10000ULL; }

    if (!(t->cr1 & 0x0010U)) { /* Suppress OCFA/OCFB in PWM mode */
        if (ticks > 0 && dist_a <= ticks) {
            t->sr |= (1U << 14); /* OCFA */
            if (t->cr2 & (1U << 14)) { /* OC1IE */
                str71x_eic_raise(s, str71x_tim_irqs[t->index]);
                if (t->index == 0) {
                    str71x_eic_raise(s, STR71X_IRQ_T0OC1);
                }
            }
        }
        if (ticks > 0 && dist_b <= ticks) {
            t->sr |= (1U << 11); /* OCFB */
            if (t->cr2 & (1U << 11)) { /* OC2IE (RM0002 bit 11) */
                str71x_eic_raise(s, str71x_tim_irqs[t->index]);
                if (t->index == 0) {
                    str71x_eic_raise(s, STR71X_IRQ_T0OC2);
                }
            }
        }
    }
    if ((t->cr1 & 0x0030U) && ticks > 0 && dist_b <= ticks) {
        /* PWM (bit 4) or OPM (bit 5): OCBR match restarts CNTR to 0xFFFC */
        uint64_t period_ticks = (uint16_t)(t->ocbr - 0xFFFCU);
        if (period_ticks == 0) {
            period_ticks = 0x10000ULL;
        }
        uint64_t rem = (ticks - dist_b) % period_ticks;
        cntr = (uint16_t)((0xFFFCU + rem) & 0xFFFFU);
    } else if ((uint64_t)prev + ticks >= 0x10000ULL) {
        t->sr |= (1U << 13); /* TOF */
        if (t->cr2 & (1U << 13)) { /* TOIE */
            str71x_eic_raise(s, str71x_tim_irqs[t->index]);
            if (t->index == 0) {
                str71x_eic_raise(s, STR71X_IRQ_T0TOI);
            }
        }
    }
    t->epoch_val = cntr;
    t->epoch_ns += (int64_t)(ticks * period_ns);
    str71x_tim_reschedule(t);
}

static uint64_t str71x_tim_read(STR71xSoCState *s, int idx, hwaddr toff, unsigned size)
{
    STR71xTIMState *t = &s->tim[idx];
    switch (toff & ~3U) {
    case 0x00: return str71x_reg16_read(t->icar, toff, size);
    case 0x04: return str71x_reg16_read(t->icbr, toff, size);
    case 0x08: return str71x_reg16_read(t->ocar, toff, size);
    case 0x0C: return str71x_reg16_read(t->ocbr, toff, size);
    case 0x10: return str71x_reg16_read(str71x_tim_get_cntr(t), toff, size);
    case 0x14: return str71x_reg16_read(t->cr1, toff, size);
    case 0x18: return str71x_reg16_read(t->cr2, toff, size);
    case 0x1C: return str71x_reg16_read(t->sr, toff, size);
    default:   return 0;
    }
}

static void str71x_tim_write(STR71xSoCState *s, int idx, hwaddr toff, uint64_t val64, unsigned size)
{
    if (s->apb2_ckdis & str71x_tim_ck_bits[idx]) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "STR710 TIM%d: MMIO write discarded while clock-gated (APB2_CKDIS=0x%08x)\n",
                      idx, s->apb2_ckdis);
        return;
    }

    STR71xTIMState *t = &s->tim[idx];
    switch (toff & ~3U) {
    case 0x08:
        t->ocar = str71x_reg16_merge(t->ocar, val64, toff, size);
        str71x_tim_reschedule(t);
        break;
    case 0x0C:
        t->ocbr = str71x_reg16_merge(t->ocbr, val64, toff, size);
        str71x_tim_reschedule(t);
        break;
    case 0x10: /* Writing CNTR resets counter to 0xFFFC */
        if (!(toff & 2U)) {
            t->epoch_val = 0xFFFC;
            t->epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            str71x_tim_reschedule(t);
        }
        break;
    case 0x14:
        t->epoch_val = str71x_tim_get_cntr(t);
        t->epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        t->cr1 = str71x_reg16_merge(t->cr1, val64, toff, size) & 0xCFFFU;
        str71x_tim_reschedule(t);
        break;
    case 0x18:
        t->epoch_val = str71x_tim_get_cntr(t);
        t->epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        t->cr2 = str71x_reg16_merge(t->cr2, val64, toff, size) & 0xF8FFU;
        str71x_tim_reschedule(t);
        if (t->sr & t->cr2 & ((1U << 14) | (1U << 11) | (1U << 13))) {
            str71x_eic_raise(s, str71x_tim_irqs[idx]);
            if (idx == 0) {
                if (t->sr & t->cr2 & (1U << 13)) {
                    str71x_eic_raise(s, STR71X_IRQ_T0TOI);
                }
                if (t->sr & t->cr2 & (1U << 14)) {
                    str71x_eic_raise(s, STR71X_IRQ_T0OC1);
                }
                if (t->sr & t->cr2 & (1U << 11)) {
                    str71x_eic_raise(s, STR71X_IRQ_T0OC2);
                }
            }
        }
        break;
    case 0x1C: /* rc_w0 */
        t->sr &= str71x_reg16_merge(0xFFFF, val64, toff, size);
        if (idx == 0) {
            if (!(t->sr & t->cr2 & (1U << 13))) {
                s->eic_ipr &= ~(1U << STR71X_IRQ_T0TOI);
            }
            if (!(t->sr & t->cr2 & (1U << 14))) {
                s->eic_ipr &= ~(1U << STR71X_IRQ_T0OC1);
            }
            if (!(t->sr & t->cr2 & (1U << 11))) {
                s->eic_ipr &= ~(1U << STR71X_IRQ_T0OC2);
            }
        }
        if (!(t->sr & t->cr2 & ((1U << 14) | (1U << 11) | (1U << 13)))) {
            s->eic_ipr &= ~(1U << str71x_tim_irqs[idx]);
        }
        str71x_update_irq(s);
        break;
    default:
        break;
    }
}

static uint64_t str71x_ioport_read(STR71xSoCState *s, int idx, hwaddr poff)
{
    STR71xIOPortState *p = &s->ioport[idx];
    switch (poff) {
    case 0x00: return p->pc0;
    case 0x04: return p->pc1;
    case 0x08: return p->pc2;
    case 0x0C:
        /*
         * In weak pull-up/pull-down input mode (PC2=0, PC1=1, PC0=0),
         * PD readback reflects the resulting pin state (pull-up=1, pull-down=0).
         */
        return p->pd & 0x0000FFFFU;
    default:   return 0;
    }
}

static void str71x_ioport_write(STR71xSoCState *s, int idx, hwaddr poff, uint32_t val32)
{
    if (s->apb2_ckdis & str71x_ioport_ck_bits[idx]) {
        return;
    }
    STR71xIOPortState *p = &s->ioport[idx];
    switch (poff) {
    case 0x00: p->pc0 = val32 & 0x0000FFFFU; break;
    case 0x04: p->pc1 = val32 & 0x0000FFFFU; break;
    case 0x08: p->pc2 = val32 & 0x0000FFFFU; break;
    case 0x0C:
        p->pd = val32 & 0x0000FFFFU;
        break;
    default: break;
    }
}

/* ========================================================================== */
/* ADC12 Helpers (Signed 12-bit Two's Complement & Round-Robin Timer)         */
/* ========================================================================== */

static uint16_t str71x_adc_mv_to_raw(int mv)
{
    /* STR710 ADC12: 12-bit signed two's-complement in bits [15:4]
     * 0V = 0x8000 (-2048 << 4), 1.25V = 0x0000 (0), 2.5V = 0x7FF0 (+2047 << 4)
     */
    int32_t raw = ((mv - 1250) * 2048) / 1250;
    if (raw < -2048) {
        raw = -2048;
    } else if (raw > 2047) {
        raw = 2047;
    }
    return (uint16_t)((raw & 0x0FFF) << 4);
}

static uint64_t str71x_adc_sample_ns(STR71xSoCState *s)
{
    /* fMod = PCLK2 / (2 * PRESC); guard PRESC == 0 */
    uint64_t presc = s->adc_cpr & 0x0FFFU;
    if (presc == 0) {
        presc = 1;
    }
    /* RM0002 §14.3: AXT=1 single-channel (2048 cycles/sample); AXT=0 round-robin (512 cycles/channel) */
    uint64_t mod_cycles = (s->adc_csr & 0x0040U) ? 2048ULL : 512ULL;
    return str71x_pclk2_step_ns(s) * 2ULL * presc * mod_cycles;
}

static void str71x_adc_update_irq(STR71xSoCState *s)
{
    uint8_t da = s->adc_csr & 0x000FU;
    uint8_t ie = (s->adc_csr >> 8) & 0x000FU;

    /* RM0002 §14.3.6: ADC_EN powers only the analog front end; the digital interrupt
     * stays governed by DA&IE (Renode parity). No IE-independent raise. */
    if ((da & ie) != 0) {
        str71x_eic_raise(s, STR71X_IRQ_ADC);
    } else {
        s->eic_ipr &= ~(1U << STR71X_IRQ_ADC);
        str71x_update_irq(s);
    }
}

static void str71x_adc_reschedule(STR71xSoCState *s)
{
    if (!s->adc_timer) {
        return;
    }
    if (!(s->bootcr & (1U << 5)) || (s->apb2_ckdis & STR71X_APB2_CK_ADC)) {
        timer_del(s->adc_timer);
        return;
    }
    timer_mod_ns(s->adc_timer,
                 qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + (int64_t)str71x_adc_sample_ns(s));
}

static void str71x_adc_tick(void *opaque)
{
    STR71xSoCState *s = STR71X_SOC(opaque);
    if (!(s->bootcr & (1U << 5)) || (s->apb2_ckdis & STR71X_APB2_CK_ADC)) {
        return;
    }

    uint8_t ch;
    if (s->adc_csr & 0x0040U) { /* AXT=1: single-channel addressing (RM0002 §14.4.1) */
        ch = (s->adc_csr >> 4) & 3U;
    } else { /* AXT=0: round-robin addressing */
        ch = s->adc_rr_ch & 3U;
        s->adc_rr_ch = (ch + 1U) & 3U;
    }

    switch (ch) {
    case 0:
        s->adc_data0 = str71x_adc_mv_to_raw(1250); /* 0x0000 */
        break;
    case 1:
        s->adc_data1 = str71x_adc_mv_to_raw(1875); /* 0x4000 */
        break;
    case 2:
        s->adc_data2 = str71x_adc_mv_to_raw(625);  /* 0xC000 */
        break;
    case 3:
    default:
        s->adc_data3 = str71x_adc_mv_to_raw(2500); /* 0x7FF0 */
        break;
    }

    uint16_t da_bit = (uint16_t)(1U << ch);
    if (s->adc_csr & da_bit) {
        s->adc_csr |= 0x2000U; /* OR (bit 13): overrun when previous DAx was not cleared */
    }
    s->adc_csr |= da_bit;

    str71x_adc_update_irq(s);
    str71x_adc_reschedule(s);
}

/* ========================================================================== */
/* APB2 Bus Dispatcher (0xE0000000 - 0xE0010000)                              */
/* ========================================================================== */

static uint64_t str71x_apb2_read(void *opaque, hwaddr offset, unsigned size)
{
    STR71xSoCState *s = opaque;

    if (offset == 0x10) return s->apb2_ckdis;
    if (offset == 0x14) return s->apb2_swres;

    /* XTI @ 0x1000 (RM0002: SR=0x1C, CTRL=0x24, MRH=0x28, MRL=0x2C, TRH=0x30, TRL=0x34, PRH=0x38, PRL=0x3C) */
    if (offset >= 0x1000 && offset < 0x2000) {
        hwaddr xoff = offset - 0x1000;
        if (xoff == 0x1C) return s->xti_sr | ((s->xti_pr & s->xti_mr) ? 0x01U : 0x00U);
        if (xoff == 0x24) return s->xti_ctrl;
        if (xoff == 0x28) return (s->xti_mr >> 8) & 0xFFU;
        if (xoff == 0x2C) return s->xti_mr & 0xFFU;
        if (xoff == 0x30) return (s->xti_tr >> 8) & 0xFFU;
        if (xoff == 0x34) return s->xti_tr & 0xFFU;
        if (xoff == 0x38) return (s->xti_pr >> 8) & 0xFFU;
        if (xoff == 0x3C) return s->xti_pr & 0xFFU;
        return 0;
    }

    /* IOPORT0..2 @ 0x3000..0x5FFF */
    if (offset >= 0x3000 && offset < 0x6000) {
        int idx = (offset - 0x3000) / 0x1000;
        return str71x_ioport_read(s, idx, offset & 0xFFFU);
    }

    /* ADC12 @ 0x7000. ADC_EN (BOOTCR bit 5) powers only the analog front end
     * (RM0002 §14.3.6), so the digital registers stay readable while it is off. */
    if (offset >= 0x7000 && offset < 0x8000) {
        hwaddr aoff = offset - 0x7000;
        hwaddr reg = aoff & ~3U;
        if (reg == 0x00) {
            return str71x_reg16_read(s->adc_data0, aoff, size);
        }
        if (reg == 0x08) {
            return str71x_reg16_read(s->adc_data1, aoff, size);
        }
        if (reg == 0x10) {
            return str71x_reg16_read(s->adc_data2, aoff, size);
        }
        if (reg == 0x18) {
            return str71x_reg16_read(s->adc_data3, aoff, size);
        }
        if (reg == 0x20) return str71x_reg16_read(s->adc_csr, aoff, size);
        if (reg == 0x30) return 0; /* ADC_CPR is write-only */
        return 0;
    }

    /* CKOUT @ 0x8000 */
    if (offset >= 0x8000 && offset < 0x9000) {
        hwaddr coff = offset - 0x8000;
        return ((coff & ~3U) == 0x00) ? str71x_reg32_read(s->ckout_ctrl, coff, size) : 0;
    }

    /* TIM0..3 @ 0x9000..0xCFFF */
    if (offset >= 0x9000 && offset < 0xD000) {
        int idx = (offset - 0x9000) / 0x1000;
        return str71x_tim_read(s, idx, offset & 0xFFFU, size);
    }

    /* RTC @ 0xD000 */
    if (offset >= 0xD000 && offset < 0xE000) {
        hwaddr roff = offset - 0xD000;
        if (roff == 0x00) return s->rtc_crh;
        if (roff == 0x04) return s->rtc_crl | 0x0020;
        if (roff == 0x08) return s->rtc_prlh;
        if (roff == 0x0C) return s->rtc_prll;
        if (roff == 0x10) return s->rtc_divh;
        if (roff == 0x14) return s->rtc_divl;
        if (roff == 0x18) return (uint16_t)(str71x_rtc_get_cnt(s) >> 16);
        if (roff == 0x1C) return (uint16_t)(str71x_rtc_get_cnt(s) & 0xFFFF);
        if (roff == 0x20) return s->rtc_alrh;
        if (roff == 0x24) return s->rtc_alrl;
        return 0;
    }

    /* WDG @ 0xE000 */
    if (offset >= 0xE000 && offset < 0xF000) {
        hwaddr woff = offset - 0xE000;
        if (woff == 0x00) return s->wdg_cr;
        if (woff == 0x04) return s->wdg_pr;
        if (woff == 0x08) return s->wdg_vr;
        if (woff == 0x0C) {
            if (s->wdg_cr & 0x0003) {
                return str71x_wdg_get_cnt(s);
            }
            return s->wdg_cnt;
        }
        if (woff == 0x10) return s->wdg_sr;
        if (woff == 0x14) return s->wdg_mr;
        if (woff == 0x18) return 0; /* WDG_KR is write-only */
        return 0;
    }

    /* EIC @ 0xF800 */
    if (offset >= 0xF800 && offset < 0x10000) {
        hwaddr eoff = offset - 0xF800;
        hwaddr reg = eoff & ~3U;
        if (reg == 0x00) return str71x_reg32_read(s->eic_icr, eoff, size);
        if (reg == 0x04) return str71x_reg32_read(s->eic_cicr, eoff, size);
        if (reg == 0x08) return str71x_reg32_read(s->eic_cipr, eoff, size);
        if (reg == 0x18) {
            if ((eoff & 3U) == 0) {
                int best_ch = -1;
                uint8_t best_prio = 0;
                uint8_t cur_prio = s->eic_cipr & 0x0F;
                str71x_eic_best_irq(s, &best_ch, &best_prio);
                s->ivr_read_since_pending = true;
                if ((s->eic_icr & 0x0001U) && best_ch >= 0 && best_prio > cur_prio) {
                    if (s->eic_sp < 16) {
                        s->eic_prio_stack[s->eic_sp] = cur_prio;
                        s->eic_cicr_stack[s->eic_sp] = (uint8_t)s->eic_cicr;
                        s->eic_sp++;
                    }
                    s->eic_cicr = (uint32_t)best_ch;
                    s->eic_cipr = (uint32_t)best_prio;
                    uint16_t offset_val = (s->eic_sir[best_ch] >> 16) & 0xFFFF;
                    s->eic_ivr = (s->eic_ivr & 0xFFFF0000) | offset_val;
                }
                str71x_update_irq(s);
            }
            return str71x_reg32_read(s->eic_ivr, eoff, size);
        }
        if (reg == 0x1C) return str71x_reg32_read(s->eic_fir, eoff, size);
        if (reg == 0x20) return str71x_reg32_read(s->eic_ier, eoff, size);
        if (reg == 0x40) return str71x_reg32_read(s->eic_ipr, eoff, size);
        if (eoff >= 0x60 && eoff <= 0xDF) {
            int ch = (eoff - 0x60) / 4;
            if (ch < STR71X_NUM_EIC_IRQS) return str71x_reg32_read(s->eic_sir[ch], eoff, size);
        }
        return 0;
    }

    return 0;
}

static void str71x_apb2_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    STR71xSoCState *s = opaque;
    uint32_t val32 = (uint32_t)value;

    if (offset == 0x10) { /* APB2_CKDIS */
        uint32_t old_ckdis = s->apb2_ckdis;
        for (int i = 0; i < STR71X_NUM_TIM; i++) {
            uint32_t bit = str71x_tim_ck_bits[i];
            if ((old_ckdis ^ val32) & bit) {
                if (val32 & bit) {
                    s->tim[i].epoch_val = str71x_tim_get_cntr(&s->tim[i]);
                    s->tim[i].epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                }
            }
        }
        s->apb2_ckdis = val32;
        if ((old_ckdis ^ val32) & STR71X_APB2_CK_ADC) {
            str71x_adc_update_irq(s);
            str71x_adc_reschedule(s);
        }
        for (int i = 0; i < STR71X_NUM_TIM; i++) {
            uint32_t bit = str71x_tim_ck_bits[i];
            if ((old_ckdis ^ val32) & bit) {
                if (val32 & bit) {
                    timer_del(s->tim[i].timer);
                } else {
                    s->tim[i].epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                    str71x_tim_reschedule(&s->tim[i]);
                }
            }
        }
        return;
    }

    if (offset == 0x14) { /* APB2_SWRES */
        s->apb2_swres = val32;
        if (val32 & STR71X_APB2_CK_XTI) {
            str71x_xti_reset(s);
        }
        for (int i = 0; i < STR71X_NUM_IOPORT; i++) {
            if (val32 & str71x_ioport_ck_bits[i]) str71x_ioport_reset(&s->ioport[i], i);
        }
        if (val32 & STR71X_APB2_CK_ADC) {
            str71x_adc_reset(s);
        }
        if (val32 & (1U << 7)) { /* CKOUT */
            s->ckout_ctrl = 0;
        }
        for (int i = 0; i < STR71X_NUM_TIM; i++) {
            if (val32 & str71x_tim_ck_bits[i]) str71x_tim_reset(&s->tim[i]);
        }
        if (val32 & STR71X_APB2_CK_RTC) {
            str71x_rtc_reset(s);
        }
        if (val32 & STR71X_APB2_CK_EIC) {
            str71x_eic_reset(s);
        }
        return;
    }

    /* XTI @ 0x1000 */
    if (offset >= 0x1000 && offset < 0x2000) {
        if (s->apb2_ckdis & STR71X_APB2_CK_XTI) return;
        hwaddr xoff = offset - 0x1000;
        if (xoff == 0x1C) {
            s->xti_sr = (uint8_t)val32;
            if (val32 & 0xFF) str71x_eic_raise(s, STR71X_IRQ_XTI);
        } else if (xoff == 0x24) {
            bool stop_bit = (val32 & 0x04U) != 0;
            if (s->xti_stop_seq == 0 && stop_bit) {
                s->xti_stop_seq = 1;
            } else if (s->xti_stop_seq == 1 && !stop_bit) {
                s->xti_stop_seq = 2;
            } else if (s->xti_stop_seq == 2 && stop_bit) {
                /* XTI_CTRL bit 2 1-0-1 STOP sequence completed */
                s->xti_stop_seq = 0;
                if ((s->xti_pr & s->xti_mr) && (val32 & 0x02U)) {
                    s->xti_sr |= 0x01U;
                    str71x_eic_raise(s, STR71X_IRQ_XTI);
                }
            } else {
                s->xti_stop_seq = stop_bit ? 1 : 0;
            }
            s->xti_ctrl = (uint8_t)(val32 & 0x07U);
            if ((s->xti_ctrl & 0x02U) && (s->xti_pr & s->xti_mr)) {
                str71x_eic_raise(s, STR71X_IRQ_XTI);
            }
        } else if (xoff == 0x28) {
            s->xti_mr = (s->xti_mr & 0x00FFU) | ((uint16_t)(val32 & 0xFFU) << 8);
        } else if (xoff == 0x2C) {
            s->xti_mr = (s->xti_mr & 0xFF00U) | (uint16_t)(val32 & 0xFFU);
        } else if (xoff == 0x30) {
            s->xti_tr = (s->xti_tr & 0x00FFU) | ((uint16_t)(val32 & 0xFFU) << 8);
        } else if (xoff == 0x34) {
            s->xti_tr = (s->xti_tr & 0xFF00U) | (uint16_t)(val32 & 0xFFU);
        } else if (xoff == 0x38) {
            s->xti_pr &= ((uint16_t)(val32 & 0xFFU) << 8) | 0x00FFU;
        } else if (xoff == 0x3C) {
            s->xti_pr &= (uint16_t)(val32 & 0xFFU) | 0xFF00U;
        }
        return;
    }

    /* IOPORT0..2 @ 0x3000..0x5FFF */
    if (offset >= 0x3000 && offset < 0x6000) {
        int idx = (offset - 0x3000) / 0x1000;
        str71x_ioport_write(s, idx, offset & 0xFFFU, val32);
        return;
    }

    /* ADC12 @ 0x7000: only APB2 clock gating discards MMIO writes; ADC_EN gates conversions */
    if (offset >= 0x7000 && offset < 0x8000) {
        if (s->apb2_ckdis & STR71X_APB2_CK_ADC) {
            return;
        }
        hwaddr aoff = offset - 0x7000;
        hwaddr reg = aoff & ~3U;
        if (reg == 0x20) {
            uint16_t next = str71x_reg16_merge(s->adc_csr, value, aoff, size);
            /* DA[3:0] (bits 3:0) and OR (bit 13) are rc_w0; A[1:0], AXT, IE[3:0] are R/W */
            uint16_t flags = s->adc_csr & next & 0x200FU;
            uint16_t ctrl = next & 0x0F70U;
            s->adc_csr = flags | ctrl;
            str71x_adc_update_irq(s);
            str71x_adc_reschedule(s);
        } else if (reg == 0x30) {
            s->adc_cpr = str71x_reg16_merge(s->adc_cpr, value, aoff, size) & 0x0FFFU;
            str71x_adc_reschedule(s);
        }
        return;
    }

    /* CKOUT @ 0x8000 */
    if (offset >= 0x8000 && offset < 0x9000) {
        hwaddr coff = offset - 0x8000;
        if ((coff & ~3U) == 0x00) {
            s->ckout_ctrl = str71x_reg32_merge(s->ckout_ctrl, value, coff, size);
        }
        return;
    }

    /* TIM0..3 @ 0x9000..0xCFFF */
    if (offset >= 0x9000 && offset < 0xD000) {
        int idx = (offset - 0x9000) / 0x1000;
        str71x_tim_write(s, idx, offset & 0xFFFU, value, size);
        return;
    }

    /* RTC @ 0xD000 */
    if (offset >= 0xD000 && offset < 0xE000) {
        if (s->apb2_ckdis & STR71X_APB2_CK_RTC) return;
        hwaddr roff = offset - 0xD000;
        if (roff == 0x00) { s->rtc_crh = (uint16_t)val32; return; }
        if (roff == 0x04) {
            /* CRL: bits [2:0] rc_w0 (SECF/ALRF/OWF), bit 3 RSF, bit 4 CNF (R/W), bit 5 RTOFF (RO=1) */
            uint16_t rc_w0 = s->rtc_crl & (uint16_t)(val32 & 0x0007U);
            uint16_t cnf = (uint16_t)(val32 & 0x0010U);
            bool leaving_cnf = (s->rtc_crl & 0x0010U) && !cnf;
            uint16_t rsf = (leaving_cnf || !cnf) ? 0x0008U : (s->rtc_crl & (uint16_t)(val32 & 0x0008U));
            s->rtc_crl = rc_w0 | rsf | cnf | 0x0020U;
            if (leaving_cnf) {
                str71x_rtc_check_alarm(s);
            }
            return;
        }
        if (!(s->rtc_crl & 0x0010U)) {
            /* Writes to PRL/CNT/ALR require CNF=1 in RTC_CRL */
            qemu_log_mask(LOG_GUEST_ERROR,
                          "STR710 RTC: write to offset 0x%02x ignored while CNF=0\n",
                          (unsigned)roff);
            return;
        }
        if (roff == 0x08 || roff == 0x0C) {
            s->rtc_epoch_cnt = str71x_rtc_get_cnt(s);
            s->rtc_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            if (roff == 0x08) s->rtc_prlh = (uint16_t)(val32 & 0x000FU);
            else s->rtc_prll = (uint16_t)val32;
            str71x_rtc_check_alarm(s);
            return;
        }
        if (roff == 0x18) {
            uint32_t cur = str71x_rtc_get_cnt(s);
            s->rtc_cnth = (uint16_t)val32;
            s->rtc_epoch_cnt = ((uint32_t)val32 << 16) | (cur & 0xFFFF);
            s->rtc_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            str71x_rtc_check_alarm(s);
            return;
        }
        if (roff == 0x1C) {
            uint32_t cur = str71x_rtc_get_cnt(s);
            s->rtc_cntl = (uint16_t)val32;
            s->rtc_epoch_cnt = (cur & 0xFFFF0000) | (val32 & 0xFFFF);
            s->rtc_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            str71x_rtc_check_alarm(s);
            return;
        }
        if (roff == 0x20) { s->rtc_alrh = (uint16_t)val32; str71x_rtc_check_alarm(s); return; }
        if (roff == 0x24) { s->rtc_alrl = (uint16_t)val32; str71x_rtc_check_alarm(s); return; }
        return;
    }

    /* WDG @ 0xE000 */
    if (offset >= 0xE000 && offset < 0xF000) {
        hwaddr woff = offset - 0xE000;
        if (woff == 0x00) {
            bool was_running = (s->wdg_cr & 0x0003U) != 0;
            uint16_t snap_cnt = was_running ? str71x_wdg_get_cnt(s) : s->wdg_cnt;
            uint16_t sticky_we = s->wdg_cr & 0x0001U;
            /* WDG_CR.EE (bit 2: PCLK vs 32kHz) is write-protected when WE=1 */
            uint16_t ee_bit = sticky_we ? (s->wdg_cr & 0x0004U) : (uint16_t)(val32 & 0x0004U);
            uint16_t new_cr = (uint16_t)((val32 & 0x0003U) | sticky_we | ee_bit);
            s->wdg_cr = new_cr;
            if (!was_running && (new_cr & 0x0003U)) {
                s->wdg_cnt = s->wdg_vr;
                if (s->wdg_timer) {
                    uint64_t step_ns = str71x_wdg_step_ns(s);
                    s->wdg_epoch_cnt = s->wdg_cnt;
                    s->wdg_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                    timer_mod_ns(s->wdg_timer, s->wdg_epoch_ns + (int64_t)(s->wdg_cnt * step_ns));
                }
            } else if (!(new_cr & 0x0003U) && s->wdg_timer) {
                s->wdg_cnt = snap_cnt;
                timer_del(s->wdg_timer);
            }
        } else if (woff == 0x04) {
            if (s->wdg_cr & 0x0003U) {
                s->wdg_cnt = str71x_wdg_get_cnt(s);
            }
            s->wdg_pr = (uint16_t)(val32 & 0x00FFU);
            if ((s->wdg_cr & 0x0003U) && s->wdg_timer) {
                uint64_t step_ns = str71x_wdg_step_ns(s);
                s->wdg_epoch_cnt = s->wdg_cnt;
                s->wdg_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                timer_mod_ns(s->wdg_timer, s->wdg_epoch_ns + (int64_t)(s->wdg_cnt * step_ns));
            }
        } else if (woff == 0x08) {
            s->wdg_vr = (uint16_t)val32;
            s->wdg_cnt = (uint16_t)val32;
            s->wdg_epoch_cnt = (uint16_t)val32;
            s->wdg_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            if ((s->wdg_cr & 0x0003U) && s->wdg_timer) {
                uint64_t step_ns = str71x_wdg_step_ns(s);
                timer_mod_ns(s->wdg_timer, s->wdg_epoch_ns + (int64_t)(s->wdg_cnt * step_ns));
            }
        } else if (woff == 0x10) {
            s->wdg_sr &= (uint16_t)val32; /* rc_w0 */
            if (!(s->wdg_sr & 0x0001U)) {
                s->eic_ipr &= ~(1U << STR71X_IRQ_WDG);
                str71x_update_irq(s);
            }
        } else if (woff == 0x14) {
            s->wdg_mr = (uint16_t)val32;
        } else if (woff == 0x18) { /* WDOG_KR */
            uint16_t k = (uint16_t)val32;
            s->wdg_kr = k;
            if (!(s->wdg_cr & 0x0001U)) {
                s->wdg_armed = false;
            } else if (k == 0xA55A) {
                s->wdg_armed = true;
            } else if (k == 0x5AA5 && s->wdg_armed) {
                s->wdg_armed = false;
                s->wdg_cnt = s->wdg_vr;
                s->wdg_epoch_cnt = s->wdg_vr;
                s->wdg_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                if (s->wdg_timer) {
                    uint64_t step_ns = str71x_wdg_step_ns(s);
                    timer_mod_ns(s->wdg_timer, s->wdg_epoch_ns + (int64_t)(s->wdg_cnt * step_ns));
                }
            } else {
                s->wdg_armed = false;
            }
        }
        return;
    }

    /* EIC @ 0xF800 */
    if (offset >= 0xF800 && offset < 0x10000) {
        if (s->apb2_ckdis & STR71X_APB2_CK_EIC) {
            return;
        }
        hwaddr eoff = offset - 0xF800;
        hwaddr reg = eoff & ~3U;
        if (reg == 0x00) {
            s->eic_icr = str71x_reg32_merge(s->eic_icr, val32, eoff, size) & 0x0003U;
            str71x_update_irq(s);
            return;
        }
        if (reg == 0x08) {
            s->eic_cipr = str71x_reg32_merge(s->eic_cipr, val32, eoff, size) & 0x0F;
            if (s->eic_cipr == 0) {
                s->eic_sp = 0;
            }
            str71x_update_irq(s);
            return;
        }
        if (reg == 0x18) {
            uint32_t merged = str71x_reg32_merge(s->eic_ivr, val32, eoff, size);
            s->eic_ivr = (s->eic_ivr & 0xFFFFU) | (merged & 0xFFFF0000U);
            return;
        }
        if (reg == 0x1C) {
            /* FIE[1:0] = bits [1:0] (RW), FIP[1:0] = bits [3:2] (rc_w1) */
            uint32_t wval = str71x_reg32_merge(0, val32, eoff, size);
            if ((eoff & 3U) == 0) {
                s->eic_fir = (s->eic_fir & ~0x0003U) | (wval & 0x0003U);
                s->eic_fir &= ~(wval & 0x000CU);
                str71x_update_irq(s);
            }
            return;
        }
        if (reg == 0x20) {
            s->eic_ier = str71x_reg32_merge(s->eic_ier, val32, eoff, size);
            str71x_update_irq(s);
            return;
        }
        if (reg == 0x40) {
            uint32_t clr = str71x_reg32_merge(0, val32, eoff, size);
            s->eic_ipr &= ~clr;
            if ((s->eic_icr & 0x0001U) && s->eic_sp > 0 && (clr & (1U << (s->eic_cicr & 0x1FU)))) {
                s->eic_sp--;
                s->eic_cipr = s->eic_prio_stack[s->eic_sp];
                s->eic_cicr = s->eic_cicr_stack[s->eic_sp];
            }
            str71x_update_irq(s);
            return;
        }
        if (eoff >= 0x60 && eoff <= 0xDF) {
            int ch = (eoff - 0x60) / 4;
            if (ch < STR71X_NUM_EIC_IRQS) {
                s->eic_sir[ch] = str71x_reg32_merge(s->eic_sir[ch], val32, eoff, size) & 0xFFFF000FU;
                str71x_update_irq(s);
            }
            return;
        }
        return;
    }
}

static const MemoryRegionOps str71x_apb2_ops = {
    .read = str71x_apb2_read,
    .write = str71x_apb2_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

static uint64_t str71x_eic_alias_read(void *opaque, hwaddr offset, unsigned size)
{
    return str71x_apb2_read(opaque, 0xF800 + offset, size);
}

static void str71x_eic_alias_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    str71x_apb2_write(opaque, 0xF800 + offset, value, size);
}

static const MemoryRegionOps str71x_eic_alias_ops = {
    .read = str71x_eic_alias_read,
    .write = str71x_eic_alias_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

/* ========================================================================== */
/* UART Chardev Callbacks (UART0..3)                                          */
/* ========================================================================== */

static int str71x_uart_can_receive(void *opaque)
{
    STR71xUARTState *u = opaque;
    STR71xSoCState *s = u->soc;
    if ((s->apb1_ckdis & str71x_uart_ck_bits[u->index]) ||
        !(u->cr & 0x0080) || !(u->cr & 0x0100)) {
        return 0;
    }
    uint8_t cap = str71x_uart_fifo_cap(u);
    return (u->rx_count < cap) ? (int)(cap - u->rx_count) : 0;
}

static void str71x_uart_receive(void *opaque, const uint8_t *buf, int size)
{
    STR71xUARTState *u = opaque;
    STR71xSoCState *s = u->soc;
    if ((s->apb1_ckdis & str71x_uart_ck_bits[u->index]) ||
        !(u->cr & 0x0080) || !(u->cr & 0x0100)) {
        return;
    }
    for (int i = 0; i < size; i++) {
        str71x_uart_push_rx(u, buf[i]);
    }
    str71x_uart_update_irq(s, u->index);
}

/* ========================================================================== */
/* Bank 1 Data Flash Persistence & Power-Loss Fault Injection                 */
/* ========================================================================== */

static void str71x_persist_dflash(STR71xSoCState *s)
{
    if (!s->nvm_backing_path || !s->dflash_data) return;
    int fd = open(s->nvm_backing_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        ssize_t w = write(fd, s->dflash_data, 16384);
        (void)w;
        fsync(fd);
        close(fd);
    }
}

static void str71x_load_dflash(STR71xSoCState *s)
{
    if (!s->nvm_backing_path || !s->dflash_data) return;
    int fd = open(s->nvm_backing_path, O_RDONLY);
    if (fd >= 0) {
        ssize_t r = read(fd, s->dflash_data, 16384);
        (void)r;
        close(fd);
    }
}

static uint64_t str71x_flash_regs_read(void *opaque, hwaddr offset, unsigned size)
{
    STR71xSoCState *s = opaque;
    hwaddr reg = offset & ~3U;
    uint32_t val = 0;
    switch (reg) {
    case 0x00: val = s->flash_cr0; break;
    case 0x04: val = s->flash_cr1; break;
    case 0x08: val = s->flash_dr0; break;
    case 0x0C: val = s->flash_dr1; break;
    case 0x10: val = s->flash_ar; break;
    case 0x14: val = s->flash_er; break;
    case 0x18: val = s->flash_nvwpr0; break;
    case 0x1C: val = s->flash_nvwpr1; break;
    case 0x20: val = s->flash_nvapr0; break;
    case 0x24: val = s->flash_nvapr1; break;
    default:   return 0;
    }
    return str71x_reg32_read(val, offset, size);
}

static void str71x_flash_regs_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    STR71xSoCState *s = opaque;
    hwaddr reg = offset & ~3U;
    uint32_t cur = (uint32_t)str71x_flash_regs_read(opaque, reg, 4);
    uint32_t v = str71x_reg32_merge(cur, value, offset, size);
    switch (reg) {
    case 0x00:
        s->flash_cr0 = v & ~(1U << 31);
        if (v & (1U << 31)) {
            if (v & (1U << 27)) { /* SER: Sector Erase */
                if (s->flash_cr1 & (1U << 16)) { /* B1F0 (8KB @ 0x400C0000) */
                    memset(s->dflash_data, 0xFF, 8192);
                    memory_region_set_dirty(&s->dflash, 0, 8192);
                    str71x_persist_dflash(s);
                }
                if (s->flash_cr1 & (1U << 17)) { /* B1F1 (8KB @ 0x400C2000) */
                    memset(s->dflash_data + 8192, 0xFF, 8192);
                    memory_region_set_dirty(&s->dflash, 8192, 8192);
                    str71x_persist_dflash(s);
                }
                if (s->has_internal_flash && (s->flash_cr1 & 0xFFU)) {
                    uint8_t *mflash = memory_region_get_ram_ptr(&s->flash);
                    static const uint32_t sec_off[8] = {
                        0x00000, 0x02000, 0x04000, 0x06000,
                        0x08000, 0x10000, 0x20000, 0x30000
                    };
                    static const uint32_t sec_len[8] = {
                        0x02000, 0x02000, 0x02000, 0x02000,
                        0x08000, 0x10000, 0x10000, 0x10000
                    };
                    for (int sec = 0; sec < 8; sec++) {
                        if (s->flash_cr1 & (1U << sec)) {
                            memset(mflash + sec_off[sec], 0xFF, sec_len[sec]);
                            memory_region_set_dirty(&s->flash, sec_off[sec], sec_len[sec]);
                        }
                    }
                }
            } else if (v & (1U << 29)) { /* WPG: Single-word (4B) NOR 1->0 program */
                uint32_t addr = s->flash_ar;
                if (addr & 3U) {
                    s->flash_er |= (1U << 7) | (1U << 0); /* SEQER | ERR */
                } else if (addr >= 0x400C0000 && addr < 0x400C4000) {
                    uint32_t phr = addr - 0x400C0000;
                    uint8_t buf[4];
                    stl_le_p(buf, s->flash_dr0);
                    for (unsigned i = 0; i < 4U; i++) {
                        s->dflash_data[phr + i] &= buf[i];
                    }
                    memory_region_set_dirty(&s->dflash, phr, 4);
                    str71x_persist_dflash(s);
                } else if (s->has_internal_flash && addr >= 0x40000000 && addr < 0x40040000) {
                    uint32_t phr = addr - 0x40000000;
                    uint8_t *mflash = memory_region_get_ram_ptr(&s->flash);
                    uint8_t buf[4];
                    stl_le_p(buf, s->flash_dr0);
                    for (unsigned i = 0; i < 4U; i++) {
                        mflash[phr + i] &= buf[i];
                    }
                    memory_region_set_dirty(&s->flash, phr, 4);
                }
            } else if (v & (1U << 28)) { /* DWPG: Double-word (8B) NOR 1->0 program */
                uint32_t addr = s->flash_ar;
                if (addr & 7U) {
                    s->flash_er |= (1U << 7) | (1U << 0); /* SEQER | ERR */
                } else if (addr >= 0x400C0000 && addr < 0x400C4000) {
                    uint32_t phr = addr - 0x400C0000;
                    uint8_t buf[8];
                    stl_le_p(&buf[0], s->flash_dr0);
                    stl_le_p(&buf[4], s->flash_dr1);
                    s->nvm_write_op_count++;
                    if (s->nvm_fault_write_n > 0 && s->nvm_write_op_count == s->nvm_fault_write_n) {
                        uint32_t tear_len = s->nvm_fault_tear_bytes;
                        if (tear_len == 0 || tear_len >= 8U) tear_len = 4U;
                        for (unsigned i = 0; i < tear_len; i++) {
                            s->dflash_data[phr + i] &= buf[i];
                        }
                        memory_region_set_dirty(&s->dflash, phr, tear_len);
                        str71x_persist_dflash(s);
                        fprintf(stderr, "[STR710-POWER-CUT] Injected torn write at DFLASH 0x%08x (%u/8 bytes) on write #%u\n",
                                0x400C0000U + phr, tear_len, s->nvm_write_op_count);
                        fflush(stderr);
                        _exit(0);
                    }
                    for (unsigned i = 0; i < 8U; i++) {
                        s->dflash_data[phr + i] &= buf[i];
                    }
                    memory_region_set_dirty(&s->dflash, phr, 8);
                    str71x_persist_dflash(s);
                } else if (s->has_internal_flash && addr >= 0x40000000 && addr < 0x40040000) {
                    uint32_t phr = addr - 0x40000000;
                    uint8_t *mflash = memory_region_get_ram_ptr(&s->flash);
                    uint8_t buf[8];
                    stl_le_p(&buf[0], s->flash_dr0);
                    stl_le_p(&buf[4], s->flash_dr1);
                    for (unsigned i = 0; i < 8U; i++) {
                        mflash[phr + i] &= buf[i];
                    }
                    memory_region_set_dirty(&s->flash, phr, 8);
                }
            }
            if (s->flash_cr0 & (1U << 20)) { /* INTM: End-of-operation IRQ */
                str71x_eic_raise(s, STR71X_IRQ_FLASH);
            }
        }
        break;
    case 0x04: s->flash_cr1 = v; break;
    case 0x08: s->flash_dr0 = v; break;
    case 0x0C: s->flash_dr1 = v; break;
    case 0x10: s->flash_ar = v; break;
    case 0x14: s->flash_er &= ~v; break;
    case 0x18: s->flash_nvwpr0 = v; break;
    case 0x1C: s->flash_nvwpr1 = v; break;
    case 0x20: s->flash_nvapr0 = v; break;
    case 0x24: s->flash_nvapr1 = v; break;
    default: break;
    }
}

static uint64_t str71x_emi_read(void *opaque, hwaddr offset, unsigned size)
{
    STR71xSoCState *s = opaque;
    hwaddr reg = offset & ~3U;
    if (reg <= 0x0C) {
        return str71x_reg16_read(s->emi_bcon[reg >> 2], offset, size);
    }
    return 0;
}

static void str71x_emi_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    STR71xSoCState *s = opaque;
    hwaddr reg = offset & ~3U;
    if (reg <= 0x0C) {
        s->emi_bcon[reg >> 2] = str71x_reg16_merge(s->emi_bcon[reg >> 2], value, offset, size) & 0x803FU;
        str71x_emi_update_banks(s);
    }
}

static const MemoryRegionOps str71x_emi_ops = {
    .read = str71x_emi_read,
    .write = str71x_emi_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

static uint64_t str71x_emi_bank_read(void *opaque, hwaddr offset, unsigned size)
{
    MemoryRegion *mr = opaque;
    STR71xSoCState *s = STR71X_SOC(memory_region_owner(mr));
    int bank = (int)(mr - s->emi_bank_iomem) + 1;
    uint16_t bcon = s->emi_bcon[bank];

    if (!(bcon & 0x8000U)) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "STR710 EMI Bank %d: read at 0x%" HWADDR_PRIx " while BE=0\n",
                      bank, offset);
        return 0;
    }
    uint16_t bsize = bcon & 0x0003U;
    if (bsize >= 2) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "STR710 EMI Bank %d: invalid B_SIZE=%u\n", bank, bsize);
        return 0;
    }
    const uint8_t *buf = s->emi_bank_data[bank - 1];
    uint64_t val = 0;
    unsigned step = (bsize == 0) ? 1 : 2;
    for (unsigned i = 0; i < size; i += step) {
        for (unsigned j = 0; j < step && (i + j) < size; j++) {
            if (offset + i + j < STR71X_EMI_BANK_SIZE) {
                val |= (uint64_t)buf[offset + i + j] << ((i + j) * 8);
            }
        }
    }
    return val;
}

static void str71x_emi_bank_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    MemoryRegion *mr = opaque;
    STR71xSoCState *s = STR71X_SOC(memory_region_owner(mr));
    int bank = (int)(mr - s->emi_bank_iomem) + 1;
    uint16_t bcon = s->emi_bcon[bank];

    if (!(bcon & 0x8000U)) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "STR710 EMI Bank %d: write at 0x%" HWADDR_PRIx " while BE=0\n",
                      bank, offset);
        return;
    }
    uint16_t bsize = bcon & 0x0003U;
    if (bsize >= 2) {
        qemu_log_mask(LOG_GUEST_ERROR,
                      "STR710 EMI Bank %d: invalid B_SIZE=%u\n", bank, bsize);
        return;
    }
    uint8_t *buf = s->emi_bank_data[bank - 1];
    unsigned step = (bsize == 0) ? 1 : 2;
    for (unsigned i = 0; i < size; i += step) {
        for (unsigned j = 0; j < step && (i + j) < size; j++) {
            if (offset + i + j < STR71X_EMI_BANK_SIZE) {
                buf[offset + i + j] = (uint8_t)(value >> ((i + j) * 8));
            }
        }
    }
}

static const MemoryRegionOps str71x_emi_bank_ops = {
    .read = str71x_emi_bank_read,
    .write = str71x_emi_bank_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

static void str71x_wdg_tick(void *opaque)
{
    STR71xSoCState *s = STR71X_SOC(opaque);
    s->wdg_sr |= 0x0001; /* EC */
    if (s->wdg_cr & 0x0001) { /* Watchdog Enable (WE=1): always resets CPU */
        s->wdg_cnt = 0;
        s->wdg_epoch_cnt = 0;
        if (s->wdg_mr & 0x0001) {
            str71x_eic_raise(s, STR71X_IRQ_WDG);
        }
        qemu_system_reset_request(SHUTDOWN_CAUSE_GUEST_RESET);
    } else if (s->wdg_cr & 0x0002) { /* Free-running Timer Mode (WE=0, SC=1) */
        s->wdg_cnt = s->wdg_vr;
        s->wdg_epoch_cnt = s->wdg_vr;
        s->wdg_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        if (s->wdg_mr & 0x0001) { /* ECM: End-of-count interrupt */
            str71x_eic_raise(s, STR71X_IRQ_WDG);
        }
        if (s->wdg_timer) {
            uint64_t step_ns = str71x_wdg_step_ns(s);
            uint16_t ticks = (s->wdg_cnt > 0) ? s->wdg_cnt : 1;
            timer_mod_ns(s->wdg_timer, s->wdg_epoch_ns + (int64_t)(ticks * step_ns));
        }
    }
}

static const MemoryRegionOps str71x_flash_regs_ops = {
    .read = str71x_flash_regs_read,
    .write = str71x_flash_regs_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

/* ========================================================================== */
/* VMStateDescription (Snapshot & Migration Resilience)                       */
/* ========================================================================== */

static const VMStateDescription vmstate_str71x_uart = {
    .name = "str71x-uart",
    .version_id = 2,
    .minimum_version_id = 2,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(br, STR71xUARTState),
        VMSTATE_UINT16(cr, STR71xUARTState),
        VMSTATE_UINT16(ier, STR71xUARTState),
        VMSTATE_UINT16(sr, STR71xUARTState),
        VMSTATE_UINT16(gtr, STR71xUARTState),
        VMSTATE_UINT16(tor, STR71xUARTState),
        VMSTATE_UINT8_ARRAY(rx_buf, STR71xUARTState, 16),
        VMSTATE_UINT8(rx_head, STR71xUARTState),
        VMSTATE_UINT8(rx_tail, STR71xUARTState),
        VMSTATE_UINT8(rx_count, STR71xUARTState),
        VMSTATE_UINT8_ARRAY(tx_buf, STR71xUARTState, 16),
        VMSTATE_UINT8(tx_head, STR71xUARTState),
        VMSTATE_UINT8(tx_tail, STR71xUARTState),
        VMSTATE_UINT8(tx_count, STR71xUARTState),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_str71x_tim = {
    .name = "str71x-tim",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(icar, STR71xTIMState),
        VMSTATE_UINT16(icbr, STR71xTIMState),
        VMSTATE_UINT16(cr1, STR71xTIMState),
        VMSTATE_UINT16(cr2, STR71xTIMState),
        VMSTATE_UINT16(sr, STR71xTIMState),
        VMSTATE_UINT16(ocar, STR71xTIMState),
        VMSTATE_UINT16(ocbr, STR71xTIMState),
        VMSTATE_TIMER_PTR(timer, STR71xTIMState),
        VMSTATE_INT64(epoch_ns, STR71xTIMState),
        VMSTATE_UINT16(epoch_val, STR71xTIMState),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_virtual_sd_spi = {
    .name = "str71x-virtual-sd-spi",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_BOOL(initialized, VirtualSdSpiState),
        VMSTATE_BOOL(active, VirtualSdSpiState),
        VMSTATE_BOOL(app_cmd, VirtualSdSpiState),
        VMSTATE_BOOL(receiving_data, VirtualSdSpiState),
        VMSTATE_UINT8_ARRAY(cmd_buf, VirtualSdSpiState, 6),
        VMSTATE_UINT8(cmd_idx, VirtualSdSpiState),
        VMSTATE_UINT8_ARRAY(resp_buf, VirtualSdSpiState, 520),
        VMSTATE_UINT16(resp_len, VirtualSdSpiState),
        VMSTATE_UINT16(resp_idx, VirtualSdSpiState),
        VMSTATE_UINT32(write_lba, VirtualSdSpiState),
        VMSTATE_UINT16(rx_idx, VirtualSdSpiState),
        VMSTATE_UINT8_ARRAY(write_buf, VirtualSdSpiState, 515),
        VMSTATE_BUFFER_UNSAFE(sectors, VirtualSdSpiState, 0, sizeof(uint8_t) * 16 * 512),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_str71x_bspi = {
    .name = "str71x-bspi",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(csr1, STR71xBSPIState),
        VMSTATE_UINT16(csr2, STR71xBSPIState),
        VMSTATE_UINT16(clk, STR71xBSPIState),
        VMSTATE_UINT16_ARRAY(rx_fifo, STR71xBSPIState, 10),
        VMSTATE_UINT8(rx_count, STR71xBSPIState),
        VMSTATE_UINT8(rx_head, STR71xBSPIState),
        VMSTATE_UINT8(rx_tail, STR71xBSPIState),
        VMSTATE_UINT16_ARRAY(tx_fifo, STR71xBSPIState, 10),
        VMSTATE_UINT8(tx_count, STR71xBSPIState),
        VMSTATE_INT32(jedec_idx, STR71xBSPIState),
        VMSTATE_BOOL(csr2_read_latched, STR71xBSPIState),
        VMSTATE_STRUCT(sd_spi, STR71xBSPIState, 1, vmstate_virtual_sd_spi, VirtualSdSpiState),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_str71x_i2c = {
    .name = "str71x-i2c",
    .version_id = 2,
    .minimum_version_id = 2,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(cr, STR71xI2CState),
        VMSTATE_UINT16(sr1, STR71xI2CState),
        VMSTATE_UINT16(sr2, STR71xI2CState),
        VMSTATE_UINT16(ccr, STR71xI2CState),
        VMSTATE_UINT16(dr, STR71xI2CState),
        VMSTATE_UINT16(oar1, STR71xI2CState),
        VMSTATE_UINT16(oar2, STR71xI2CState),
        VMSTATE_UINT16(eccr, STR71xI2CState),
        VMSTATE_BOOL(sr1_read_latched, STR71xI2CState),
        VMSTATE_BOOL(sr2_read_latched, STR71xI2CState),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_str71x_hdlc = {
    .name = "str71x-hdlc",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(ccr, STR71xHDLCState),
        VMSTATE_UINT16(csr, STR71xHDLCState),
        VMSTATE_UINT16(ier, STR71xHDLCState),
        VMSTATE_UINT16(isr, STR71xHDLCState),
        VMSTATE_UINT16(oar, STR71xHDLCState),
        VMSTATE_UINT16(txr, STR71xHDLCState),
        VMSTATE_UINT16(rxr, STR71xHDLCState),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_str71x_ccan_if = {
    .name = "str71x-ccan-if",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(crr, CCanIF),
        VMSTATE_UINT16(cmr, CCanIF),
        VMSTATE_UINT16(msk1, CCanIF),
        VMSTATE_UINT16(msk2, CCanIF),
        VMSTATE_UINT16(arb1, CCanIF),
        VMSTATE_UINT16(arb2, CCanIF),
        VMSTATE_UINT16(mcr, CCanIF),
        VMSTATE_UINT16(da1, CCanIF),
        VMSTATE_UINT16(da2, CCanIF),
        VMSTATE_UINT16(db1, CCanIF),
        VMSTATE_UINT16(db2, CCanIF),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_str71x_ccan_obj = {
    .name = "str71x-ccan-obj",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(id, CCanMsgObj),
        VMSTATE_UINT32(mask, CCanMsgObj),
        VMSTATE_UINT16(mcr, CCanMsgObj),
        VMSTATE_UINT8_ARRAY(data, CCanMsgObj, 8),
        VMSTATE_BOOL(valid, CCanMsgObj),
        VMSTATE_BOOL(xtd, CCanMsgObj),
        VMSTATE_BOOL(dir, CCanMsgObj),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_str71x_ioport = {
    .name = "str71x-ioport",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(pc0, STR71xIOPortState),
        VMSTATE_UINT32(pc1, STR71xIOPortState),
        VMSTATE_UINT32(pc2, STR71xIOPortState),
        VMSTATE_UINT32(pd, STR71xIOPortState),
        VMSTATE_END_OF_LIST()
    }
};

static int str71x_soc_post_load(void *opaque, int version_id)
{
    STR71xSoCState *s = opaque;
    str71x_apply_bootcr(s);
    str71x_emi_update_banks(s);
    str71x_reclock_timers(s);
    str71x_rtc_check_alarm(s);
    str71x_update_irq(s);
    return 0;
}

static const VMStateDescription vmstate_str71x_soc = {
    .name = "str71x-soc",
    .version_id = 3,
    .minimum_version_id = 3,
    .post_load = str71x_soc_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(bootcr, STR71xSoCState),
        VMSTATE_UINT32(rccu_ccr, STR71xSoCState),
        VMSTATE_UINT32(rccu_cfr, STR71xSoCState),
        VMSTATE_UINT32(rccu_pll1cr, STR71xSoCState),
        VMSTATE_UINT32(rccu_per, STR71xSoCState),
        VMSTATE_UINT32(rccu_smr, STR71xSoCState),
        VMSTATE_UINT32(pcu_mdivr, STR71xSoCState),
        VMSTATE_UINT32(pcu_pdivr, STR71xSoCState),
        VMSTATE_UINT32(pcu_rstr, STR71xSoCState),
        VMSTATE_UINT32(pcu_pll2cr, STR71xSoCState),
        VMSTATE_UINT32(pcu_pwrcr, STR71xSoCState),
        VMSTATE_BOOL(standby_pending, STR71xSoCState),
        VMSTATE_TIMER_PTR(pcu_wren_timer, STR71xSoCState),
        VMSTATE_TIMER_PTR(pll2_lock_timer, STR71xSoCState),
        VMSTATE_UINT32(apb1_ckdis, STR71xSoCState),
        VMSTATE_UINT32(apb1_swres, STR71xSoCState),
        VMSTATE_UINT32(apb2_ckdis, STR71xSoCState),
        VMSTATE_UINT32(apb2_swres, STR71xSoCState),
        VMSTATE_STRUCT_ARRAY(ioport, STR71xSoCState, STR71X_NUM_IOPORT, 1,
                             vmstate_str71x_ioport, STR71xIOPortState),
        VMSTATE_STRUCT_ARRAY(uart, STR71xSoCState, STR71X_NUM_UART, 1,
                             vmstate_str71x_uart, STR71xUARTState),
        VMSTATE_STRUCT_ARRAY(tim, STR71xSoCState, STR71X_NUM_TIM, 1,
                             vmstate_str71x_tim, STR71xTIMState),
        VMSTATE_STRUCT_ARRAY(bspi, STR71xSoCState, STR71X_NUM_BSPI, 1,
                             vmstate_str71x_bspi, STR71xBSPIState),
        VMSTATE_STRUCT_ARRAY(i2c, STR71xSoCState, STR71X_NUM_I2C, 1,
                             vmstate_str71x_i2c, STR71xI2CState),
        VMSTATE_STRUCT(hdlc, STR71xSoCState, 1, vmstate_str71x_hdlc, STR71xHDLCState),
        VMSTATE_UINT32(eic_icr, STR71xSoCState),
        VMSTATE_UINT32(eic_cicr, STR71xSoCState),
        VMSTATE_UINT32(eic_cipr, STR71xSoCState),
        VMSTATE_UINT32(eic_ivr, STR71xSoCState),
        VMSTATE_UINT32(eic_fir, STR71xSoCState),
        VMSTATE_UINT32(eic_ier, STR71xSoCState),
        VMSTATE_UINT32(eic_ipr, STR71xSoCState),
        VMSTATE_UINT32_ARRAY(eic_sir, STR71xSoCState, STR71X_NUM_EIC_IRQS),
        VMSTATE_UINT8_ARRAY(eic_prio_stack, STR71xSoCState, 16),
        VMSTATE_UINT8_ARRAY(eic_cicr_stack, STR71xSoCState, 16),
        VMSTATE_UINT8(eic_sp, STR71xSoCState),
        VMSTATE_BOOL(eic_nirq_asserted, STR71xSoCState),
        VMSTATE_BOOL(ivr_read_since_pending, STR71xSoCState),
        VMSTATE_UINT8(xti_sr, STR71xSoCState),
        VMSTATE_UINT8(xti_ctrl, STR71xSoCState),
        VMSTATE_UINT8(xti_stop_seq, STR71xSoCState),
        VMSTATE_UINT16(xti_mr, STR71xSoCState),
        VMSTATE_UINT16(xti_tr, STR71xSoCState),
        VMSTATE_UINT16(xti_pr, STR71xSoCState),
        VMSTATE_UINT16(xti_pin_state, STR71xSoCState),
        VMSTATE_UINT16(can_cr, STR71xSoCState),
        VMSTATE_UINT16(can_sr, STR71xSoCState),
        VMSTATE_UINT16(can_err, STR71xSoCState),
        VMSTATE_UINT16(can_btr, STR71xSoCState),
        VMSTATE_UINT16(can_idr, STR71xSoCState),
        VMSTATE_UINT16(can_testr, STR71xSoCState),
        VMSTATE_UINT16(can_brpe, STR71xSoCState),
        VMSTATE_STRUCT_ARRAY(can_if, STR71xSoCState, 2, 1,
                             vmstate_str71x_ccan_if, CCanIF),
        VMSTATE_STRUCT_ARRAY(can_msg_ram, STR71xSoCState, 32, 1,
                             vmstate_str71x_ccan_obj, CCanMsgObj),
        VMSTATE_UINT16_ARRAY(usb_packet_ram, STR71xSoCState, 256),
        VMSTATE_UINT16(usb_cntr, STR71xSoCState),
        VMSTATE_UINT16(usb_istr, STR71xSoCState),
        VMSTATE_UINT16(usb_fnr, STR71xSoCState),
        VMSTATE_UINT16(usb_daddr, STR71xSoCState),
        VMSTATE_UINT16(usb_btable, STR71xSoCState),
        VMSTATE_UINT16_ARRAY(usb_epr, STR71xSoCState, 16),
        VMSTATE_UINT16(rtc_crh, STR71xSoCState),
        VMSTATE_UINT16(rtc_crl, STR71xSoCState),
        VMSTATE_UINT16(rtc_prlh, STR71xSoCState),
        VMSTATE_UINT16(rtc_prll, STR71xSoCState),
        VMSTATE_UINT16(rtc_alrh, STR71xSoCState),
        VMSTATE_UINT16(rtc_alrl, STR71xSoCState),
        VMSTATE_TIMER_PTR(rtc_timer, STR71xSoCState),
        VMSTATE_INT64(rtc_epoch_ns, STR71xSoCState),
        VMSTATE_UINT32(rtc_epoch_cnt, STR71xSoCState),
        VMSTATE_UINT16_ARRAY(emi_bcon, STR71xSoCState, 4),
        VMSTATE_UINT32(ckout_ctrl, STR71xSoCState),
        VMSTATE_UINT16(wdg_cr, STR71xSoCState),
        VMSTATE_UINT16(wdg_pr, STR71xSoCState),
        VMSTATE_UINT16(wdg_vr, STR71xSoCState),
        VMSTATE_UINT16(wdg_cnt, STR71xSoCState),
        VMSTATE_UINT16(wdg_sr, STR71xSoCState),
        VMSTATE_UINT16(wdg_mr, STR71xSoCState),
        VMSTATE_UINT16(wdg_kr, STR71xSoCState),
        VMSTATE_BOOL(wdg_armed, STR71xSoCState),
        VMSTATE_TIMER_PTR(wdg_timer, STR71xSoCState),
        VMSTATE_INT64(wdg_epoch_ns, STR71xSoCState),
        VMSTATE_UINT16(wdg_epoch_cnt, STR71xSoCState),
        VMSTATE_UINT16(adc_csr, STR71xSoCState),
        VMSTATE_UINT16(adc_cpr, STR71xSoCState),
        VMSTATE_UINT16(adc_data0, STR71xSoCState),
        VMSTATE_UINT16(adc_data1, STR71xSoCState),
        VMSTATE_UINT16(adc_data2, STR71xSoCState),
        VMSTATE_UINT16(adc_data3, STR71xSoCState),
        VMSTATE_TIMER_PTR(adc_timer, STR71xSoCState),
        VMSTATE_UINT8(adc_rr_ch, STR71xSoCState),
        VMSTATE_UINT32(flash_cr0, STR71xSoCState),
        VMSTATE_UINT32(flash_cr1, STR71xSoCState),
        VMSTATE_UINT32(flash_dr0, STR71xSoCState),
        VMSTATE_UINT32(flash_dr1, STR71xSoCState),
        VMSTATE_UINT32(flash_ar, STR71xSoCState),
        VMSTATE_UINT32(flash_er, STR71xSoCState),
        VMSTATE_UINT32(flash_nvwpr0, STR71xSoCState),
        VMSTATE_UINT32(flash_nvwpr1, STR71xSoCState),
        VMSTATE_UINT32(flash_nvapr0, STR71xSoCState),
        VMSTATE_UINT32(flash_nvapr1, STR71xSoCState),
        VMSTATE_END_OF_LIST()
    }
};

/* ========================================================================== */
/* SoC Initialization & Realize                                               */
/* ========================================================================== */

static void str71x_soc_init(Object *obj)
{
    STR71xSoCState *s = STR71X_SOC(obj);
    object_initialize_child(obj, "cpu", &s->cpu, ARM_CPU_TYPE_NAME("arm7tdmi"));
}

static void str71x_soc_realize(DeviceState *dev, Error **errp)
{
    STR71xSoCState *s = STR71X_SOC(dev);
    MemoryRegion *system_memory = get_system_memory();

    if (!qdev_realize(DEVICE(&s->cpu), NULL, errp)) {
        return;
    }

    s->irq = qdev_get_gpio_in(DEVICE(&s->cpu), ARM_CPU_IRQ);
    s->fiq = qdev_get_gpio_in(DEVICE(&s->cpu), ARM_CPU_FIQ);

    if (s->has_internal_flash) {
        memory_region_init_rom(&s->flash, OBJECT(dev), "str71x.flash", STR71X_FLASH_SIZE, &error_fatal);
        memory_region_add_subregion(system_memory, STR71X_FLASH_BASE, &s->flash);

        memory_region_init_alias(&s->flash_alias, OBJECT(dev), "str71x.flash_alias", &s->flash, 0, STR71X_FLASH_SIZE);
        memory_region_add_subregion(system_memory, STR71X_FLASH_BOOT_BASE, &s->flash_alias);

        memory_region_init_rom(&s->dflash, OBJECT(dev), "str71x.dflash", 16384, &error_fatal);
        memory_region_add_subregion(system_memory, 0x400C0000, &s->dflash);
        s->dflash_data = memory_region_get_ram_ptr(&s->dflash);
        memset(s->dflash_data, 0xFF, 16384);
        s->nvm_backing_path = getenv("STR710_NVM_BACKING");
        const char *env_n = getenv("STR710_FAULT_WRITE_N");
        s->nvm_fault_write_n = env_n ? (uint32_t)strtoul(env_n, NULL, 0) : 0;
        const char *env_tear = getenv("STR710_FAULT_TEAR_BYTES");
        s->nvm_fault_tear_bytes = env_tear ? (uint32_t)strtoul(env_tear, NULL, 0) : 0;

        memory_region_init_io(&s->flash_regs, OBJECT(dev), &str71x_flash_regs_ops, s, "str71x.flash_regs", 0x40);
        memory_region_add_subregion(system_memory, 0x40100000, &s->flash_regs);
    } else {
        s->dflash_data = NULL;
        s->nvm_backing_path = NULL;
        s->nvm_fault_write_n = 0;
        s->nvm_fault_tear_bytes = 0;
    }

    memory_region_init_ram(&s->sram, OBJECT(dev), "str71x.sram", STR71X_SRAM_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, STR71X_SRAM_BASE, &s->sram);

    memory_region_init_alias(&s->sram_alias, OBJECT(dev), "str71x.sram_alias", &s->sram, 0, STR71X_SRAM_SIZE);
    memory_region_add_subregion_overlap(system_memory, STR71X_FLASH_BOOT_BASE, &s->sram_alias, 1);
    memory_region_set_enabled(&s->sram_alias, false);

    memory_region_init_ram(&s->emi_boot_mem, OBJECT(dev), "str71x.emi_boot", STR71X_EMI_BANK_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, STR71X_EMI_MEM_BASE, &s->emi_boot_mem);

    for (int i = 0; i < STR71X_EMI_NUM_BANKS - 1; i++) {
        char name[32];
        snprintf(name, sizeof(name), "str71x.emi_bank%d", i + 1);
        s->emi_bank_data[i] = g_malloc0(STR71X_EMI_BANK_SIZE);
        memory_region_init_io(&s->emi_bank_iomem[i], OBJECT(dev), &str71x_emi_bank_ops,
                              &s->emi_bank_iomem[i], name, STR71X_EMI_BANK_SIZE);
        memory_region_add_subregion(system_memory,
                                    STR71X_EMI_MEM_BASE + (hwaddr)(i + 1) * STR71X_EMI_BANK_STRIDE,
                                    &s->emi_bank_iomem[i]);
    }

    memory_region_init_alias(&s->emi_boot_alias, OBJECT(dev), "str71x.emi_boot_alias", &s->emi_boot_mem, 0, STR71X_EMI_BOOT_SIZE);
    memory_region_add_subregion_overlap(system_memory, STR71X_FLASH_BOOT_BASE, &s->emi_boot_alias, 1);
    memory_region_set_enabled(&s->emi_boot_alias, !s->has_internal_flash);

    memory_region_init_io(&s->prccu_iomem, OBJECT(dev), &str71x_prccu_ops, s, "str71x.prccu", 0x1000);
    memory_region_add_subregion(system_memory, STR71X_PRCCU_BASE, &s->prccu_iomem);

    memory_region_init_io(&s->emi_iomem, OBJECT(dev), &str71x_emi_ops, s, "str71x.emi", 0x100);
    memory_region_add_subregion(system_memory, STR71X_EMI_BASE, &s->emi_iomem);

    memory_region_init_io(&s->apb1_iomem, OBJECT(dev), &str71x_apb1_ops, s, "str71x.apb1", 0x10000);
    memory_region_add_subregion(system_memory, STR71X_APB1_BASE, &s->apb1_iomem);

    memory_region_init_io(&s->apb2_iomem, OBJECT(dev), &str71x_apb2_ops, s, "str71x.apb2", 0x10000);
    memory_region_add_subregion(system_memory, STR71X_APB2_BASE, &s->apb2_iomem);

    memory_region_init_io(&s->eic_alias_iomem, OBJECT(dev), &str71x_eic_alias_ops, s, "str71x.eic_alias", 0x800);
    memory_region_add_subregion(system_memory, STR71X_EIC_ALIAS_BASE, &s->eic_alias_iomem);

    for (int i = 0; i < STR71X_NUM_TIM; i++) {
        s->tim[i].soc = s;
        s->tim[i].index = (uint8_t)i;
        s->tim[i].timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, str71x_tim_tick, &s->tim[i]);
        str71x_tim_reset(&s->tim[i]);
    }

    s->rtc_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, str71x_rtc_tick, s);
    s->rtc_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    s->rtc_epoch_cnt = 0;

    s->wdg_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, str71x_wdg_tick, s);
    s->wdg_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    s->wdg_epoch_cnt = 0x00FF;

    s->pcu_wren_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, str71x_pcu_wren_tick, s);
    s->pll2_lock_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, str71x_pll2_lock_tick, s);
    s->adc_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, str71x_adc_tick, s);

    for (int i = 0; i < STR71X_NUM_UART; i++) {
        s->uart[i].soc = s;
        s->uart[i].index = (uint8_t)i;
        s->uart[i].tx_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, str71x_uart_tx_tick, &s->uart[i]);
        s->uart[i].rx_timeout_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, str71x_uart_rx_timeout_tick, &s->uart[i]);
        str71x_uart_reset(&s->uart[i]);
        qemu_chr_fe_set_handlers(&s->uart[i].chr, str71x_uart_can_receive,
                                 str71x_uart_receive, NULL, NULL,
                                 &s->uart[i], NULL, true);
    }

    for (int i = 0; i < STR71X_NUM_IOPORT; i++) {
        str71x_ioport_reset(&s->ioport[i], i);
    }
    for (int i = 0; i < STR71X_NUM_I2C; i++) {
        str71x_i2c_reset(&s->i2c[i], i);
    }
    for (int i = 0; i < STR71X_NUM_BSPI; i++) {
        str71x_bspi_reset(&s->bspi[i]);
    }
    str71x_hdlc_reset(&s->hdlc);

    s->rccu_ccr = 0x00000000;
    if (s->rccu_cfr == 0) {
        s->rccu_cfr = 0x00008008;
    }
    s->pcu_pdivr = 0x00000000;
    s->pcu_mdivr = 0x00000000;
    s->pcu_pdivr = 0x00000000;
    s->pcu_rstr = 0x00000000;
    s->pcu_pll2cr = 0x00000000;
    s->pcu_pwrcr = 0x00000000;
    s->standby_pending = false;
    if (s->pcu_wren_timer) {
        timer_del(s->pcu_wren_timer);
    }
    if (s->pll2_lock_timer) {
        timer_del(s->pll2_lock_timer);
    }
    s->bootcr = 0x01C0U | (s->has_internal_flash ? 0x00U : 0x03U);
    str71x_apply_bootcr(s);
    s->apb1_ckdis = 0x00000000;
    s->apb2_ckdis = 0x00000000;
    s->can_cr = 0x0001;
    s->rtc_crl = 0x0028;
    s->rtc_prll = 0x7FFF;
    s->wdg_pr = 0x00FF;
    s->wdg_vr = 0xFFFF;
    s->wdg_cnt = 0xFFFF;
}

static void str71x_soc_reset(DeviceState *dev)
{
    STR71xSoCState *s = STR71X_SOC(dev);
    bool standby_wake = (s->rccu_cfr == 0x00008088);

    s->rccu_ccr = 0x00000000;
    if (!standby_wake) {
        s->rccu_cfr = 0x00008008;
    }
    s->rccu_pll1cr = 0x00000007;
    s->rccu_per = 0x0000001F;
    s->rccu_smr = 0x00000001;
    s->pcu_mdivr = 0x00000000;
    s->pcu_pdivr = 0x00000000;
    s->pcu_rstr = 0x00000000;
    s->pcu_pll2cr = 0x00000000;
    s->pcu_pwrcr = 0x00000000;
    s->standby_pending = false;
    if (s->pcu_wren_timer) {
        timer_del(s->pcu_wren_timer);
    }
    if (s->pll2_lock_timer) {
        timer_del(s->pll2_lock_timer);
    }
    s->bootcr = 0x01C0U | (s->has_internal_flash ? 0x00U : 0x03U);
    str71x_apply_bootcr(s);
    s->apb1_ckdis = 0x00000000;
    s->apb1_swres = 0x00000000;
    s->apb2_ckdis = 0x00000000;
    s->apb2_swres = 0x00000000;

    for (int i = 0; i < STR71X_NUM_TIM; i++) {
        str71x_tim_reset(&s->tim[i]);
    }
    for (int i = 0; i < STR71X_NUM_IOPORT; i++) {
        str71x_ioport_reset(&s->ioport[i], i);
    }
    for (int i = 0; i < STR71X_NUM_UART; i++) {
        str71x_uart_reset(&s->uart[i]);
    }
    for (int i = 0; i < STR71X_NUM_I2C; i++) {
        str71x_i2c_reset(&s->i2c[i], i);
    }
    for (int i = 0; i < STR71X_NUM_BSPI; i++) {
        str71x_bspi_reset(&s->bspi[i]);
    }
    str71x_hdlc_reset(&s->hdlc);

    s->wdg_cr = 0x0000;
    s->wdg_pr = 0x0000;
    s->wdg_pr = 0x00FF;
    s->wdg_vr = 0xFFFF;
    s->wdg_cnt = 0xFFFF;
    s->wdg_sr = 0x0000;
    s->wdg_mr = 0x0000;
    s->wdg_kr = 0x0000;
    s->wdg_armed = false;
    s->wdg_epoch_cnt = 0x00FF;
    s->wdg_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    if (s->wdg_timer) {
        timer_del(s->wdg_timer);
    }
    s->emi_bcon[0] = 0x803D;
    s->emi_bcon[1] = 0x003D;
    s->emi_bcon[2] = 0x003E;
    s->emi_bcon[3] = 0x003C;
    str71x_emi_update_banks(s);
    s->ckout_ctrl = 0;
    str71x_adc_reset(s);
    str71x_can_reset(s);
    str71x_usb_reset(s);
    str71x_xti_reset(s);
    if (!standby_wake) {
        str71x_rtc_reset(s);
    }
    str71x_eic_reset(s);
    s->flash_cr0 = 0;
    s->flash_cr1 = 0;
    s->flash_dr0 = 0xFFFFFFFFU;
    s->flash_dr1 = 0xFFFFFFFFU;
    s->flash_ar = 0;
    s->flash_er = 0;
    s->flash_nvwpr0 = 0xFFFFFFFFU;
    s->flash_nvwpr1 = 0xFFFFFFFFU;
    s->flash_nvapr0 = 0xFFFFFFFFU;
    s->flash_nvapr1 = 0xFFFFFFFFU;
    s->nvm_write_op_count = 0;
    if (s->has_internal_flash) {
        str71x_load_dflash(s);
    }
}

static const Property str71x_soc_properties[] = {
    DEFINE_PROP_BOOL("has-internal-flash", STR71xSoCState, has_internal_flash, true),
    DEFINE_PROP_CHR("chardev-uart0", STR71xSoCState, uart[0].chr),
    DEFINE_PROP_CHR("chardev-uart1", STR71xSoCState, uart[1].chr),
    DEFINE_PROP_CHR("chardev-uart2", STR71xSoCState, uart[2].chr),
    DEFINE_PROP_CHR("chardev-uart3", STR71xSoCState, uart[3].chr),
};

static void str71x_soc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->realize = str71x_soc_realize;
    device_class_set_legacy_reset(dc, str71x_soc_reset);
    device_class_set_props(dc, str71x_soc_properties);
    dc->vmsd = &vmstate_str71x_soc;
}

static const TypeInfo str71x_soc_info = {
    .name          = TYPE_STR71X_SOC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(STR71xSoCState),
    .instance_init = str71x_soc_init,
    .class_init    = str71x_soc_class_init,
};

static void str71x_soc_register_types(void)
{
    type_register_static(&str71x_soc_info);
}

type_init(str71x_soc_register_types)
