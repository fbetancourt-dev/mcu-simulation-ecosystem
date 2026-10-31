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
#include "hw/arm/str71x_soc.h"
#include "hw/core/qdev-properties-system.h"
#include "hw/core/irq.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* ========================================================================== */
/* PRCCU Operations (0xA0000000)                                              */
/* ========================================================================== */

static uint64_t str71x_prccu_read(void *opaque, hwaddr offset, unsigned size)
{
    STR71xSoCState *s = opaque;
    if (offset == 0x00) {
        return s->bootcr;
    }
    return 0;
}

static void str71x_prccu_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    STR71xSoCState *s = opaque;
    if (offset == 0x00) {
        s->bootcr = (uint32_t)value;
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

    /* I2C0 @ 0x1000 */
    if (offset == 0x1014) { /* I2C0_DR */
        return s->i2c0_dr;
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
            if (s->uart0_rx_head == s->uart0_rx_tail) {
                s->uart0_sr &= ~0x0001; /* Clear RXNE */
            }
            return ch;
        }
        if (uoff == 0x0C) return s->uart0_cr;
        if (uoff == 0x10) return s->uart0_ier;
        if (uoff == 0x14) { /* SR */
            uint16_t sr = s->uart0_sr | 0x0002; /* TXE always ready */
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
        if (boff == 0x0C) return s->bspi0_csr2;
        if (boff == 0x10) return s->bspi0_clk;
        return 0;
    }

    /* USB @ 0x8800 */
    if (offset >= 0x8800 && offset < 0x9000) {
        hwaddr uoff = offset - 0x8800;
        if (uoff == 0x40) return s->usb_cntr;
        return 0;
    }

    /* CAN @ 0x9000 */
    if (offset >= 0x9000 && offset < 0xA000) {
        hwaddr coff = offset - 0x9000;
        if (coff == 0x00) return s->can_cr;
        if (coff == 0x08) return s->can_testr;
        return 0;
    }

    return 0;
}

