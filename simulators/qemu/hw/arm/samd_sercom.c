/*
 * Microchip SAMD Unified SERCOM Controller Model for QEMU
 *
 * Implements USART, SPI Master/Slave, and I2C Master operating modes.
 * Enforces hardware silicon invariants: CTRLA enable protection,
 * non-W1C DRE/RXC flags, and dedicated DMA triggers.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_sercom.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/qdev-properties-system.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

static uint8_t sercom_get_mode(SAMDSercomState *s)
{
    return (s->ctrla >> SERCOM_CTRLA_MODE_SHIFT) & 0x07;
}

static void samd_sercom_update_irq(SAMDSercomState *s)
{
    uint8_t mode = sercom_get_mode(s);
    bool dre = false, txc = false, rxc = false, err = false;

    if (mode == SERCOM_MODE_I2C_MASTER) {
        bool mb = (s->inten & SERCOM_I2C_INT_MB) && (s->intflag & SERCOM_I2C_INT_MB);
        bool sb = (s->inten & SERCOM_I2C_INT_SB) && (s->intflag & SERCOM_I2C_INT_SB);
        err = (s->inten & SERCOM_INT_ERROR) && (s->intflag & SERCOM_INT_ERROR);

        if (s->is_samd51) {
            qemu_set_irq(s->irq[0], mb);
            qemu_set_irq(s->irq[1], sb);
            qemu_set_irq(s->irq[2], false);
            qemu_set_irq(s->irq[3], err);
        } else {
            qemu_set_irq(s->irq[0], mb || sb || err);
        }
        return;
    }

    /* USART & SPI Modes */
    dre = (s->inten & SERCOM_INT_DRE) && (s->intflag & SERCOM_INT_DRE);
    txc = (s->inten & SERCOM_INT_TXC) && (s->intflag & SERCOM_INT_TXC);
    rxc = (s->inten & SERCOM_INT_RXC) && (s->intflag & SERCOM_INT_RXC);
    err = (s->inten & SERCOM_INT_ERROR) && (s->intflag & SERCOM_INT_ERROR);

    if (s->is_samd51) {
        qemu_set_irq(s->irq[0], dre);
        qemu_set_irq(s->irq[1], txc);
        qemu_set_irq(s->irq[2], rxc);
        qemu_set_irq(s->irq[3], err);
    } else {
        qemu_set_irq(s->irq[0], dre || txc || rxc || err);
    }

    /* DMA triggers are level-sensitive and independent of INTEN */
    qemu_set_irq(s->dma_tx_trig, (s->intflag & SERCOM_INT_DRE) != 0);
    qemu_set_irq(s->dma_rx_trig, (s->intflag & SERCOM_INT_RXC) != 0);
}

static void samd_sercom_reset(DeviceState *dev)
{
    SAMDSercomState *s = SAMD_SERCOM(dev);

    s->ctrla = 0;
    s->ctrlb = 0;
    s->ctrlc = 0;
    s->baud = 0;
    s->inten = 0;
    s->intflag = SERCOM_INT_DRE; /* Data Register Empty on reset */
    s->status = 0; /* I2C BUSSTATE = UNKNOWN (0) on reset */
    s->syncbusy = 0;
    s->addr = 0;
    s->data = 0;
    s->dbgctrl = 0;

    s->rx_head = 0;
    s->rx_tail = 0;
    s->rx_count = 0;
    s->spi_shift_reg = 0;

    samd_sercom_update_irq(s);
}

static int samd_sercom_can_receive(void *opaque)
{
    SAMDSercomState *s = opaque;
    uint8_t mode = sercom_get_mode(s);

    if (!(s->ctrla & SERCOM_CTRLA_ENABLE) || !(s->ctrlb & SERCOM_CTRLB_RXEN)) {
        return 0;
    }
    if (mode != SERCOM_MODE_USART_EXT && mode != SERCOM_MODE_USART_INT) {
        return 0;
    }
    return (s->rx_count < SAMD_SERCOM_FIFO_SIZE) ? 1 : 0;
}

