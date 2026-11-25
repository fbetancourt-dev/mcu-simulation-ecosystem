/*
 * STMicroelectronics STR71x SoC Model Implementation
 *
 * Copyright (c) 2026 Francisco Betancourt
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "system/address-spaces.h"
#include "system/system.h"
#include "system/runstate.h"
#include "hw/arm/str71x_soc.h"
#include "hw/core/qdev-properties-system.h"
#include "hw/core/irq.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* ========================================================================== */
/* PRCCU Operations (0xA0000000)                                              */
/* ========================================================================== */

static void str71x_rtc_check_alarm(STR71xSoCState *s);
static uint32_t str71x_rtc_get_cnt(STR71xSoCState *s);

static uint64_t str71x_prccu_read(void *opaque, hwaddr offset, unsigned size)
{
    STR71xSoCState *s = opaque;
    switch (offset) {
    case 0x00: /* BOOTCR */
        return s->bootcr;
    case 0x04: /* RCCU_CCR */
        return s->rccu_ccr;
    case 0x08: /* RCCU_CFR */
        return s->rccu_cfr;
    case 0x18: /* RCCU_PLL1CR */
        return s->rccu_pll1cr;
    case 0x1C: /* RCCU_PER */
        return s->rccu_per;
    case 0x20: /* RCCU_SMR */
        return s->rccu_smr;
    case 0x44: /* PCU_PDIVR */
        return s->pcu_pdivr;
    case 0x50: /* PCU_PWRCR */
        return s->pcu_pwrcr;
    default:
        return 0;
    }
}

