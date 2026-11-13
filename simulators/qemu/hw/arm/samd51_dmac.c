/*
 * Microchip ATSAMD51 Direct Memory Access Controller (DMAC) Model for QEMU
 *
 * Silicon Architecture: Cortex-M4F, 32 channels, SRAM in-memory descriptors
 * Base: 0x4100A000, 5 dedicated IRQ lines (DMAC_0..3 and DMAC_OTHER)
 *
 * Adheres strictly to Microchip silicon descriptor arithmetic and write-back invariants.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd51_dmac.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/bswap.h"
#include "system/dma.h"

static void samd51_dmac_update_irqs(SAMD51DmacState *s)
{
    bool level[5] = { false };

    for (unsigned ch = 0; ch < SAMD51_DMAC_CHANNELS; ch++) {
        unsigned out = (ch < 4) ? ch : 4;
        if (s->ch[ch].intflag & s->ch[ch].inten & DMAC_INT_MASK) {
            level[out] = true;
        }
    }

    for (unsigned i = 0; i < 5; i++) {
        qemu_set_irq(s->irq[i], level[i]);
    }
}

static uint32_t dmac_stride(uint16_t btctrl, bool source, unsigned beat_bytes)
{
    bool increment = btctrl & (source ? BT_SRCINC : BT_DSTINC);
    bool step_on_src = !!(btctrl & BT_STEPSEL);
    unsigned step = (btctrl >> 13) & 7;

    if (!increment) {
        return 0;
    }
    return beat_bytes << ((source == step_on_src) ? step : 0);
}

static bool dmac_fetch_descriptor(SAMD51DmacState *s, uint32_t addr, DmacChannel *c)
{
    uint8_t raw[SAMD51_DMAC_DESC_SIZE];

    /* Must be 16-byte (128-bit) aligned on physical silicon */
    if (addr & (SAMD51_DMAC_DESC_SIZE - 1)) {
        qemu_log_mask(LOG_GUEST_ERROR, "SAMD51 DMAC: Unaligned descriptor fetch 0x%08" PRIx32 "\n", addr);
        c->status |= DMAC_CHSTATUS_FERR;
        c->intflag |= DMAC_INT_TERR;
        return false;
    }

    if (dma_memory_read(s->dma_as, addr, raw, sizeof(raw), MEMTXATTRS_UNSPECIFIED) != MEMTX_OK) {
        qemu_log_mask(LOG_GUEST_ERROR, "SAMD51 DMAC: Bus error fetching descriptor from 0x%08" PRIx32 "\n", addr);
        c->status |= DMAC_CHSTATUS_FERR;
        c->intflag |= DMAC_INT_TERR;
        return false;
    }

    c->btctrl   = lduw_le_p(raw + 0);
    c->btcnt    = lduw_le_p(raw + 2);
    c->srcaddr  = ldl_le_p(raw + 4);
    c->dstaddr  = ldl_le_p(raw + 8);
    c->descaddr = ldl_le_p(raw + 12);

    if (!(c->btctrl & BT_VALID)) {
        c->status |= DMAC_CHSTATUS_FERR;
        c->intflag |= DMAC_INT_SUSP;
        return false;
    }

    return true;
}

static bool dmac_writeback_descriptor(SAMD51DmacState *s, unsigned ch, const DmacChannel *c)
{
    uint8_t raw[SAMD51_DMAC_DESC_SIZE];
    uint32_t addr;

    if (s->wrbaddr & (SAMD51_DMAC_DESC_SIZE - 1)) {
        qemu_log_mask(LOG_GUEST_ERROR, "SAMD51 DMAC: Unaligned WRBADDR 0x%08" PRIx32 "\n", s->wrbaddr);
        return false;
    }

    addr = s->wrbaddr + ch * SAMD51_DMAC_DESC_SIZE;

    stw_le_p(raw + 0, c->btctrl);
    stw_le_p(raw + 2, c->btcnt);
    stl_le_p(raw + 4, c->srcaddr);
    stl_le_p(raw + 8, c->dstaddr);
    stl_le_p(raw + 12, c->descaddr);

    if (dma_memory_write(s->dma_as, addr, raw, sizeof(raw), MEMTXATTRS_UNSPECIFIED) != MEMTX_OK) {
        qemu_log_mask(LOG_GUEST_ERROR, "SAMD51 DMAC: Bus error writing back descriptor to 0x%08" PRIx32 "\n", addr);
        return false;
    }

    return true;
}