static void samd_sercom_receive(void *opaque, const uint8_t *buf, int size)
{
    SAMDSercomState *s = opaque;

    if (!(s->ctrla & SERCOM_CTRLA_ENABLE) || !(s->ctrlb & SERCOM_CTRLB_RXEN)) {
        return;
    }

    for (int i = 0; i < size; i++) {
        if (s->rx_count < SAMD_SERCOM_FIFO_SIZE) {
            s->rx_fifo[s->rx_head] = buf[i];
            s->rx_head = (s->rx_head + 1) % SAMD_SERCOM_FIFO_SIZE;
            s->rx_count++;
            s->intflag |= SERCOM_INT_RXC;
        } else {
            s->status |= (1U << 2); /* BUFOVF */
            s->intflag |= SERCOM_INT_ERROR;
            break;
        }
    }

    samd_sercom_update_irq(s);
}

static uint64_t samd_sercom_read(void *opaque, hwaddr offset, unsigned size)
{
    SAMDSercomState *s = opaque;
    uint32_t val = 0;
    uint8_t mode = sercom_get_mode(s);

    switch (offset) {
    case SERCOM_CTRLA:
        val = s->ctrla;
        break;
    case SERCOM_CTRLB:
        val = s->ctrlb;
        break;
    case SERCOM_CTRLC:
        val = s->is_samd51 ? s->ctrlc : 0;
        break;
    case SERCOM_BAUD:
        val = s->baud;
        break;
    case SERCOM_INTENCLR:
    case SERCOM_INTENSET:
        val = s->inten;
        break;
    case SERCOM_INTFLAG:
        val = s->intflag;
        break;
    case SERCOM_STATUS:
        val = s->status;
        break;
    case SERCOM_SYNCBUSY:
        val = s->syncbusy;
        break;
    case SERCOM_ADDR:
        val = s->addr;
        break;
    case SERCOM_DATA:
        if (mode == SERCOM_MODE_SPI_MASTER || mode == SERCOM_MODE_SPI_SLAVE) {
            val = s->data;
            s->intflag &= ~SERCOM_INT_RXC; /* Reading DATA clears RXC */
            samd_sercom_update_irq(s);
        } else if (mode == SERCOM_MODE_I2C_MASTER) {
            val = s->data;
            s->intflag &= ~SERCOM_I2C_INT_SB; /* Reading DATA clears SB */
            samd_sercom_update_irq(s);
        } else {
            /* USART */
            if (s->rx_count > 0) {
                val = s->rx_fifo[s->rx_tail];
                s->rx_tail = (s->rx_tail + 1) % SAMD_SERCOM_FIFO_SIZE;
                s->rx_count--;
                if (s->rx_count == 0) {
                    s->intflag &= ~SERCOM_INT_RXC;
                }
                samd_sercom_update_irq(s);
                qemu_chr_fe_accept_input(&s->chr);
            } else {
                val = 0;
            }
        }
        break;
    case SERCOM_DBGCTRL:
        val = s->dbgctrl;
        break;
    default:
        break;
    }

    return val;
}