static void str71x_apb1_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    STR71xSoCState *s = opaque;
    uint32_t val32 = (uint32_t)value;

    /* I2C0 @ 0x1000 */
    if (offset == 0x1000) {
        /* Enable / Control */
    } else if (offset == 0x1014) {
        s->i2c0_dr = 0xC7; /* Simulated sensor response */
    }

    /* UART0 @ 0x4000 */
    if (offset >= 0x4000 && offset < 0x5000) {
        hwaddr uoff = offset - 0x4000;
        if (uoff == 0x00) {
            s->uart0_br = val32;
        } else if (uoff == 0x04) { /* TxBUFR */
            uint8_t ch = (uint8_t)(val32 & 0xFF);
            if (qemu_chr_fe_backend_connected(&s->chr_uart0)) {
                qemu_chr_fe_write_all(&s->chr_uart0, &ch, 1);
            }
            s->uart0_sr |= 0x0002; /* TXE */
        } else if (uoff == 0x0C) {
            s->uart0_cr = val32;
        } else if (uoff == 0x10) {
            s->uart0_ier = val32;
        }
        return;
    }

    /* BSPI0 @ 0x7000 (10-word TX/RX FIFO) */
    if (offset >= 0x7000 && offset < 0x8000) {
        hwaddr boff = offset - 0x7000;
        if (boff == 0x04) { /* TxR: Push into BSPI0 FIFO */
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
                /* Loopback: push into RX FIFO */
                if (s->bspi0_rx_count < 10) {
                    s->bspi0_rx_fifo[s->bspi0_rx_head] = tx;
                    s->bspi0_rx_head = (s->bspi0_rx_head + 1) % 10;
                    s->bspi0_rx_count++;
                    s->bspi0_csr2 |= 0x10; /* RFNE */
                    if (s->bspi0_rx_count == 10) {
                        s->bspi0_csr2 |= 0x04; /* RFF (RX FIFO Full) */
                        s->bspi0_csr2 |= 0x08; /* TFF (TX FIFO Full) */
                    }
                }
            }
            return;
        }
        if (boff == 0x08) {
            s->bspi0_csr1 = (uint16_t)val32;
            return;
        }
        if (boff == 0x0C) {
            s->bspi0_csr2 = (uint16_t)val32;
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
        if (uoff == 0x40) s->usb_cntr = val32;
        return;
    }

    /* CAN @ 0x9000 */
    if (offset >= 0x9000 && offset < 0xA000) {
        hwaddr coff = offset - 0x9000;
        if (coff == 0x00) s->can_cr = val32;
        if (coff == 0x08) s->can_testr = val32;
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
/* APB2 Operations (0xE0000000 - 0xE0010000)                                 */
/* ========================================================================== */

static uint64_t str71x_apb2_read(void *opaque, hwaddr offset, unsigned size)
{
    STR71xSoCState *s = opaque;

    /* IOPORT0 @ 0x3000 */
    if (offset >= 0x3000 && offset < 0x4000) {
        hwaddr poff = offset - 0x3000;
        if (poff == 0x00) return s->ioport0_pc0;
        if (poff == 0x04) return s->ioport0_pc1;
        if (poff == 0x08) return s->ioport0_pc2;
        if (poff == 0x0C) return s->ioport0_pd;
        return 0;
    }

    /* TIM0 @ 0x9000 */
    if (offset >= 0x9000 && offset < 0xA000) {
        hwaddr toff = offset - 0x9000;
        if (toff == 0x00) return s->tim0_cr1;
        if (toff == 0x10) return s->tim0_ocar;
        if (toff == 0x14) return s->tim0_ocbr;
        return 0;
    }

    /* EIC @ 0xF800 */
    if (offset >= 0xF800 && offset < 0x10000) {
        hwaddr eoff = offset - 0xF800;
        if (eoff == 0x00) return s->eic_icr;
        if (eoff == 0x20) return s->eic_ier;
        if (eoff == 0x40) return s->eic_ipr;
        return 0;
    }

    return 0;
}

static void str71x_apb2_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    STR71xSoCState *s = opaque;
    uint32_t val32 = (uint32_t)value;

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

    /* TIM0 @ 0x9000 */
    if (offset >= 0x9000 && offset < 0xA000) {
        hwaddr toff = offset - 0x9000;
        if (toff == 0x00) s->tim0_cr1 = val32;
        if (toff == 0x10) s->tim0_ocar = val32;
        if (toff == 0x14) s->tim0_ocbr = val32;
        return;
    }

    /* EIC @ 0xF800 */
    if (offset >= 0xF800 && offset < 0x10000) {
        hwaddr eoff = offset - 0xF800;
        if (eoff == 0x00) s->eic_icr = val32;
        if (eoff == 0x20) s->eic_ier = val32;
        if (eoff == 0x40) {
            s->eic_ipr &= ~val32; /* W1C */
            if (!s->eic_ipr) {
                qemu_set_irq(s->irq, 0);
            }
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

/* ========================================================================== */
/* UART Chardev Callback (Receive characters from stdin / monitor)            */
/* ========================================================================== */

static int str71x_uart_can_receive(void *opaque)
{
    STR71xSoCState *s = opaque;
    uint8_t next_head = (s->uart0_rx_head + 1) % sizeof(s->uart0_rx_buf);
    return (next_head != s->uart0_rx_tail) ? 1 : 0;
}

static void str71x_uart_receive(void *opaque, const uint8_t *buf, int size)
{
    STR71xSoCState *s = opaque;
    for (int i = 0; i < size; i++) {
        uint8_t next_head = (s->uart0_rx_head + 1) % sizeof(s->uart0_rx_buf);
        if (next_head != s->uart0_rx_tail) {
            s->uart0_rx_buf[s->uart0_rx_head] = buf[i];
            s->uart0_rx_head = next_head;
        }
    }
    s->uart0_sr |= 0x0001; /* RXNE */

    /* If UART0 RX IRQ is enabled in IER and EIC, trigger CPU IRQ */
    if ((s->uart0_ier & 0x0001) && (s->eic_icr & 0x0001)) {
        s->eic_ipr |= (1U << 10);
        qemu_set_irq(s->irq, 1);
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

    /* 7. EIC High Vector Alias @ 0xFFFFF800 (2 KB) */
    memory_region_init_io(&s->eic_alias_iomem, OBJECT(dev), &str71x_apb2_ops, s, "str71x.eic_alias", 0x800);
    memory_region_add_subregion(system_memory, STR71X_EIC_ALIAS_BASE, &s->eic_alias_iomem);

    /* Initialize UART Chardev */
    qemu_chr_fe_set_handlers(&s->chr_uart0, str71x_uart_can_receive, str71x_uart_receive, NULL, NULL, s, NULL, true);

    /* Initial Register States */
    s->ioport0_pd = (1U << 12) | (1U << 13); /* SW0 & SW1 released */
    s->uart0_sr = 0x0002; /* TXE */
    s->i2c0_dr = 0xC7;    /* FXOS8700CQ ID */
    s->bspi0_csr1 = 0;
    s->bspi0_csr2 = 0;
    s->bspi0_clk = 0;
    s->bspi0_rx_count = 0;
    s->bspi0_rx_head = 0;
    s->bspi0_rx_tail = 0;
    s->bspi0_tx_count = 0;
    s->bspi0_jedec_idx = 0;
}

static const Property str71x_soc_properties[] = {
    DEFINE_PROP_CHR("chardev-uart0", STR71xSoCState, chr_uart0),
};

static void str71x_soc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->realize = str71x_soc_realize;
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