static void samd51_dmac_run_channel(SAMD51DmacState *s, unsigned ch)
{
    DmacChannel *c = &s->ch[ch];
    uint32_t desc_addr;
    bool is_initial = true;

    if (!(s->ctrl & DMAC_CTRL_DMAENABLE) || !(c->ctrla & DMAC_CHCTRLA_ENABLE)) {
        return;
    }

    c->status |= DMAC_CHSTATUS_BUSY;
    c->status &= ~DMAC_CHSTATUS_PEND;

    desc_addr = s->baseaddr + ch * SAMD51_DMAC_DESC_SIZE;

    while (true) {
        if (is_initial) {
            if (!dmac_fetch_descriptor(s, desc_addr, c)) {
                c->status &= ~DMAC_CHSTATUS_BUSY;
                samd51_dmac_update_irqs(s);
                return;
            }
            is_initial = false;
        }

        unsigned beat_enc = (c->btctrl >> 8) & 3;
        unsigned beat_bytes = 1U << beat_enc;
        uint32_t src_stride = dmac_stride(c->btctrl, true, beat_bytes);
        uint32_t dst_stride = dmac_stride(c->btctrl, false, beat_bytes);

        /* Transfer beats in block */
        while (c->btcnt > 0) {
            uint8_t buf[4] = { 0 };
            uint32_t src = c->srcaddr - (uint32_t)c->btcnt * src_stride;
            uint32_t dst = c->dstaddr - (uint32_t)c->btcnt * dst_stride;

            if (dma_memory_read(s->dma_as, src, buf, beat_bytes, MEMTXATTRS_UNSPECIFIED) != MEMTX_OK) {
                c->intflag |= DMAC_INT_TERR;
                c->status &= ~DMAC_CHSTATUS_BUSY;
                dmac_writeback_descriptor(s, ch, c);
                samd51_dmac_update_irqs(s);
                return;
            }

            /* Silicon Truth check: Direct DMA write into Read-Only Flash/ROM space
             * (< 0x20000000) violates bus mastering rules. Flash programming requires
             * NVMCTRL command sequences. Direct writes must trigger DMAC_INT_TERR. */
            if (dst < 0x20000000 || dma_memory_write(s->dma_as, dst, buf, beat_bytes, MEMTXATTRS_UNSPECIFIED) != MEMTX_OK) {
                c->intflag |= DMAC_INT_TERR;
                c->status &= ~DMAC_CHSTATUS_BUSY;
                dmac_writeback_descriptor(s, ch, c);
                samd51_dmac_update_irqs(s);
                return;
            }

            c->btcnt--;
        }

        /* Block transfer complete */
        if (c->descaddr == 0) {
            /* Chain terminated */
            c->btctrl &= ~BT_VALID;
            dmac_writeback_descriptor(s, ch, c);

            c->status &= ~DMAC_CHSTATUS_BUSY;
            c->ctrla &= ~DMAC_CHCTRLA_ENABLE; /* Channel disables on completion */
            c->intflag |= DMAC_INT_TCMPL;
            samd51_dmac_update_irqs(s);
            break;
        } else {
            /* Next linked descriptor in SRAM */
            desc_addr = c->descaddr;
            dmac_writeback_descriptor(s, ch, c);
            if (!dmac_fetch_descriptor(s, desc_addr, c)) {
                c->status &= ~DMAC_CHSTATUS_BUSY;
                samd51_dmac_update_irqs(s);
                return;
            }
        }
    }
}

void samd51_dmac_trigger(SAMD51DmacState *s, unsigned trigger_src)
{
    if (trigger_src == 0) {
        return;
    }

    for (unsigned ch = 0; ch < SAMD51_DMAC_CHANNELS; ch++) {
        uint32_t ch_trig = (s->ch[ch].ctrla >> 8) & 0x7F;
        if ((s->ch[ch].ctrla & DMAC_CHCTRLA_ENABLE) && (ch_trig == trigger_src)) {
            samd51_dmac_run_channel(s, ch);
        }
    }
}