static void samd_sercom_write(void *opaque, hwaddr offset, uint64_t val64, unsigned size)
{
    SAMDSercomState *s = opaque;
    uint32_t val = (uint32_t)val64;
    uint8_t mode = sercom_get_mode(s);

    switch (offset) {
    case SERCOM_CTRLA:
        if (val & SERCOM_CTRLA_SWRST) {
            samd_sercom_reset(DEVICE(s));
            return;
        }
        /* Enable protection: if ENABLE is set, only ENABLE and SWRST can be modified */
        if (s->ctrla & SERCOM_CTRLA_ENABLE) {
            uint32_t preserved = s->ctrla & ~((1U << 1) | (1U << 0));
            uint32_t new_enable = val & (1U << 1);
            val = preserved | new_enable;
        }
        /* State cleanup on disable transition (ENABLE: 1 -> 0) */
        if ((s->ctrla & SERCOM_CTRLA_ENABLE) && !(val & SERCOM_CTRLA_ENABLE)) {
            s->intflag &= ~(SERCOM_INT_DRE | SERCOM_INT_RXC | SERCOM_INT_TXC);
            if (mode == SERCOM_MODE_I2C_MASTER) {
                s->status &= ~(0x03 << 4); /* Reset BUSSTATE to UNKNOWN (0) */
                s->intflag &= ~(SERCOM_I2C_INT_MB | SERCOM_I2C_INT_SB);
            }
            s->rx_count = 0;
            s->rx_head = 0;
            s->rx_tail = 0;
            samd_sercom_update_irq(s);
        }
        s->ctrla = val;
        break;
    case SERCOM_CTRLB:
        if (mode == SERCOM_MODE_SPI_MASTER || mode == SERCOM_MODE_SPI_SLAVE) {
            /* Silicon Truth: Disabling receiver (RXEN=0) clears BUFOVF */
            if (!(val & SERCOM_CTRLB_RXEN)) {
                s->status &= ~(1U << 2);
            }
        } else if (mode == SERCOM_MODE_I2C_MASTER) {
            /* Silicon Truth: CTRLB.CMD = 0x03 (Stop condition) releases bus ownership to IDLE */
            uint8_t cmd = (val >> 16) & 0x03;
            if (cmd == 0x03 || (val & (1U << 17))) {
                if (((s->status >> 4) & 0x03) == I2C_BUSSTATE_OWNER) {
                    s->status &= ~(0x03 << 4);
                    s->status |= (I2C_BUSSTATE_IDLE << 4);
                }
            }
        } else if (mode == SERCOM_MODE_USART_INT || mode == SERCOM_MODE_USART_EXT) {
            /* LIN Master Header Command (CTRLB.LINCMD[25:24] == 0x2, FORM[27:24] == 0x2) */
            uint8_t lincmd = (val >> 24) & 0x03;
            uint8_t form = (s->ctrla >> 24) & 0x0F;
            if (lincmd == 0x02) {
                if ((s->ctrla & SERCOM_CTRLA_ENABLE) && (val & SERCOM_CTRLB_TXEN) && form == 0x02) {
                    uint8_t lin_hdr[2] = { 0x00, 0x55 };
                    qemu_chr_fe_write_all(&s->chr, lin_hdr, 2);
                    s->intflag |= SERCOM_INT_TXC;
                    samd_sercom_update_irq(s);
                }
                val &= ~(0x03U << 24); /* LINCMD auto-clears */
            }
        }
        s->ctrlb = val;
        break;
    case SERCOM_CTRLC:
        if (s->is_samd51) {
            s->ctrlc = val;
        }
        break;
    case SERCOM_BAUD:
        /* Enable-protected */
        if (s->ctrla & SERCOM_CTRLA_ENABLE) {
            return;
        }
        s->baud = val;
        break;
    case SERCOM_INTENCLR:
        s->inten &= ~(uint8_t)val;
        samd_sercom_update_irq(s);
        break;
    case SERCOM_INTENSET:
        s->inten |= (uint8_t)val;
        samd_sercom_update_irq(s);
        break;
    case SERCOM_INTFLAG:
        if (mode == SERCOM_MODE_I2C_MASTER) {
            s->intflag &= ~(val & 0xFF);
        } else {
            /* DRE (bit 0) and RXC (bit 2) are NOT clearable by software W1C */
            uint8_t w1c_mask = val & ~(SERCOM_INT_DRE | SERCOM_INT_RXC);
            s->intflag &= ~w1c_mask;
        }
        samd_sercom_update_irq(s);
        break;
    case SERCOM_STATUS:
        if (mode == SERCOM_MODE_I2C_MASTER) {
            /* Software forces BUSSTATE (bits 5:4) to IDLE (1) */
            uint16_t busstate = (val >> 4) & 0x03;
            if (busstate != 0) {
                s->status &= ~(0x03 << 4);
                s->status |= (busstate << 4);
            }
        } else {
            /* Silicon Truth: BUFOVF (bit 2) is Write-1-to-Clear (W1C) in SPI/USART */
            if (val & (1U << 2)) {
                s->status &= ~(1U << 2);
            }
        }
        break;
    case SERCOM_SYNCBUSY:
        /* Silicon Truth: SYNCBUSY is strictly Read-Only */
        qemu_log_mask(LOG_GUEST_ERROR, "samd_sercom: SYNCBUSY is read only\n");
        return;
    case SERCOM_ADDR:
        if (!(s->ctrla & SERCOM_CTRLA_ENABLE)) {
            return;
        }
        if (mode == SERCOM_MODE_I2C_MASTER) {
            uint16_t busstate = (s->status >> 4) & 0x03;
            /* Silicon Truth: Writing ADDR when BUSSTATE is UNKNOWN sets BUSERR and MB without taking ownership */
            if (busstate == I2C_BUSSTATE_UNKNOWN) {
                s->status |= (1U << 0); /* STATUS.BUSERR = 1 */
                s->intflag |= SERCOM_I2C_INT_MB;
                samd_sercom_update_irq(s);
                return;
            }
            /* Silicon Truth: Address transmission rejected if bus is not IDLE or OWNER */
            if (busstate != I2C_BUSSTATE_IDLE && busstate != I2C_BUSSTATE_OWNER) {
                qemu_log_mask(LOG_GUEST_ERROR,
                              "SERCOM I2C: ADDR write rejected: BUSSTATE is neither IDLE nor OWNER\n");
                return;
            }
            s->addr = val;
            /* Address sent: master takes bus ownership and triggers MB */
            s->status &= ~(0x03 << 4);
            s->status |= (I2C_BUSSTATE_OWNER << 4);
            s->intflag |= SERCOM_I2C_INT_MB;
            samd_sercom_update_irq(s);
        } else {
            s->addr = val;
        }
        break;
    case SERCOM_DATA:
        if (!(s->ctrla & SERCOM_CTRLA_ENABLE)) {
            return;
        }
        if (mode == SERCOM_MODE_SPI_MASTER || mode == SERCOM_MODE_SPI_SLAVE) {
            uint32_t tx_val = val;
            uint32_t rx_val = 0;

            bool sd_handled = false;
            uint8_t sd_rx = virtual_sd_spi_transfer(&s->sd_spi, (uint8_t)tx_val, &sd_handled);
            if (sd_handled || virtual_sd_spi_is_active(&s->sd_spi)) {
                rx_val = sd_rx;
            } else if (s->spi_loopback_enabled) {
                rx_val = tx_val; /* Internal loopback */
            } else if (s->ssi) {
                rx_val = ssi_transfer(s->ssi, tx_val);
            } else {
                rx_val = 0xFF;
            }

            s->intflag |= SERCOM_INT_TXC | SERCOM_INT_DRE;
            if (s->ctrlb & SERCOM_CTRLB_RXEN) {
                if (s->intflag & SERCOM_INT_RXC) {
                    /* Silicon Truth: Second RX before reading DATA causes BUFOVF and ERROR */
                    s->status |= (1U << 2); /* STATUS.BUFOVF = 1 */
                    s->intflag |= SERCOM_INT_ERROR;
                    qemu_log_mask(LOG_GUEST_ERROR,
                                  "SERCOM SPI: Receive buffer overrun! BUFOVF and ERROR asserted\n");
                } else {
                    s->data = rx_val;
                    s->intflag |= SERCOM_INT_RXC;
                }
            }
            samd_sercom_update_irq(s);
        } else if (mode == SERCOM_MODE_I2C_MASTER) {
            s->data = val;
            s->intflag |= SERCOM_I2C_INT_MB;
            samd_sercom_update_irq(s);
        } else {
            /* USART Mode (including RS-485 TXPO=0x3 Auto-TE/DE) */
            if (s->ctrlb & SERCOM_CTRLB_TXEN) {
                uint8_t byte = (uint8_t)val;
                qemu_chr_fe_write_all(&s->chr, &byte, 1);
                s->intflag |= SERCOM_INT_TXC | SERCOM_INT_DRE;
                samd_sercom_update_irq(s);
            } else {
                qemu_log_mask(LOG_GUEST_ERROR,
                              "SERCOM USART: DATA write rejected while TXEN=0\n");
            }
        }
        break;
    case SERCOM_DBGCTRL:
        s->dbgctrl = (uint8_t)val;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps samd_sercom_ops = {
    .read = samd_sercom_read,
    .write = samd_sercom_write,
    .endianness = DEVICE_NATIVE_ENDIAN,
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void samd_sercom_realize(DeviceState *dev, Error **errp)
{
    SAMDSercomState *s = SAMD_SERCOM(dev);

    memory_region_init_io(&s->iomem, OBJECT(s), &samd_sercom_ops, s,
                          "samd-sercom", 0x400);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->iomem);

    for (int i = 0; i < 4; i++) {
        sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->irq[i]);
    }
    sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->dma_rx_trig);
    sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->dma_tx_trig);

    s->ssi = ssi_create_bus(dev, "ssi");

    qemu_chr_fe_set_handlers(&s->chr, samd_sercom_can_receive,
                             samd_sercom_receive, NULL, NULL,
                             s, NULL, true);
}