static void str71x_prccu_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    STR71xSoCState *s = opaque;
    uint32_t val = (uint32_t)value;

    switch (offset) {
    case 0x00: /* BOOTCR */
        s->bootcr = val;
        break;
    case 0x04: /* RCCU_CCR */
        s->rccu_ccr = val;
        break;
    case 0x08: /* RCCU_CFR */
        /*
         * Silicon Rule: Bit 0 is CSU_CKSEL (0 = CLK2 bypass, 1 = PLL1).
         * Switching to PLL1 (bit 0 = 1) is only permitted if PLL1 is locked
         * (CFR.LOCK bit 1 is set) and PLL1 is enabled (PLL1CR.DX != 7).
         * If software attempts to switch with LOCK == 0, the switch is discarded.
         */
        if ((val & (1U << 0)) && (!(s->rccu_cfr & (1U << 1)) || ((s->rccu_pll1cr & 7) == 7))) {
            val &= ~(1U << 0); /* Keep CSU_CKSEL = 0 */
        }
        /* Preserve read-only hardware status bits (LOCK bit 1, CK2_16 bit 3, DIV2 bit 15) */
        s->rccu_cfr = (s->rccu_cfr & 0x0000800A) | (val & ~0x0000800A);
        break;
    case 0x18: /* RCCU_PLL1CR */
        s->rccu_pll1cr = val;
        if ((val & 7) != 7) {
            /* PLL1 enabled: simulate lock */
            s->rccu_cfr |= (1U << 1); /* CFR.LOCK = 1 */
        } else {
            /* PLL1 disabled/power down */
            s->rccu_cfr &= ~(1U << 1); /* CFR.LOCK = 0 */
            /* Hardware fallback: if CSU_CKSEL was active, revert to CLK2 */
            s->rccu_cfr &= ~(1U << 0);
        }
        break;
    case 0x1C: /* RCCU_PER */
        s->rccu_per = val;
        break;
    case 0x20: /* RCCU_SMR */
        s->rccu_smr = val;
        break;
    case 0x44: /* PCU_PDIVR */
        s->pcu_pdivr = val;
        break;
    case 0x50: /* PCU_PWRCR */
        s->pcu_pwrcr = val;
        if (val & (1U << 15)) {
            /* STANDBY Mode Entry:
             * Halt CPU and wait for RTC alarm match.
             * If RTC alarm matches target, trigger hardware reset with RCCU_CFR = 0x00008088.
             */
            uint32_t cnt = str71x_rtc_get_cnt(s);
            uint32_t alr = ((uint32_t)s->rtc_alrh << 16) | s->rtc_alrl;
            if (cnt >= alr) {
                s->rccu_cfr = 0x00008088; /* RTC Alarm Wake-up Reset Vector */
                s->rtc_crl |= 0x0002;      /* ALRF latched in RTC */
                qemu_system_reset_request(SHUTDOWN_CAUSE_GUEST_RESET);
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
    .valid = { .min_access_size = 2, .max_access_size = 4 },
};

/* ========================================================================== */
/* APB1 Operations (0xC0000000 - 0xC0010000)                                 */
/* ========================================================================== */

static uint64_t str71x_apb1_read(void *opaque, hwaddr offset, unsigned size)
{
    STR71xSoCState *s = opaque;

    /* APB1 Bridge Registers @ 0x0000 */
    if (offset == 0x00) { /* APB1_CKDIS */
        return s->apb1_ckdis;
    }

    /* I2C0 @ 0x1000 */
    if (offset >= 0x1000 && offset < 0x2000) {
        hwaddr ioff = offset - 0x1000;
        if (ioff == 0x00) return s->i2c0_cr;
        if (ioff == 0x04) return s->i2c0_sr1;
        if (ioff == 0x08) return s->i2c0_sr2;
        if (ioff == 0x0C) return s->i2c0_ccr;
        if (ioff == 0x14) return s->i2c0_dr;
        return 0;
    }

    /* UART0 @ 0x4000 */
    if (offset >= 0x4000 && offset < 0x5000) {
        hwaddr uoff = offset - 0x4000;
        if (uoff == 0x00) return s->uart0_br;
        if (uoff == 0x08) { /* RxBUFR */
            uint8_t ch = 0;
            if (s->uart0_rx_head != s->uart0_rx_tail) {
                ch = s->uart0_rx_buf[s->uart0_rx_tail];
                s->uart0_rx_tail = (s->uart0_rx_tail + 1) % sizeof(s->uart0_rx_buf);
            }
            /* Reading RxBUFR clears Overrun Error (OE bit 11) per STR71x RM0001 */
            s->uart0_sr &= ~0x0800;
            if (s->uart0_rx_head == s->uart0_rx_tail) {
                s->uart0_sr &= ~0x0001; /* Clear RXNE */
            }
            return ch;
        }
        if (uoff == 0x0C) return s->uart0_cr;
        if (uoff == 0x10) return s->uart0_ier;
        if (uoff == 0x14) { /* SR */
            uint16_t sr = s->uart0_sr | 0x0182; /* TxEmpty (bit 7), TxHalfEmpty (bit 8), TXE (bit 1) */
            if (s->uart0_rx_head != s->uart0_rx_tail) {
                sr |= 0x0001; /* RXNE */
            }
            return sr;
        }
        return 0;
    }

    /* BSPI0 @ 0x7000 (10-word RX FIFO) */
    if (offset >= 0x7000 && offset < 0x8000) {
        hwaddr boff = offset - 0x7000;
        if (boff == 0x00) { /* RxR: Pop from RX FIFO */
            if (s->bspi0_rx_count > 0) {
                uint16_t val = s->bspi0_rx_fifo[s->bspi0_rx_tail];
                s->bspi0_rx_tail = (s->bspi0_rx_tail + 1) % 10;
                s->bspi0_rx_count--;
                s->bspi0_csr2 &= ~0x04; /* Clear RFF */
                s->bspi0_csr2 &= ~0x08; /* Clear TFF */
                if (s->bspi0_csr2_read_latched) {
                    s->bspi0_csr2 &= ~0x20; /* Clear ROFL */
                    s->bspi0_csr2_read_latched = false;
                }
                if (s->bspi0_rx_count == 0) {
                    s->bspi0_rx_head = 0;
                    s->bspi0_rx_tail = 0;
                    s->bspi0_csr2 &= ~0x10; /* Clear RFNE */
                }
                return val;
            }
            return 0;
        }
        if (boff == 0x08) return s->bspi0_csr1;
        if (boff == 0x0C) {
            s->bspi0_csr2_read_latched = true;
            return s->bspi0_csr2;
        }
        if (boff == 0x10) return s->bspi0_clk;
        return 0;
    }

    /* USB @ 0x8800 */
    if (offset >= 0x8800 && offset < 0x9000) {
        hwaddr uoff = offset - 0x8800;
        if (uoff < 0x20 && (uoff & 0x03) == 0) {
            return s->usb_epr[uoff >> 2];
        }
        if (uoff == 0x40) return s->usb_cntr;
        if (uoff == 0x44) return s->usb_istr;
        if (uoff == 0x48) return s->usb_fnr;
        if (uoff == 0x4C) return s->usb_daddr;
        if (uoff == 0x50) return s->usb_btable;
        return 0;
    }

    /* Bosch C_CAN @ 0x9000 - 0xA000 */
    if (offset >= 0x9000 && offset < 0xA000) {
        hwaddr coff = offset - 0x9000;
        if (coff == 0x00) return s->can_cr;
        if (coff == 0x04) return s->can_sr;
        if (coff == 0x08) return s->can_testr;
        if (coff == 0x0C) return s->can_brpe;
        if (coff == 0x10) return s->can_btr;
        if (coff == 0x14) return s->can_err;

        /* IF1 Registers (0x20 - 0x40) */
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

        /* IF2 Registers (0x80 - 0xA0) */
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

        return 0;
    }

    return 0;
}

static void str71x_update_irq(STR71xSoCState *s)
{
    /* Centralized EIC interrupt priority arbitration */
    if (!(s->eic_icr & 0x0001)) { /* Master EIC IRQ enable */
        qemu_set_irq(s->irq, 0);
        return;
    }

    uint32_t active_irqs = s->eic_ipr & s->eic_ier;
    if (active_irqs == 0) {
        qemu_set_irq(s->irq, 0);
        return;
    }

    int best_ch = -1;
    uint8_t best_prio = 0;

    for (int ch = 0; ch < 32; ch++) {
        if (active_irqs & (1U << ch)) {
            uint8_t prio = s->eic_sir[ch] & 0x0F;
            if (prio > best_prio || (prio == best_prio && ch > best_ch)) {
                best_prio = prio;
                best_ch = ch;
            }
        }
    }

    uint8_t cur_prio = s->eic_cipr & 0x0F;
    if (best_ch >= 0 && best_prio > cur_prio) {
        qemu_set_irq(s->irq, 1);
    } else {
        qemu_set_irq(s->irq, 0);
    }
}

/* Forward declarations */
static void str71x_tim0_reschedule(STR71xSoCState *s);
static uint16_t str71x_tim0_get_cntr(STR71xSoCState *s);

/* Bosch C_CAN Internal Message RAM Transaction Execution */
static void str71x_ccan_execute_if(STR71xSoCState *s, int if_idx)
{
    CCanIF *cif = &s->can_if[if_idx];
    uint8_t msg_num = cif->crr & 0x3F;
    if (msg_num < 1 || msg_num > 32) {
        cif->crr &= ~0x8000; /* Clear Busy */
        return;
    }
    int obj_idx = msg_num - 1;
    CCanMsgObj *obj = &s->can_msg_ram[obj_idx];
    uint16_t cmr = cif->cmr;
    bool is_write = (cmr & 0x0080) != 0; /* WR/RD bit */

    if (is_write) {
        /* Write from IF buffer to Message RAM */
        if (cmr & 0x0040) { /* Mask */
            obj->mask = ((uint32_t)(cif->msk2 & 0x1FFF) << 16) | cif->msk1;
        }
        if (cmr & 0x0020) { /* Arb */
            obj->xtd = (cif->arb2 & 0x4000) != 0;
            obj->dir = (cif->arb2 & 0x2000) != 0;
            obj->valid = (cif->arb2 & 0x8000) != 0;
            if (obj->xtd) {
                obj->id = ((uint32_t)(cif->arb2 & 0x1FFF) << 16) | cif->arb1;
            } else {
                obj->id = (cif->arb2 >> 2) & 0x07FF;
            }
        }
        if (cmr & 0x0010) { /* Control */
            obj->mcr = cif->mcr;
        }
        if (cmr & 0x0004) { /* DataA */
            obj->data[0] = cif->da1 & 0xFF;
            obj->data[1] = (cif->da1 >> 8) & 0xFF;
            obj->data[2] = cif->da2 & 0xFF;
            obj->data[3] = (cif->da2 >> 8) & 0xFF;
        }
        if (cmr & 0x0002) { /* DataB */
            obj->data[4] = cif->db1 & 0xFF;
            obj->data[5] = (cif->db1 >> 8) & 0xFF;
            obj->data[6] = cif->db2 & 0xFF;
            obj->data[7] = (cif->db2 >> 8) & 0xFF;
        }
        if (cmr & 0x0008) { /* TxRqst */
            obj->mcr |= 0x0100; /* Set TxRqst */

            /* If in Loopback mode (CAN_TESTR.LBACK == 1), pass through RX acceptance filter */
            if ((s->can_cr & 0x0080) && (s->can_testr & 0x0010)) {
                /* Find eligible RX Message Object */
                for (int i = 0; i < 32; i++) {
                    CCanMsgObj *rx_obj = &s->can_msg_ram[i];
                    if (rx_obj->valid && !rx_obj->dir) { /* Valid RX object */
                        bool id_match = false;
                        if (rx_obj->mask != 0) {
                            id_match = ((obj->id & rx_obj->mask) == (rx_obj->id & rx_obj->mask));
                        } else {
                            id_match = (obj->id == rx_obj->id);
                        }
                        if (id_match) {
                            memcpy(rx_obj->data, obj->data, 8);
                            rx_obj->mcr |= 0x8000; /* NewDat */
                            rx_obj->mcr = (rx_obj->mcr & ~0x000F) | (obj->mcr & 0x000F); /* Copy DLC */
                            if (rx_obj->mcr & 0x0400) { /* RxIE enabled */
                                rx_obj->mcr |= 0x4000; /* IntPnd */
                                s->eic_ipr |= (1U << 19); /* CAN IRQ Channel 19 */
                                str71x_update_irq(s);
                            }
                            break;
                        }
                    }
                }
            }
            obj->mcr &= ~0x0100; /* Transmission complete, clear TxRqst */
        }
    } else {
        /* Read from Message RAM into IF buffer */
        if (cmr & 0x0040) { /* Mask */
            cif->msk1 = obj->mask & 0xFFFF;
            cif->msk2 = (obj->mask >> 16) & 0x1FFF;
        }
        if (cmr & 0x0020) { /* Arb */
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
        if (cmr & 0x0010) { /* Control */
            cif->mcr = obj->mcr;
        }
        if (cmr & 0x0004) { /* DataA */
            cif->da1 = (uint16_t)obj->data[0] | ((uint16_t)obj->data[1] << 8);
            cif->da2 = (uint16_t)obj->data[2] | ((uint16_t)obj->data[3] << 8);
        }
        if (cmr & 0x0002) { /* DataB */
            cif->db1 = (uint16_t)obj->data[4] | ((uint16_t)obj->data[5] << 8);
            cif->db2 = (uint16_t)obj->data[6] | ((uint16_t)obj->data[7] << 8);
        }
        if (cmr & 0x0008) { /* ClrIntPnd / Clear NewDat */
            obj->mcr &= ~0x8000; /* Clear NewDat */
            if (obj->mcr & 0x4000) {
                obj->mcr &= ~0x4000; /* Clear IntPnd */
                s->eic_ipr &= ~(1U << 19);
                str71x_update_irq(s);
            }
        }
    }

    cif->crr &= ~0x8000; /* Clear Busy atomically */
}

static void str71x_apb1_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    STR71xSoCState *s = opaque;
    uint32_t val32 = (uint32_t)value;

    /* APB1 Bridge Registers @ 0x0000 */
    if (offset == 0x00) { /* APB1_CKDIS */
        s->apb1_ckdis = val32;
        return;
    }

    /* I2C0 @ 0x1000 */
    if (offset >= 0x1000 && offset < 0x2000) {
        hwaddr ioff = offset - 0x1000;
        if (ioff == 0x04 || ioff == 0x08) {
            /* Silicon Rule: I2C_SR1 and I2C_SR2 are strictly Read-Only. Direct writes discarded. */
            return;
        }
        if (ioff == 0x00) { /* I2C0_CR */
            s->i2c0_cr = val32 & 0x00FF;
            /* PE is bit 5 (0x20) in RM0001, bit 0 in legacy demo */
            bool enabled = (s->i2c0_cr & ((1U << 5) | (1U << 0))) != 0;
            if (!enabled) {
                s->i2c0_sr1 = 0;
                s->i2c0_sr2 = 0;
            } else {
                if (s->i2c0_cr & ((1U << 3) | (1U << 1))) { /* START */
                    s->i2c0_sr1 |= (1U << 0) | (1U << 7); /* SB=1, EVF=1 */
                }
            }
            return;
        }
        if (ioff == 0x0C) { /* I2C0_CCR */
            s->i2c0_ccr = val32 & 0x00FF;
            return;
        }
        if (ioff == 0x14) { /* I2C0_DR */
            /* PE Gating: Writes to DR are discarded while disabled */
            bool enabled = (s->i2c0_cr & ((1U << 5) | (1U << 0))) != 0;
            if (!enabled) {
                return;
            }
            s->i2c0_dr = val32 & 0x00FF;
            /* Silicon Handshake: Writing address/data after START clears SB and returns FXOS8700CQ ID */
            if (s->i2c0_sr1 & (1U << 0)) {
                s->i2c0_sr1 &= ~(1U << 0); /* Clear SB */
                s->i2c0_dr = 0xC7;          /* Simulated WHO_AM_I response */
            }
            return;
        }
        return;
    }

    /* UART0 @ 0x4000 */
    if (offset >= 0x4000 && offset < 0x5000) {
        hwaddr uoff = offset - 0x4000;
        if (uoff == 0x00) {
            s->uart0_br = val32;
        } else if (uoff == 0x04) { /* TxBUFR */
            /* Inactive gating: if Run (bit 7) is 0, transmission is strictly discarded */
            if (!(s->uart0_cr & 0x0080)) {
                return;
            }
            uint8_t ch = (uint8_t)(val32 & 0xFF);
            if (s->uart0_cr & (1U << 10)) { /* LoopBackEnable */
                if (s->uart0_cr & 0x0100) { /* RxEnable */
                    uint32_t next_head = (s->uart0_rx_head + 1) % sizeof(s->uart0_rx_buf);
                    if (next_head == s->uart0_rx_tail) {
                        s->uart0_sr |= 0x0800; /* Overrun Error (OE bit 11) */
                    } else {
                        s->uart0_rx_buf[s->uart0_rx_head] = ch;
                        s->uart0_rx_head = next_head;
                        s->uart0_sr |= 0x0001; /* RXNE */
                    }
                }
            } else if (qemu_chr_fe_backend_connected(&s->chr_uart0)) {
                qemu_chr_fe_write_all(&s->chr_uart0, &ch, 1);
            }
            s->uart0_sr |= 0x0182; /* TXE (bit 1), TxEmpty (bit 7), TxHalfEmpty (bit 8) */
        } else if (uoff == 0x0C) {
            s->uart0_cr = val32;
        } else if (uoff == 0x10) {
            s->uart0_ier = val32;
        } else if (uoff == 0x14) {
            /* UART0_SR is strictly Read-Only per RM0001 §20.7.6 */
            return;
        } else if (uoff == 0x20) {
            /* UART0_TxRSTR: Reset Transmit FIFO */
            s->uart0_sr |= 0x0182;
        } else if (uoff == 0x24) {
            /* UART0_RxRSTR: Reset Receive FIFO and clear error flags */
            s->uart0_rx_head = 0;
            s->uart0_rx_tail = 0;
            s->uart0_sr &= ~(0x0E01); /* Clear RXNE (bit 0), PE (bit 9), FE (bit 10), OE (bit 11) */
        }
        return;
    }

    /* BSPI0 @ 0x7000 (10-word TX/RX FIFO) */
    if (offset >= 0x7000 && offset < 0x8000) {
        hwaddr boff = offset - 0x7000;
        if (boff == 0x04) { /* TxR: Push into BSPI0 FIFO */
            /* Silicon Truth: RM0001 §19.4.1 - When BSPE=0, the SPI interface and
             * baudrate generator are disabled. Transmissions cannot be triggered.
             * Writes to TxR while BSPE=0 are discarded by hardware without side effects. */
            if (!(s->bspi0_csr1 & 0x0001)) {
                qemu_log_mask(LOG_GUEST_ERROR,
                              "STR710 BSPI0: TxR write discarded while BSPE=0 (CSR1=0x%04x)\n",
                              s->bspi0_csr1);
                return;
            }

            uint16_t tx = (uint16_t)(val32 & 0xFFFF);
            if (tx == 0x9F) {
                /* JEDEC ID check: load 3 response bytes into RX FIFO */
                s->bspi0_rx_count = 0;
                s->bspi0_rx_head = 0;
                s->bspi0_rx_tail = 0;
                s->bspi0_rx_fifo[0] = 0xEF;
                s->bspi0_rx_fifo[1] = 0x40;
                s->bspi0_rx_fifo[2] = 0x18;
                s->bspi0_rx_count = 3;
                s->bspi0_rx_head = 3;
                s->bspi0_csr2 |= 0x10; /* RFNE */
            } else {
                bool sd_handled = false;
                uint8_t sd_rx = virtual_sd_spi_transfer(&s->bspi0_sd_spi, (uint8_t)tx, &sd_handled);
                uint16_t rx_word = (sd_handled || virtual_sd_spi_is_active(&s->bspi0_sd_spi)) ? sd_rx : tx;
                /* Loopback or SD-SPI: push into RX FIFO */
                if (s->bspi0_rx_count < 10) {
                    s->bspi0_rx_fifo[s->bspi0_rx_head] = rx_word;
                    s->bspi0_rx_head = (s->bspi0_rx_head + 1) % 10;
                    s->bspi0_rx_count++;
                    s->bspi0_csr2 |= 0x10; /* RFNE */
                    if (s->bspi0_rx_count == 10) {
                        s->bspi0_csr2 |= 0x04; /* RFF (RX FIFO Full) */
                        s->bspi0_csr2 |= 0x08; /* TFF (TX FIFO Full) */
                    }
                } else {
                    /* Silicon Truth: BSPI RX FIFO Overrun (ROFL = bit 5 = 0x20) */
                    s->bspi0_csr2 |= 0x20;
                    qemu_log_mask(LOG_GUEST_ERROR,
                                  "STR710 BSPI0: RX FIFO Overrun! Word 0x%04x dropped, ROFL set (CSR2=0x%04x)\n",
                                  tx, s->bspi0_csr2);
                }
            }
            return;
        }
        if (boff == 0x08) {
            s->bspi0_csr1 = (uint16_t)val32;
            /* When BSPE transitions to 0, FIFO state is reset per RM0001 §19.4 */
            if (!(s->bspi0_csr1 & 0x0001)) {
                s->bspi0_rx_count = 0;
                s->bspi0_rx_head = 0;
                s->bspi0_rx_tail = 0;
                s->bspi0_csr2 &= ~0x34; /* Clear RFF, RFNE, ROFL */
            }
            return;
        }
        if (boff == 0x0C) {
            /* Silicon Truth: BSPI_CSR2 is a hardware status register.
             * Direct software writes cannot override hardware status flags. */
            qemu_log_mask(LOG_GUEST_ERROR,
                          "STR710 BSPI0: Direct write to read-only CSR2 ignored (val=0x%04x)\n",
                          (uint16_t)val32);
            return;
        }
        if (boff == 0x10) {
            s->bspi0_clk = (uint16_t)val32;
            return;
        }
        return;
    }

    /* USB @ 0x8800 */
    if (offset >= 0x8800 && offset < 0x9000) {
        hwaddr uoff = offset - 0x8800;
        bool usb_gated = (s->usb_cntr & 0x0003) != 0; /* PDWN (bit 1) or FRES (bit 0) */
        if (uoff == 0x40) {
            s->usb_cntr = (uint16_t)val32;
            if (s->usb_cntr & 0x0001) { /* FRES forces reset of device address, BTABLE, ISTR & EPnR */
                s->usb_istr = 0;
                s->usb_daddr = 0;
                s->usb_btable = 0;
                memset(s->usb_epr, 0, sizeof(s->usb_epr));
            }
            return;
        }
        if (uoff == 0x44) {
            s->usb_istr &= (uint16_t)val32; /* Write-0-to-Clear */
            return;
        }
        if (usb_gated) {
            return; /* Discard config writes while PDWN=1 or FRES=1 */
        }
        if (uoff < 0x20 && (uoff & 0x03) == 0) {
            s->usb_epr[uoff >> 2] = (uint16_t)val32;
        } else if (uoff == 0x4C) {
            s->usb_daddr = (uint16_t)(val32 & 0x00FF); /* EF (bit 7) + ADD[6:0] */
        } else if (uoff == 0x50) {
            s->usb_btable = (uint16_t)(val32 & 0xFFF8);
        }
        return;
    }

    /* Bosch C_CAN @ 0x9000 - 0xA000 */
    if (offset >= 0x9000 && offset < 0xA000) {
        hwaddr coff = offset - 0x9000;
        if (coff == 0x00) {
            uint16_t cr = (uint16_t)val32;
            if (!(cr & 0x0001)) {
                /* CCE can only be set while Init = 1 */
                cr &= ~0x0040;
            }
            s->can_cr = cr;
            return;
        }
        if (coff == 0x08) {
            /* TESTR write requires CAN_CR.TEST (bit 7) to be enabled */
            if (s->can_cr & 0x0080) {
                s->can_testr = (uint16_t)val32;
            }
            return;
        }
        if (coff == 0x0C) {
            /* BRPE writable only when Init=1 and CCE=1 */
            if ((s->can_cr & 0x0041) == 0x0041) {
                s->can_brpe = (uint16_t)val32;
            }
            return;
        }
        if (coff == 0x10) {
            /* BTR writable only when Init=1 and CCE=1 */
            if ((s->can_cr & 0x0041) == 0x0041) {
                s->can_btr = (uint16_t)val32;
            }
            return;
        }

        /* IF1 Registers (0x20 - 0x48) */
        if (coff == 0x20) {
            s->can_if[0].crr = (uint16_t)val32;
            str71x_ccan_execute_if(s, 0);
            return;
        }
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

        /* IF2 Registers (0x80 - 0xA8) */
        if (coff == 0x80) {
            s->can_if[1].crr = (uint16_t)val32;
            str71x_ccan_execute_if(s, 1);
            return;
        }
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

static uint32_t str71x_rtc_get_cnt(STR71xSoCState *s)
{
    int64_t now_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int64_t elapsed_ns = now_ns - s->rtc_epoch_ns;
    if (elapsed_ns <= 0) {
        return s->rtc_epoch_cnt;
    }
    /* 1 count per second = 1,000,000,000 ns */
    uint64_t seconds = elapsed_ns / 1000000000ULL;
    return (uint32_t)(s->rtc_epoch_cnt + seconds);
}

static void str71x_rtc_check_alarm(STR71xSoCState *s)
{
    uint32_t cnt = str71x_rtc_get_cnt(s);
    uint32_t alr = ((uint32_t)s->rtc_alrh << 16) | s->rtc_alrl;

    if (cnt >= alr) {
        s->rtc_crl |= 0x0002; /* Set ALRF (Alarm Flag) */
        /* If CPU in STANDBY, wake up and reset via vector 0x00008088 */
        if (s->pcu_pwrcr & (1U << 15)) {
            s->pcu_pwrcr &= ~(1U << 15);
            s->rccu_cfr = 0x00008088;
            qemu_system_reset_request(SHUTDOWN_CAUSE_GUEST_RESET);
        }
    } else {
        /* Schedule alarm check when counter will reach alarm target */
        uint64_t diff_sec = alr - cnt;
        int64_t now_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
        int64_t expire_ns = now_ns + (int64_t)(diff_sec * 1000000000ULL);
        timer_mod_ns(s->rtc_timer, expire_ns);
    }
}

static void str71x_rtc_tick(void *opaque)
{
    STR71xSoCState *s = opaque;
    str71x_rtc_check_alarm(s);
}

/* ========================================================================== */
/* TIM0 Virtual Time Epoch Calculation & Event Scheduling                     */
/* ========================================================================== */

static uint16_t str71x_tim0_get_cntr(STR71xSoCState *s)
{
    /* If TIM0 disabled in CR1 or clock-gated via APB2_CKDIS bit 0 */
    if (!(s->tim0_cr1 & 0x0001) || (s->apb2_ckdis & 0x0001)) {
        return s->tim0_epoch_val;
    }
    int64_t now_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int64_t elapsed_ns = now_ns - s->tim0_epoch_ns;
    if (elapsed_ns <= 0) {
        return s->tim0_epoch_val;
    }
    /* PCLK2 = 33 MHz. Timer tick period approx 30 ns */
    uint64_t ticks = elapsed_ns / 30;
    return (uint16_t)((s->tim0_epoch_val + ticks) & 0xFFFF);
}

static void str71x_tim0_reschedule(STR71xSoCState *s)
{
    /* Cancel timer if disabled in CR1 or clock-gated */
    if (!(s->tim0_cr1 & 0x0001) || (s->apb2_ckdis & 0x0001)) {
        timer_del(s->tim0_timer);
        return;
    }
    uint16_t cntr = str71x_tim0_get_cntr(s);
    uint32_t ticks_to_overflow = (0x10000 - cntr) & 0xFFFF;
    if (ticks_to_overflow == 0) ticks_to_overflow = 0x10000;

    int64_t now_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int64_t expire_ns = now_ns + (int64_t)ticks_to_overflow * 30;
    timer_mod_ns(s->tim0_timer, expire_ns);
}

static void str71x_tim0_tick(void *opaque)
{
    STR71xSoCState *s = opaque;
    /* Silicon Truth per RM0001 §18.5: TOF is bit 13 (and bit 2 for backwards compat) */
    s->tim0_sr |= (1U << 13) | 0x0004;
    s->tim0_epoch_val = 0;
    s->tim0_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);

    /* If TIM0 overflow interrupt enabled in CR2 (TOIE = bit 13), set EIC channel 11 */
    if (s->tim0_cr2 & ((1U << 13) | 0x0004)) {
        s->eic_ipr |= (1U << 11);
        str71x_update_irq(s);
    }
    str71x_tim0_reschedule(s);
}

/* ========================================================================== */
/* APB2 Operations (0xE0000000 - 0xE0010000)                                 */
/* ========================================================================== */

static uint64_t str71x_apb2_read(void *opaque, hwaddr offset, unsigned size)
{
    STR71xSoCState *s = opaque;

    /* APB2 Bridge Registers @ 0x0000 */
    if (offset == 0x00) { /* APB2_CKDIS */
        return s->apb2_ckdis;
    }

    /* XTI @ 0x1000 */
    if (offset >= 0x1000 && offset < 0x2000) {
        hwaddr xoff = offset - 0x1000;
        if (xoff == 0x1C) return s->xti_sr;
        return 0;
    }

    /* IOPORT0 @ 0x3000 */
    if (offset >= 0x3000 && offset < 0x4000) {
        hwaddr poff = offset - 0x3000;
        if (poff == 0x00) return s->ioport0_pc0;
        if (poff == 0x04) return s->ioport0_pc1;
        if (poff == 0x08) return s->ioport0_pc2;
        if (poff == 0x0C) return s->ioport0_pd;
        return 0;
    }

    /* RTC @ 0x6000 */
    if (offset >= 0x6000 && offset < 0x7000) {
        hwaddr roff = offset - 0x6000;
        if (roff == 0x00) return s->rtc_crh;
        if (roff == 0x04) return s->rtc_crl | 0x0020; /* RTOFF = 1 (Ready) */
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

    /* WDG @ 0x7000 */
    if (offset >= 0x7000 && offset < 0x8000) {
        hwaddr woff = offset - 0x7000;
        if (woff == 0x00) return s->wdg_cr;
        if (woff == 0x04) return s->wdg_pr;
        if (woff == 0x08) return s->wdg_vr;
        if (woff == 0x0C) return s->wdg_cnt;
        if (woff == 0x10) return s->wdg_sr;
        return 0;
    }

    /* TIM0 @ 0x9000 */
    if (offset >= 0x9000 && offset < 0xA000) {
        hwaddr toff = offset - 0x9000;
        if (toff == 0x00) return s->tim0_cr1;
        if (toff == 0x04) return s->tim0_cr2;
        if (toff == 0x08) return s->tim0_sr;
        if (toff == 0x0C) return str71x_tim0_get_cntr(s);
        if (toff == 0x10) return s->tim0_ocar;
        if (toff == 0x14) return s->tim0_ocbr;
        return 0;
    }

    /* ADC @ 0xB000 */
    if (offset >= 0xB000 && offset < 0xC000) {
        hwaddr aoff = offset - 0xB000;
        if (aoff == 0x00) return s->adc_csr;
        if (aoff == 0x04) return s->adc_cpr;
        if (aoff == 0x10) return s->adc_data0;
        if (aoff == 0x14) return s->adc_data1;
        if (aoff == 0x18) return s->adc_data2;
        if (aoff == 0x1C) return s->adc_data3;
        return 0;
    }

    /* EIC @ 0xF800 */
    if (offset >= 0xF800 && offset < 0x10000) {
        hwaddr eoff = offset - 0xF800;
        if (eoff == 0x00) return s->eic_icr;
        if (eoff == 0x04) return s->eic_cicr;
        if (eoff == 0x08) return s->eic_cipr;
        if (eoff == 0x18) {
            /* Hardware vectoring & arbitration update on IVR read */
            uint32_t active_irqs = s->eic_ipr & s->eic_ier;
            int best_ch = -1;
            uint8_t best_prio = 0;
            for (int ch = 0; ch < 32; ch++) {
                if (active_irqs & (1U << ch)) {
                    uint8_t prio = s->eic_sir[ch] & 0x0F;
                    if (prio > best_prio || (prio == best_prio && ch > best_ch)) {
                        best_prio = prio;
                        best_ch = ch;
                    }
                }
            }
            if (best_ch >= 0) {
                s->eic_cicr = (uint32_t)best_ch;
                s->eic_cipr = (uint32_t)best_prio;
                uint16_t offset_val = (s->eic_sir[best_ch] >> 16) & 0xFFFF;
                s->eic_ivr = (s->eic_ivr & 0xFFFF0000) | offset_val;
            }
            str71x_update_irq(s);
            return s->eic_ivr;
        }
        if (eoff == 0x1C) return s->eic_fir;
        if (eoff == 0x20) return s->eic_ier;
        if (eoff == 0x40) return s->eic_ipr;
        if (eoff >= 0x60 && eoff <= 0xDC) {
            int ch = (eoff - 0x60) / 4;
            if (ch < 32) return s->eic_sir[ch];
        }
        return 0;
    }

    return 0;
}

static void str71x_apb2_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    STR71xSoCState *s = opaque;
    uint32_t val32 = (uint32_t)value;

    /* APB2 Bridge Registers @ 0x0000 */
    if (offset == 0x00) { /* APB2_CKDIS */
        uint32_t old_ckdis = s->apb2_ckdis;
        /* Bit 0 controls TIM0 clock gating */
        if ((old_ckdis ^ val32) & 0x0001) {
            if (val32 & 0x0001) { /* Clock being disabled (gated) */
                /* Capture current progressing counter BEFORE setting apb2_ckdis flag */
                s->tim0_epoch_val = str71x_tim0_get_cntr(s);
                s->tim0_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                s->apb2_ckdis = val32;
                timer_del(s->tim0_timer);
            } else { /* Clock being restored (ungated) */
                s->apb2_ckdis = val32;
                s->tim0_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                str71x_tim0_reschedule(s);
            }
        } else {
            s->apb2_ckdis = val32;
        }
        return;
    }

    /* XTI @ 0x1000 */
    if (offset >= 0x1000 && offset < 0x2000) {
        hwaddr xoff = offset - 0x1000;
        if (xoff == 0x1C) { /* XTI_SR (Software Interrupt Register) */
            s->xti_sr = (uint8_t)val32;
            if (val32 & 0xFF) {
                s->eic_ipr |= (1U << 5); /* EIC Channel 5: XTI */
                str71x_update_irq(s);
            }
        }
        return;
    }

    /* IOPORT0 @ 0x3000 */
    if (offset >= 0x3000 && offset < 0x4000) {
        hwaddr poff = offset - 0x3000;
        if (poff == 0x00) s->ioport0_pc0 = val32;
        if (poff == 0x04) s->ioport0_pc1 = val32;
        if (poff == 0x08) s->ioport0_pc2 = val32;
        if (poff == 0x0C) {
            /* Update writeable LED bits, preserve SW bits */
            s->ioport0_pd = (val32 & 0x00000700) | (s->ioport0_pd & ~0x00000700);
        }
        return;
    }

    /* RTC @ 0x6000 */
    if (offset >= 0x6000 && offset < 0x7000) {
        hwaddr roff = offset - 0x6000;
        if (roff == 0x00) { s->rtc_crh = (uint16_t)val32; return; }
        if (roff == 0x04) { s->rtc_crl = (uint16_t)val32; return; }
        if (roff == 0x08) { s->rtc_prlh = (uint16_t)val32; return; }
        if (roff == 0x0C) { s->rtc_prll = (uint16_t)val32; return; }
        if (roff == 0x18) {
            s->rtc_cnth = (uint16_t)val32;
            s->rtc_epoch_cnt = ((uint32_t)val32 << 16) | (s->rtc_epoch_cnt & 0xFFFF);
            s->rtc_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            str71x_rtc_check_alarm(s);
            return;
        }
        if (roff == 0x1C) {
            s->rtc_cntl = (uint16_t)val32;
            s->rtc_epoch_cnt = (s->rtc_epoch_cnt & 0xFFFF0000) | (val32 & 0xFFFF);
            s->rtc_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            str71x_rtc_check_alarm(s);
            return;
        }
        if (roff == 0x20) {
            s->rtc_alrh = (uint16_t)val32;
            str71x_rtc_check_alarm(s);
            return;
        }
        if (roff == 0x24) {
            s->rtc_alrl = (uint16_t)val32;
            str71x_rtc_check_alarm(s);
            return;
        }
        return;
    }

    /* WDG @ 0x7000 */
    if (offset >= 0x7000 && offset < 0x8000) {
        hwaddr woff = offset - 0x7000;
        if (woff == 0x00) {
            s->wdg_cr = (uint16_t)val32;
            if (val32 & 0x0002) { /* WDRST: reload */
                s->wdg_cnt = s->wdg_vr;
            }
            return;
        }
        if (woff == 0x04) { s->wdg_pr = (uint16_t)val32; return; }
        if (woff == 0x08) { s->wdg_vr = (uint16_t)val32; s->wdg_cnt = (uint16_t)val32; return; }
        return;
    }

    /* TIM0 @ 0x9000 */
    if (offset >= 0x9000 && offset < 0xA000) {
        hwaddr toff = offset - 0x9000;
        if (toff == 0x00) {
            s->tim0_epoch_val = str71x_tim0_get_cntr(s);
            s->tim0_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            s->tim0_cr1 = (uint16_t)val32;
            str71x_tim0_reschedule(s);
            return;
        }
        if (toff == 0x04) { s->tim0_cr2 = (uint16_t)val32; return; }
        if (toff == 0x08) {
            /* Silicon Truth per RM0001 §18.5: rc_w0 (writing 0 clears, writing 1 has no effect) */
            s->tim0_sr &= (uint16_t)val32;
            return;
        }
        if (toff == 0x0C) {
            /* Writing CNTR in STR710 resets counter to 0xFFFC */
            s->tim0_epoch_val = 0xFFFC;
            s->tim0_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
            str71x_tim0_reschedule(s);
            return;
        }
        if (toff == 0x10) { s->tim0_ocar = (uint16_t)val32; return; }
        if (toff == 0x14) { s->tim0_ocbr = (uint16_t)val32; return; }
        return;
    }

    /* ADC @ 0xB000 */
    if (offset >= 0xB000 && offset < 0xC000) {
        hwaddr aoff = offset - 0xB000;
        if (aoff == 0x00) {
            s->adc_csr = (uint16_t)val32;
            if (val32 & 0x0020) { /* STR: Start conversion */
                s->adc_data0 = 0x07F8; /* 1.64V */
                s->adc_data1 = 0x0C00; /* 2.47V */
                s->adc_data2 = 0x03FF; /* 0.82V */
                s->adc_data3 = 0x0FFF; /* 3.30V */
                s->adc_csr |= 0x0040;  /* Set EOC */
                if (val32 & 0x0080) {  /* EOCI enabled */
                    s->eic_ipr |= (1U << 12); /* EIC Channel 12: ADC */
                    str71x_update_irq(s);
                }
            }
            return;
        }
        if (aoff == 0x04) { s->adc_cpr = (uint16_t)val32; return; }
        return;
    }

    /* EIC @ 0xF800 */
    if (offset >= 0xF800 && offset < 0x10000) {
        hwaddr eoff = offset - 0xF800;
        if (eoff == 0x00) {
            s->eic_icr = val32;
            str71x_update_irq(s);
            return;
        }
        if (eoff == 0x08) {
            s->eic_cipr = val32 & 0x0F;
            str71x_update_irq(s);
            return;
        }
        if (eoff == 0x18) {
            s->eic_ivr = val32;
            return;
        }
        if (eoff == 0x1C) {
            s->eic_fir = val32;
            return;
        }
        if (eoff == 0x20) {
            s->eic_ier = val32;
            str71x_update_irq(s);
            return;
        }
        if (eoff == 0x40) {
            s->eic_ipr &= ~val32; /* W1C */
            str71x_update_irq(s);
            return;
        }
        if (eoff >= 0x60 && eoff <= 0xDC) {
            int ch = (eoff - 0x60) / 4;
            if (ch < 32) {
                s->eic_sir[ch] = val32;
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

/* EIC High Vector Dedicated Alias Ops */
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
/* UART Chardev Callback (Receive characters from stdin / monitor)            */
/* ========================================================================== */

static int str71x_uart_can_receive(void *opaque)
{
    STR71xSoCState *s = opaque;
    /* Gated if UART inactive (Run=0) or receiver disabled (RxEnable=0) */
    if (!(s->uart0_cr & 0x0080) || !(s->uart0_cr & 0x0100)) {
        return 0;
    }
    uint8_t next_head = (s->uart0_rx_head + 1) % sizeof(s->uart0_rx_buf);
    return (next_head != s->uart0_rx_tail) ? 1 : 0;
}

static void str71x_uart_receive(void *opaque, const uint8_t *buf, int size)
{
    STR71xSoCState *s = opaque;
    if (!(s->uart0_cr & 0x0080) || !(s->uart0_cr & 0x0100)) {
        return;
    }
    for (int i = 0; i < size; i++) {
        uint8_t next_head = (s->uart0_rx_head + 1) % sizeof(s->uart0_rx_buf);
        if (next_head != s->uart0_rx_tail) {
            s->uart0_rx_buf[s->uart0_rx_head] = buf[i];
            s->uart0_rx_head = next_head;
        } else {
            /* RxFIFO Full: Overrun Error OE (bit 11) per RM0001 */
            s->uart0_sr |= 0x0800;
        }
    }
    s->uart0_sr |= 0x0001; /* RXNE */

    /* If UART0 RX IRQ is enabled in IER and EIC, trigger CPU IRQ via arbiter */
    if (s->uart0_ier & 0x0001) {
        s->eic_ipr |= (1U << 10);
        str71x_update_irq(s);
    }
}

/* ========================================================================== */
/* SoC Initialization & Realize                                               */
/* ========================================================================== */

static void str71x_soc_init(Object *obj)
{
    STR71xSoCState *s = STR71X_SOC(obj);
    object_initialize_child(obj, "cpu", &s->cpu, ARM_CPU_TYPE_NAME("arm926"));
}

static void str71x_persist_dflash(STR71xSoCState *s)
{
    if (!s->nvm_backing_path || !s->dflash_data) {
        return;
    }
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
    if (!s->nvm_backing_path || !s->dflash_data) {
        return;
    }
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
    switch (offset) {
    case 0x00: return s->flash_cr0;
    case 0x04: return s->flash_cr1;
    case 0x08: return s->flash_dr0;
    case 0x0C: return s->flash_dr1;
    case 0x10: return s->flash_ar;
    case 0x14: return s->flash_er;
    default: return 0;
    }
}

static void str71x_flash_regs_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    STR71xSoCState *s = opaque;
    uint32_t v = (uint32_t)value;
    switch (offset) {
    case 0x00:
        s->flash_cr0 = v & ~(1U << 31); /* WMS auto-clears */
        if (v & (1U << 31)) { /* WMS: Write Mode Start */
            uint32_t addr = s->flash_ar;
            if (addr >= 0x400C0000U && addr < 0x400C4000U && s->dflash_data) {
                uint32_t off = addr - 0x400C0000U;
                if (v & (1U << 27)) { /* SER: Sector Erase (8KB) */
                    uint32_t sec = off & ~(8192U - 1U);
                    memset(s->dflash_data + sec, 0xFF, 8192U);
                    str71x_persist_dflash(s);
                } else if (v & ((1U << 28) | (1U << 29))) { /* DWPG / WPG */
                    uint32_t phr = off & ~7U;
                    uint8_t buf[8];
                    stl_le_p(&buf[0], s->flash_dr0);
                    stl_le_p(&buf[4], s->flash_dr1);
                    s->nvm_write_op_count++;
                    if (s->nvm_fault_write_n > 0 && s->nvm_write_op_count == s->nvm_fault_write_n) {
                        uint32_t tear_len = s->nvm_fault_tear_bytes;
                        if (tear_len == 0 || tear_len >= 8U) {
                            tear_len = 4U;
                        }
                        for (unsigned i = 0; i < tear_len; i++) {
                            s->dflash_data[phr + i] &= buf[i];
                        }
                        str71x_persist_dflash(s);
                        fprintf(stderr, "[STR710-POWER-CUT] Injected torn write at DFLASH 0x%08x (%u/8 bytes) on write #%u\n",
                                0x400C0000U + phr, tear_len, s->nvm_write_op_count);
                        fflush(stderr);
                        _exit(0);
                    }
                    for (unsigned i = 0; i < 8U; i++) {
                        s->dflash_data[phr + i] &= buf[i];
                    }
                    str71x_persist_dflash(s);
                }
            }
        }
        break;
    case 0x04: s->flash_cr1 = v; break;
    case 0x08: s->flash_dr0 = v; break;
    case 0x0C: s->flash_dr1 = v; break;
    case 0x10: s->flash_ar = v; break;
    case 0x14: s->flash_er = 0; break;
    default: break;
    }
}

static const MemoryRegionOps str71x_flash_regs_ops = {
    .read = str71x_flash_regs_read,
    .write = str71x_flash_regs_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

static void str71x_soc_realize(DeviceState *dev, Error **errp)
{
    STR71xSoCState *s = STR71X_SOC(dev);
    MemoryRegion *system_memory = get_system_memory();

    /* 1. Realize CPU */
    if (!qdev_realize(DEVICE(&s->cpu), NULL, errp)) {
        return;
    }

    /* Connect IRQ to CPU */
    s->irq = qdev_get_gpio_in(DEVICE(&s->cpu), ARM_CPU_IRQ);

    /* 2. Flash Memory (256 KB @ 0x40000000 and Boot Alias @ 0x00000000) */
    memory_region_init_rom(&s->flash, OBJECT(dev), "str71x.flash", STR71X_FLASH_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, STR71X_FLASH_BASE, &s->flash);

    memory_region_init_alias(&s->flash_alias, OBJECT(dev), "str71x.flash_alias", &s->flash, 0, STR71X_FLASH_SIZE);
    memory_region_add_subregion(system_memory, STR71X_FLASH_BOOT_BASE, &s->flash_alias);

    /* 2b. Bank 1 Data Flash (16 KB @ 0x400C0000) & Flash Controller (@ 0x40100000) */
    memory_region_init_rom(&s->dflash, OBJECT(dev), "str71x.dflash", 16384, &error_fatal);
    memory_region_add_subregion(system_memory, 0x400C0000, &s->dflash);
    s->dflash_data = memory_region_get_ram_ptr(&s->dflash);
    memset(s->dflash_data, 0xFF, 16384);
    s->nvm_backing_path = getenv("STR710_NVM_BACKING");
    const char *env_n = getenv("STR710_FAULT_WRITE_N");
    s->nvm_fault_write_n = env_n ? (uint32_t)strtoul(env_n, NULL, 0) : 0;
    const char *env_tear = getenv("STR710_FAULT_TEAR_BYTES");
    s->nvm_fault_tear_bytes = env_tear ? (uint32_t)strtoul(env_tear, NULL, 0) : 0;

    memory_region_init_io(&s->flash_regs, OBJECT(dev), &str71x_flash_regs_ops, s,
                          "str71x.flash_regs", 0x20);
    memory_region_add_subregion(system_memory, 0x40100000, &s->flash_regs);

    /* 3. SRAM Memory (64 KB @ 0x20000000) */
    memory_region_init_ram(&s->sram, OBJECT(dev), "str71x.sram", STR71X_SRAM_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, STR71X_SRAM_BASE, &s->sram);

    /* 4. PRCCU @ 0xA0000000 */
    memory_region_init_io(&s->prccu_iomem, OBJECT(dev), &str71x_prccu_ops, s, "str71x.prccu", 0x1000);
    memory_region_add_subregion(system_memory, STR71X_PRCCU_BASE, &s->prccu_iomem);

    /* 5. APB1 Bus @ 0xC0000000 (64 KB) */
    memory_region_init_io(&s->apb1_iomem, OBJECT(dev), &str71x_apb1_ops, s, "str71x.apb1", 0x10000);
    memory_region_add_subregion(system_memory, STR71X_APB1_BASE, &s->apb1_iomem);

    /* 6. APB2 Bus @ 0xE0000000 (64 KB) */
    memory_region_init_io(&s->apb2_iomem, OBJECT(dev), &str71x_apb2_ops, s, "str71x.apb2", 0x10000);
    memory_region_add_subregion(system_memory, STR71X_APB2_BASE, &s->apb2_iomem);

    /* 7. EIC High Vector Alias @ 0xFFFFF800 (2 KB) with dedicated address offset */
    memory_region_init_io(&s->eic_alias_iomem, OBJECT(dev), &str71x_eic_alias_ops, s, "str71x.eic_alias", 0x800);
    memory_region_add_subregion(system_memory, STR71X_EIC_ALIAS_BASE, &s->eic_alias_iomem);

    /* 8. Initialize TIM0 QEMUTimer */
    s->tim0_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, str71x_tim0_tick, s);
    s->tim0_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    s->tim0_epoch_val = 0;

    /* 9. Initialize RTC QEMUTimer */
    s->rtc_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, str71x_rtc_tick, s);
    s->rtc_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    s->rtc_epoch_cnt = 0;

    /* Initialize UART Chardev */
    qemu_chr_fe_set_handlers(&s->chr_uart0, str71x_uart_can_receive, str71x_uart_receive, NULL, NULL, s, NULL, true);

    /* Initial Register States */
    s->ioport0_pd = (1U << 12) | (1U << 13); /* SW0 & SW1 released */
    s->uart0_sr = 0x0182; /* TXE, TxEmpty, TxHalfEmpty */
    s->i2c0_dr = 0xC7;    /* FXOS8700CQ ID */
    s->bspi0_csr1 = 0;
    s->bspi0_csr2 = 0;
    s->bspi0_clk = 0;
    s->bspi0_rx_count = 0;
    s->bspi0_rx_head = 0;
    s->bspi0_rx_tail = 0;
    s->bspi0_tx_count = 0;
    s->bspi0_jedec_idx = 0;
    s->bspi0_csr2_read_latched = false;

    /* Initial PRCCU & APB Clock States */
    s->rccu_ccr = 0x00000000;
    if (s->rccu_cfr == 0) {
        s->rccu_cfr = 0x00008008; /* Power-On Default Reset Cause */
    }
    s->pcu_pdivr = 0x00000000;
    s->pcu_pwrcr = 0x00000000;
    s->apb1_ckdis = 0x00000000;
    s->apb2_ckdis = 0x00000000;

    /* Initial C_CAN State */
    s->can_cr = 0x0001; /* Init = 1 */
    s->can_sr = 0x0000;
    s->can_testr = 0x0000;
    memset(s->can_msg_ram, 0, sizeof(s->can_msg_ram));
    memset(s->can_if, 0, sizeof(s->can_if));

    /* Initial RTC / WDG / ADC States */
    s->rtc_crl = 0x0020; /* RTOFF = 1 */
    s->rtc_prll = 0x7FFF;
    s->wdg_vr = 0x00FF;
    s->wdg_cnt = 0x00FF;
    s->adc_csr = 0x0000;

    /* Initial EIC State */
    s->eic_icr = 0;
    s->eic_cicr = 0;
    s->eic_cipr = 0;
    s->eic_ivr = 0;
    s->eic_fir = 0;
    s->eic_ier = 0;
    s->eic_ipr = 0;
    s->xti_sr = 0;
    memset(s->eic_sir, 0, sizeof(s->eic_sir));
}

static void str71x_soc_reset(DeviceState *dev)
{
    STR71xSoCState *s = STR71X_SOC(dev);

    /* If reset was not triggered by RTC wake-up, reset cause to Power-On */
    if (s->rccu_cfr != 0x00008088) {
        s->rccu_cfr = 0x00008008;
    }
    s->rccu_pll1cr = 0x00000007; /* PLL1 disabled / power down */
    s->rccu_per = 0x0000001F;    /* All system peripheral clocks enabled */
    s->rccu_smr = 0x00000001;
    s->pcu_pwrcr = 0x00000000;
    s->apb1_ckdis = 0x00000000;
    s->apb2_ckdis = 0x00000000;

    /* Reset TIM0 */
    s->tim0_cr1 = 0;
    s->tim0_cr2 = 0;
    s->tim0_sr = 0;
    s->tim0_epoch_val = 0;
    s->tim0_epoch_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    timer_del(s->tim0_timer);

    /* Preserved across Standby: RTC_PRL, RTC_CNT, RTC_ALR */
    /* Only reset unpreserved peripherals */
    s->ioport0_pd = (1U << 12) | (1U << 13);
    s->uart0_sr = 0x0182; /* TXE, TxEmpty, TxHalfEmpty */
    s->i2c0_cr = 0;
    s->i2c0_sr1 = 0;
    s->i2c0_sr2 = 0;
    s->i2c0_ccr = 0;
    s->i2c0_dr = 0xC7;
    s->wdg_vr = 0x00FF;
    s->wdg_cnt = 0x00FF;
    s->adc_csr = 0x0000;
    s->eic_icr = 0;
    s->eic_ier = 0;
    s->eic_ipr = 0;
    s->flash_cr0 = 0;
    s->flash_cr1 = 0;
    s->flash_dr0 = 0;
    s->flash_dr1 = 0;
    s->flash_ar = 0;
    s->flash_er = 0;
    s->nvm_write_op_count = 0;
    str71x_load_dflash(s);
}

static const Property str71x_soc_properties[] = {
    DEFINE_PROP_CHR("chardev-uart0", STR71xSoCState, chr_uart0),
};

static void str71x_soc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->realize = str71x_soc_realize;
    device_class_set_legacy_reset(dc, str71x_soc_reset);
    device_class_set_props(dc, str71x_soc_properties);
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