static uint64_t samd51_dmac_read(void *opaque, hwaddr addr, unsigned size)
{
    SAMD51DmacState *s = opaque;

    /* Global Registers */
    if (addr < 0x40) {
        switch (addr) {
        case DMAC_CTRL:
            return s->ctrl;
        case DMAC_CRCCTRL:
            return s->crcctrl;
        case DMAC_CRCDATAIN:
            return s->crcdatain;
        case DMAC_CRCCHKSUM:
            return s->crcchksum;
        case DMAC_CRCSTATUS:
            return s->crcstatus;
        case DMAC_DBGCTRL:
            return s->dbgctrl;
        case DMAC_SWTRIGCTRL:
            return s->swtrigctrl;
        case DMAC_PRICTRL0:
            return s->prictrl0;
        case DMAC_INTPEND: {
            uint16_t pend = 0;
            for (unsigned ch = 0; ch < SAMD51_DMAC_CHANNELS; ch++) {
                if (s->ch[ch].intflag & s->ch[ch].inten) {
                    pend |= (1U << (ch < 16 ? ch : 15));
                }
            }
            return pend;
        }
        case DMAC_INTSTATUS: {
            uint32_t stat = 0;
            for (unsigned ch = 0; ch < SAMD51_DMAC_CHANNELS; ch++) {
                if (s->ch[ch].intflag & s->ch[ch].inten) {
                    stat |= (1U << ch);
                }
            }
            return stat;
        }
        case DMAC_BUSYCH: {
            uint32_t busy = 0;
            for (unsigned ch = 0; ch < SAMD51_DMAC_CHANNELS; ch++) {
                if (s->ch[ch].status & DMAC_CHSTATUS_BUSY) {
                    busy |= (1U << ch);
                }
            }
            return busy;
        }
        case DMAC_PENDCH: {
            uint32_t p = 0;
            for (unsigned ch = 0; ch < SAMD51_DMAC_CHANNELS; ch++) {
                if (s->ch[ch].status & DMAC_CHSTATUS_PEND) {
                    p |= (1U << ch);
                }
            }
            return p;
        }
        case DMAC_ACTIVE:
            return 0;
        case DMAC_BASEADDR:
            return s->baseaddr;
        case DMAC_WRBADDR:
            return s->wrbaddr;
        default:
            return 0;
        }
    }

    /* Channel Clusters: 0x40 + ch * 0x10 */
    unsigned ch = (addr - 0x40) / 0x10;
    unsigned offset = (addr - 0x40) % 0x10;

    if (ch >= SAMD51_DMAC_CHANNELS) {
        return 0;
    }

    DmacChannel *c = &s->ch[ch];

    switch (offset) {
    case DMAC_CH_CHCTRLA:
        return c->ctrla;
    case DMAC_CH_CHCTRLB:
        return c->ctrlb;
    case DMAC_CH_CHPRILVL:
        return c->prilvl;
    case DMAC_CH_CHEVCTRL:
        return c->evctrl;
    case DMAC_CH_CHINTENCLR:
    case DMAC_CH_CHINTENSET:
        return c->inten;
    case DMAC_CH_CHINTFLAG:
        return c->intflag;
    case DMAC_CH_CHSTATUS:
        return c->status;
    default:
        return 0;
    }
}

static void samd51_dmac_write(void *opaque, hwaddr addr, uint64_t val64, unsigned size)
{
    SAMD51DmacState *s = opaque;
    uint32_t val = (uint32_t)val64;

    /* Global Registers */
    if (addr < 0x40) {
        switch (addr) {
        case DMAC_CTRL:
            if (val & DMAC_CTRL_SWRST) {
                device_cold_reset(DEVICE(s));
                return;
            }
            s->ctrl = val & 0x0F07;
            break;
        case DMAC_CRCCTRL:
            s->crcctrl = val & 0xFFFF;
            break;
        case DMAC_CRCDATAIN:
            s->crcdatain = val;
            break;
        case DMAC_CRCCHKSUM:
            s->crcchksum = val;
            break;
        case DMAC_CRCSTATUS:
            s->crcstatus = val & 0x07;
            break;
        case DMAC_DBGCTRL:
            s->dbgctrl = val & 0x01;
            break;
        case DMAC_SWTRIGCTRL:
            s->swtrigctrl = val;
            for (unsigned ch = 0; ch < SAMD51_DMAC_CHANNELS; ch++) {
                if (val & (1U << ch)) {
                    s->swtrigctrl &= ~(1U << ch); /* Hardware auto-clears */
                    samd51_dmac_run_channel(s, ch);
                }
            }
            break;
        case DMAC_PRICTRL0:
            s->prictrl0 = val;
            break;
        case DMAC_BASEADDR:
            s->baseaddr = val & ~0x0F; /* 16-byte aligned */
            break;
        case DMAC_WRBADDR:
            s->wrbaddr = val & ~0x0F; /* 16-byte aligned */
            break;
        default:
            break;
        }
        return;
    }

    /* Channel Clusters */
    unsigned ch = (addr - 0x40) / 0x10;
    unsigned offset = (addr - 0x40) % 0x10;

    if (ch >= SAMD51_DMAC_CHANNELS) {
        return;
    }

    DmacChannel *c = &s->ch[ch];

    switch (offset) {
    case DMAC_CH_CHCTRLA:
        if (val & DMAC_CHCTRLA_SWRST) {
            memset(c, 0, sizeof(*c));
            samd51_dmac_update_irqs(s);
            return;
        }
        c->ctrla = val;
        break;
    case DMAC_CH_CHCTRLB:
        c->ctrlb = val & 0x07;
        break;
    case DMAC_CH_CHPRILVL:
        c->prilvl = val & 0x03;
        break;
    case DMAC_CH_CHEVCTRL:
        c->evctrl = val & 0xFF;
        break;
    case DMAC_CH_CHINTENCLR:
        c->inten &= ~(val & DMAC_INT_MASK);
        samd51_dmac_update_irqs(s);
        break;
    case DMAC_CH_CHINTENSET:
        c->inten |= (val & DMAC_INT_MASK);
        samd51_dmac_update_irqs(s);
        break;
    case DMAC_CH_CHINTFLAG:
        c->intflag &= ~(val & DMAC_INT_MASK); /* W1C */
        samd51_dmac_update_irqs(s);
        break;
    case DMAC_CH_CHSTATUS:
        c->status &= ~(val & 0x0F);
        break;
    default:
        break;
    }
}