static const Property samd_sercom_properties[] = {
    DEFINE_PROP_CHR("chardev", SAMDSercomState, chr),
    DEFINE_PROP_BOOL("is-samd51", SAMDSercomState, is_samd51, false),
    DEFINE_PROP_BOOL("spi-loopback", SAMDSercomState, spi_loopback_enabled, true),
};

static const VMStateDescription vmstate_samd_sercom = {
    .name = "samd_sercom",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(ctrla, SAMDSercomState),
        VMSTATE_UINT32(ctrlb, SAMDSercomState),
        VMSTATE_UINT32(ctrlc, SAMDSercomState),
        VMSTATE_UINT32(baud, SAMDSercomState),
        VMSTATE_UINT8(inten, SAMDSercomState),
        VMSTATE_UINT8(intflag, SAMDSercomState),
        VMSTATE_UINT16(status, SAMDSercomState),
        VMSTATE_UINT32(syncbusy, SAMDSercomState),
        VMSTATE_UINT32(addr, SAMDSercomState),
        VMSTATE_UINT32(data, SAMDSercomState),
        VMSTATE_UINT8(dbgctrl, SAMDSercomState),
        VMSTATE_UINT8_ARRAY(rx_fifo, SAMDSercomState, SAMD_SERCOM_FIFO_SIZE),
        VMSTATE_UINT32(rx_head, SAMDSercomState),
        VMSTATE_UINT32(rx_tail, SAMDSercomState),
        VMSTATE_UINT32(rx_count, SAMDSercomState),
        VMSTATE_END_OF_LIST()
    }
};

static void samd_sercom_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = samd_sercom_realize;
    device_class_set_legacy_reset(dc, samd_sercom_reset);
    device_class_set_props(dc, samd_sercom_properties);
    dc->vmsd = &vmstate_samd_sercom;
}

static const TypeInfo samd_sercom_info = {
    .name          = TYPE_SAMD_SERCOM,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMDSercomState),
    .class_init    = samd_sercom_class_init,
};

static void samd_sercom_register_types(void)
{
    type_register_static(&samd_sercom_info);
}

type_init(samd_sercom_register_types)