static const MemoryRegionOps samd51_dmac_ops = {
    .read = samd51_dmac_read,
    .write = samd51_dmac_write,
    .endianness = DEVICE_NATIVE_ENDIAN,
    .impl = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void samd51_dmac_reset(DeviceState *dev)
{
    SAMD51DmacState *s = SAMD51_DMAC(dev);

    s->ctrl = 0;
    s->crcctrl = 0;
    s->crcdatain = 0;
    s->crcchksum = 0;
    s->crcstatus = 0;
    s->dbgctrl = 0;
    s->swtrigctrl = 0;
    s->prictrl0 = 0x40404040;
    s->baseaddr = 0;
    s->wrbaddr = 0;

    memset(s->ch, 0, sizeof(s->ch));

    samd51_dmac_update_irqs(s);
}

static void samd51_dmac_realize(DeviceState *dev, Error **errp)
{
    SAMD51DmacState *s = SAMD51_DMAC(dev);

    s->dma_as = &address_space_memory;

    memory_region_init_io(&s->iomem, OBJECT(s), &samd51_dmac_ops, s,
                          "samd51-dmac", 0x240);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->iomem);

    for (unsigned i = 0; i < 5; i++) {
        sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->irq[i]);
    }
}

static const VMStateDescription vmstate_samd51_dmac_channel = {
    .name = "samd51_dmac_channel",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(ctrla, DmacChannel),
        VMSTATE_UINT8(ctrlb, DmacChannel),
        VMSTATE_UINT8(prilvl, DmacChannel),
        VMSTATE_UINT8(evctrl, DmacChannel),
        VMSTATE_UINT8(inten, DmacChannel),
        VMSTATE_UINT8(intflag, DmacChannel),
        VMSTATE_UINT8(status, DmacChannel),
        VMSTATE_UINT16(btctrl, DmacChannel),
        VMSTATE_UINT16(btcnt, DmacChannel),
        VMSTATE_UINT32(srcaddr, DmacChannel),
        VMSTATE_UINT32(dstaddr, DmacChannel),
        VMSTATE_UINT32(descaddr, DmacChannel),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_samd51_dmac = {
    .name = "samd51_dmac",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(ctrl, SAMD51DmacState),
        VMSTATE_UINT16(crcctrl, SAMD51DmacState),
        VMSTATE_UINT32(crcdatain, SAMD51DmacState),
        VMSTATE_UINT32(crcchksum, SAMD51DmacState),
        VMSTATE_UINT8(crcstatus, SAMD51DmacState),
        VMSTATE_UINT8(dbgctrl, SAMD51DmacState),
        VMSTATE_UINT32(swtrigctrl, SAMD51DmacState),
        VMSTATE_UINT32(prictrl0, SAMD51DmacState),
        VMSTATE_UINT32(baseaddr, SAMD51DmacState),
        VMSTATE_UINT32(wrbaddr, SAMD51DmacState),
        VMSTATE_STRUCT_ARRAY(ch, SAMD51DmacState, SAMD51_DMAC_CHANNELS, 1,
                             vmstate_samd51_dmac_channel, DmacChannel),
        VMSTATE_END_OF_LIST()
    }
};

static void samd51_dmac_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = samd51_dmac_realize;
    device_class_set_legacy_reset(dc, samd51_dmac_reset);
    dc->vmsd = &vmstate_samd51_dmac;
}

static const TypeInfo samd51_dmac_info = {
    .name          = TYPE_SAMD51_DMAC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMD51DmacState),
    .class_init    = samd51_dmac_class_init,
};

static void samd51_dmac_register_types(void)
{
    type_register_static(&samd51_dmac_info);
}

type_init(samd51_dmac_register_types)
