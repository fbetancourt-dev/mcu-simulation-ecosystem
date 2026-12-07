/*
 * Microchip SAM E70 Extensible DMA Controller (XDMAC) Implementation
 *
 * Implements 24 channels with autonomous memory-to-memory and peripheral transfers.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/sam_xdmac.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "system/memory.h"
#include "system/address-spaces.h"

/* Global Register Offsets */
#define XDMAC_GTYPE 0x00
#define XDMAC_GCFG  0x04
#define XDMAC_GWAC  0x08
#define XDMAC_GIE   0x0C
#define XDMAC_GID   0x10
#define XDMAC_GIM   0x14
#define XDMAC_GIS   0x18
#define XDMAC_GE    0x1C
#define XDMAC_GD    0x20
#define XDMAC_GS    0x24
#define XDMAC_GRS   0x28
#define XDMAC_GWS   0x2C
#define XDMAC_GRWS  0x30
#define XDMAC_GRWR  0x34
#define XDMAC_GSWR  0x38
#define XDMAC_GSWS  0x3C

#define XDMAC_CH_BASE 0x50
#define XDMAC_CH_SIZE 0x40

/* Channel Register Offsets within Channel Block */
#define XDMAC_CIE     0x00
#define XDMAC_CID     0x04
#define XDMAC_CIM     0x08
#define XDMAC_CIS     0x0C
#define XDMAC_CSA     0x10
#define XDMAC_CDA     0x14
#define XDMAC_CNDA    0x18
#define XDMAC_CNDC    0x1C
#define XDMAC_CUBC    0x20
#define XDMAC_CBC     0x24
#define XDMAC_CC      0x28
#define XDMAC_CDSMSP  0x2C
#define XDMAC_CSUS    0x30
#define XDMAC_CDUS    0x34

/* CIS Interrupt Bits */
#define XDMAC_CIS_BIS (1U << 0)
#define XDMAC_CIS_LIS (1U << 1)
#define XDMAC_CIS_DIS (1U << 2)
#define XDMAC_CIS_FBE (1U << 3)
#define XDMAC_CIS_RBE (1U << 4)
#define XDMAC_CIS_WBE (1U << 5)
#define XDMAC_CIS_RO  (1U << 6)

static void sam_xdmac_update_irq(SamXDMACState *s)
{
    s->gis = 0;
    for (int i = 0; i < SAM_XDMAC_NUM_CHANNELS; i++) {
        if (s->ch[i].cis & s->ch[i].cim) {
            s->gis |= (1U << i);
        }
    }

    bool active = (s->gis & s->gim) != 0;
    qemu_set_irq(s->irq, active ? 1 : 0);
}

/* Performs transfer steps for a given channel */
static void sam_xdmac_transfer_channel(SamXDMACState *s, int ch_idx, bool peripheral_req)
{
    SamXDMACChannel *c = &s->ch[ch_idx];

    if (!(s->gs & (1U << ch_idx))) {
        return;
    }

    /* Descriptor-only start per DS60001527D §36.5.4.3 when CUBC.UBLEN == 0 */
    uint32_t ublen = c->cubc & 0x00FFFFFF;
    if (ublen == 0 && (c->cndc & 0x01U) && (c->cnda & ~0x3U)) {
        uint32_t desc_addr = c->cnda & ~0x3U;
        uint32_t nd_view = (c->cndc >> 3) & 0x03U;
        bool ndsup = (c->cndc & (1U << 1)) != 0;
        bool nddup = (c->cndc & (1U << 2)) != 0;
        uint32_t next_cnda = 0, w1 = 0, w2 = 0, w3 = 0, w4 = 0;
        address_space_read(&address_space_memory, desc_addr, MEMTXATTRS_UNSPECIFIED, &next_cnda, 4);
        address_space_read(&address_space_memory, desc_addr + 4, MEMTXATTRS_UNSPECIFIED, &w1, 4);
        c->cnda = next_cnda;
        c->cubc = w1;
        if (nd_view == 0) {
            address_space_read(&address_space_memory, desc_addr + 8, MEMTXATTRS_UNSPECIFIED, &w2, 4);
            if (ndsup) c->csa = w2;
            if (nddup) c->cda = w2;
        } else {
            address_space_read(&address_space_memory, desc_addr + 8, MEMTXATTRS_UNSPECIFIED, &w2, 4);
            address_space_read(&address_space_memory, desc_addr + 12, MEMTXATTRS_UNSPECIFIED, &w3, 4);
            if (ndsup) c->csa = w2;
            if (nddup) c->cda = w3;
            if (nd_view >= 2) {
                address_space_read(&address_space_memory, desc_addr + 16, MEMTXATTRS_UNSPECIFIED, &w4, 4);
                c->cc = w4;
            }
        }
        /* Update CNDC from MBR_UBC[28:24] (NDE, NSEN, NDEN, NVIEW) per §36.6.2.1 */
        c->cndc = (c->cndc & ~0x1FU) | ((w1 >> 24) & 0x1FU);
        ublen = c->cubc & 0x00FFFFFF;
    }
    if (ublen == 0) {
        return;
    }

    uint32_t dwidth_code = (c->cc >> 11) & 0x03;
    uint32_t width = (dwidth_code == 0) ? 1 : (dwidth_code == 1 ? 2 : 4);
    uint32_t sam_mode = (c->cc >> 16) & 0x03;
    uint32_t dam_mode = (c->cc >> 18) & 0x03;
    uint32_t src_inc = (sam_mode == 1) ? width : 0;
    uint32_t dst_inc = (dam_mode == 1) ? width : 0;
    uint32_t type = c->cc & 0x01; /* 0 = mem2mem, 1 = per2mem/mem2per */

    /* If peripheral mode and not triggered by request line or swreq, wait */
    if (type == 1 && !peripheral_req && !(c->cc & (1U << 6))) {
        return;
    }

    /* For mem2mem, transfer the entire block; for peripheral, transfer 1 unit per request */
    uint32_t transfers = (type == 0) ? ublen : 1;

    for (uint32_t i = 0; i < transfers && ublen > 0; i++) {
        uint32_t data = 0;
        MemTxResult res;

        res = address_space_read(&address_space_memory, c->csa, MEMTXATTRS_UNSPECIFIED,
                                 &data, width);
        if (res != MEMTX_OK) {
            c->cis |= XDMAC_CIS_RBE;
            s->gs &= ~(1U << ch_idx);
            sam_xdmac_update_irq(s);
            return;
        }

        /* Silicon Truth check: Direct DMA write into Read-Only Flash/ROM space
         * (< 0x20000000) violates bus mastering rules. Flash programming requires
         * EEFC command sequences. Direct writes must trigger XDMAC_CIS_WBE. */
        if (c->cda < 0x20000000) {
            c->cis |= XDMAC_CIS_WBE;
            s->gs &= ~(1U << ch_idx);
            sam_xdmac_update_irq(s);
            return;
        }

        res = address_space_write(&address_space_memory, c->cda, MEMTXATTRS_UNSPECIFIED,
                                  &data, width);
        if (res != MEMTX_OK) {
            c->cis |= XDMAC_CIS_WBE;
            s->gs &= ~(1U << ch_idx);
            sam_xdmac_update_irq(s);
            return;
        }

        c->csa += src_inc;
        c->cda += dst_inc;
        ublen--;
    }

    c->cubc = (c->cubc & ~0x00FFFFFF) | ublen;

    /* Check block completion */
    if (ublen == 0) {
        c->cis |= XDMAC_CIS_BIS;
        if ((c->cndc & 0x01U) && (c->cnda & ~0x3U)) {
            uint32_t desc_addr = c->cnda & ~0x3U;
            uint32_t nd_view = (c->cndc >> 3) & 0x03U;
            bool ndsup = (c->cndc & (1U << 1)) != 0;
            bool nddup = (c->cndc & (1U << 2)) != 0;
            uint32_t next_cnda = 0, w1 = 0, w2 = 0, w3 = 0, w4 = 0;
            address_space_read(&address_space_memory, desc_addr, MEMTXATTRS_UNSPECIFIED, &next_cnda, 4);
            address_space_read(&address_space_memory, desc_addr + 4, MEMTXATTRS_UNSPECIFIED, &w1, 4);
            c->cnda = next_cnda;
            c->cubc = w1;
            /* Update CNDC from MBR_UBC[28:24] (NDE, NSEN, NDEN, NVIEW) per §36.6.2.1 */
            c->cndc = (c->cndc & ~0x1FU) | ((w1 >> 24) & 0x1FU);
            if (nd_view == 0) {
                address_space_read(&address_space_memory, desc_addr + 8, MEMTXATTRS_UNSPECIFIED, &w2, 4);
                if (ndsup) c->csa = w2;
                if (nddup) c->cda = w2;
            } else {
                address_space_read(&address_space_memory, desc_addr + 8, MEMTXATTRS_UNSPECIFIED, &w2, 4);
                address_space_read(&address_space_memory, desc_addr + 12, MEMTXATTRS_UNSPECIFIED, &w3, 4);
                if (ndsup) c->csa = w2;
                if (nddup) c->cda = w3;
                if (nd_view >= 2) {
                    address_space_read(&address_space_memory, desc_addr + 16, MEMTXATTRS_UNSPECIFIED, &w4, 4);
                    c->cc = w4;
                    if (nd_view == 3) {
                        uint32_t w5 = 0, w6 = 0, w7 = 0, w8 = 0;
                        address_space_read(&address_space_memory, desc_addr + 20, MEMTXATTRS_UNSPECIFIED, &w5, 4);
                        address_space_read(&address_space_memory, desc_addr + 24, MEMTXATTRS_UNSPECIFIED, &w6, 4);
                        address_space_read(&address_space_memory, desc_addr + 28, MEMTXATTRS_UNSPECIFIED, &w7, 4);
                        address_space_read(&address_space_memory, desc_addr + 32, MEMTXATTRS_UNSPECIFIED, &w8, 4);
                        c->cbc = w5;
                        c->cds_msp = w6;
                        c->csus = w7;
                        c->cdus = w8;
                    }
                }
            }
            c->cis |= XDMAC_CIS_LIS;
            if ((c->cubc & 0x00FFFFFFU) > 0) {
                if ((c->cc & 0x01U) == 0) {
                    sam_xdmac_transfer_channel(s, ch_idx, peripheral_req);
                }
                return;
            }
        }
        s->gs &= ~(1U << ch_idx);
        c->cis |= XDMAC_CIS_DIS;
        sam_xdmac_update_irq(s);
    }
}

/* Handler for peripheral DMA request inputs */
static void sam_xdmac_request_handler(void *opaque, int n, int level)
{
    SamXDMACState *s = opaque;

    if (level <= 0 || n >= SAM_XDMAC_NUM_PERIPHERALS) {
        return;
    }

    /* Find any enabled channel mapped to PERID `n` */
    for (int i = 0; i < SAM_XDMAC_NUM_CHANNELS; i++) {
        if (s->gs & (1U << i)) {
            uint32_t perid = (s->ch[i].cc >> 24) & 0x7F;
            uint32_t type = s->ch[i].cc & 0x01;
            if (type == 1 && perid == (uint32_t)n) {
                sam_xdmac_transfer_channel(s, i, true);
            }
        }
    }
}

static uint64_t sam_xdmac_read(void *opaque, hwaddr offset, unsigned size)
{
    SamXDMACState *s = opaque;

    /* Global Registers */
    if (offset < XDMAC_CH_BASE) {
        switch (offset) {
        case XDMAC_GTYPE: return 0x00000017; /* NB_CH = 23 (24 channels - 1) per DS60001527D §36.6.1.1 */
        case XDMAC_GCFG:  return s->gcfg;
        case XDMAC_GWAC:  return s->gwac;
        case XDMAC_GIM:   return s->gim;
        case XDMAC_GIS:   return s->gis;
        case XDMAC_GS:    return s->gs;
        case XDMAC_GRS:   return s->grs;
        case XDMAC_GWS:   return s->gws;
        case XDMAC_GRWS:  return 0; /* Write-Only per DS60001527D §36.6.1.12 */
        case XDMAC_GSWS:  return s->gsws;
        default:          return 0;
        }
    }

    /* Channel Registers */
    hwaddr ch_space = offset - XDMAC_CH_BASE;
    int ch_idx = ch_space / XDMAC_CH_SIZE;
    hwaddr reg_off = ch_space % XDMAC_CH_SIZE;

    if (ch_idx >= SAM_XDMAC_NUM_CHANNELS) {
        if (offset == 0xFFC) { /* XDMAC_VERSION */
            return 0x00000112U;
        }
        return 0;
    }

    SamXDMACChannel *c = &s->ch[ch_idx];
    switch (reg_off) {
    case XDMAC_CIM:    return c->cim;
    case XDMAC_CIS: {
        uint32_t ret = c->cis;
        c->cis = 0; /* Cleared on read */
        sam_xdmac_update_irq(s);
        return ret;
    }
    case XDMAC_CSA:    return c->csa;
    case XDMAC_CDA:    return c->cda;
    case XDMAC_CNDA:   return c->cnda;
    case XDMAC_CNDC:   return c->cndc;
    case XDMAC_CUBC:   return c->cubc;
    case XDMAC_CBC:    return c->cbc;
    case XDMAC_CC:     return c->cc;
    case XDMAC_CDSMSP: return c->cds_msp;
    case XDMAC_CSUS:   return c->csus;
    case XDMAC_CDUS:   return c->cdus;
    default:           return 0;
    }
}

static void sam_xdmac_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    SamXDMACState *s = opaque;
    uint32_t val32 = (uint32_t)value;

    /* Global Registers */
    if (offset < XDMAC_CH_BASE) {
        switch (offset) {
        case XDMAC_GCFG:
            s->gcfg = val32 & 0x0000010FU;
            break;
        case XDMAC_GWAC:
            s->gwac = val32 & 0x0000FFFFU;
            break;
        case XDMAC_GIE:
            s->gim = (s->gim | val32) & 0x00FFFFFFU;
            sam_xdmac_update_irq(s);
            break;
        case XDMAC_GID:
            s->gim = (s->gim & ~val32) & 0x00FFFFFFU;
            sam_xdmac_update_irq(s);
            break;
        case XDMAC_GE:
            s->gs |= (val32 & 0x00FFFFFFU);
            /* For enabled channels in memory-to-memory mode, trigger transfer */
            for (int i = 0; i < SAM_XDMAC_NUM_CHANNELS; i++) {
                if (val32 & (1U << i)) {
                    if ((s->ch[i].cc & 0x01) == 0) {
                        sam_xdmac_transfer_channel(s, i, false);
                    }
                }
            }
            break;
        case XDMAC_GD:
            s->gs &= ~val32;
            for (int i = 0; i < SAM_XDMAC_NUM_CHANNELS; i++) {
                if (val32 & (1U << i)) {
                    s->ch[i].cis |= XDMAC_CIS_DIS;
                }
            }
            sam_xdmac_update_irq(s);
            break;
        case XDMAC_GRS:
            s->grs = val32;
            break;
        case XDMAC_GWS:
            s->gws = val32;
            break;
        case XDMAC_GRWS:
            s->grws |= val32;
            break;
        case XDMAC_GRWR:
            s->grws &= ~val32;
            break;
        case XDMAC_GSWR:
            s->gsws |= val32;
            for (int i = 0; i < SAM_XDMAC_NUM_CHANNELS; i++) {
                if ((val32 & (1U << i)) && (s->gs & (1U << i))) {
                    sam_xdmac_transfer_channel(s, i, true);
                    s->gsws &= ~(1U << i);
                }
            }
            break;
        case XDMAC_GSWS:
            /* XDMAC_GSWS is Read-Only per DS60001527D §36.6.1.10 */
            break;
        case 0x40: /* XDMAC_GSWF */
            for (int i = 0; i < SAM_XDMAC_NUM_CHANNELS; i++) {
                if (val32 & (1U << i)) {
                    s->ch[i].cis |= (1U << 5); /* FIS: Flush Interrupt Status */
                }
            }
            sam_xdmac_update_irq(s);
            break;
        default:
            break;
        }
        return;
    }

    /* Channel Registers */
    hwaddr ch_space = offset - XDMAC_CH_BASE;
    int ch_idx = ch_space / XDMAC_CH_SIZE;
    hwaddr reg_off = ch_space % XDMAC_CH_SIZE;

    if (ch_idx >= SAM_XDMAC_NUM_CHANNELS) {
        return;
    }

    SamXDMACChannel *c = &s->ch[ch_idx];
    switch (reg_off) {
    case XDMAC_CIE:
        c->cim = (c->cim | val32) & 0x0000007FU;
        sam_xdmac_update_irq(s);
        break;
    case XDMAC_CID:
        c->cim = (c->cim & ~val32) & 0x0000007FU;
        sam_xdmac_update_irq(s);
        break;
    case XDMAC_CSA:
        c->csa = val32;
        break;
    case XDMAC_CDA:
        c->cda = val32;
        break;
    case XDMAC_CNDA:
        c->cnda = val32;
        break;
    case XDMAC_CNDC:
        c->cndc = val32 & 0x0000001FU;
        break;
    case XDMAC_CUBC:
        c->cubc = val32 & 0x00FFFFFFU;
        break;
    case XDMAC_CBC:
        c->cbc = val32 & 0x00000FFFU;
        break;
    case XDMAC_CC:
        c->cc = val32 & 0x7FEF7FF7U;
        break;
    case XDMAC_CDSMSP:
        c->cds_msp = val32;
        break;
    case XDMAC_CSUS:
        c->csus = val32 & 0x00FFFFFFU;
        break;
    case XDMAC_CDUS:
        c->cdus = val32 & 0x00FFFFFFU;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps sam_xdmac_ops = {
    .read = sam_xdmac_read,
    .write = sam_xdmac_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void sam_xdmac_reset(DeviceState *dev)
{
    SamXDMACState *s = SAM_XDMAC(dev);

    s->gcfg = 0;
    s->gwac = 0;
    s->gim = 0;
    s->gis = 0;
    s->gs = 0;
    s->grs = 0;
    s->gws = 0;
    s->grws = 0;
    s->gsws = 0;

    memset(s->ch, 0, sizeof(s->ch));
    qemu_set_irq(s->irq, 0);
}

static void sam_xdmac_init(Object *obj)
{
    SamXDMACState *s = SAM_XDMAC(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &sam_xdmac_ops, s,
                          "sam.xdmac", 0x1000);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);

    qdev_init_gpio_in_named(DEVICE(s), sam_xdmac_request_handler,
                            "request", SAM_XDMAC_NUM_PERIPHERALS);
}

static const VMStateDescription vmstate_sam_xdmac_channel = {
    .name = "sam_xdmac_channel",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(cie, SamXDMACChannel),
        VMSTATE_UINT32(cid, SamXDMACChannel),
        VMSTATE_UINT32(cim, SamXDMACChannel),
        VMSTATE_UINT32(cis, SamXDMACChannel),
        VMSTATE_UINT32(csa, SamXDMACChannel),
        VMSTATE_UINT32(cda, SamXDMACChannel),
        VMSTATE_UINT32(cnda, SamXDMACChannel),
        VMSTATE_UINT32(cndc, SamXDMACChannel),
        VMSTATE_UINT32(cubc, SamXDMACChannel),
        VMSTATE_UINT32(cbc, SamXDMACChannel),
        VMSTATE_UINT32(cc, SamXDMACChannel),
        VMSTATE_UINT32(cds_msp, SamXDMACChannel),
        VMSTATE_UINT32(csus, SamXDMACChannel),
        VMSTATE_UINT32(cdus, SamXDMACChannel),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_sam_xdmac = {
    .name = "sam_xdmac",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(gcfg, SamXDMACState),
        VMSTATE_UINT32(gwac, SamXDMACState),
        VMSTATE_UINT32(gim, SamXDMACState),
        VMSTATE_UINT32(gis, SamXDMACState),
        VMSTATE_UINT32(gs, SamXDMACState),
        VMSTATE_UINT32(grs, SamXDMACState),
        VMSTATE_UINT32(gws, SamXDMACState),
        VMSTATE_UINT32(grws, SamXDMACState),
        VMSTATE_UINT32(gsws, SamXDMACState),
        VMSTATE_STRUCT_ARRAY(ch, SamXDMACState, SAM_XDMAC_NUM_CHANNELS, 1,
                             vmstate_sam_xdmac_channel, SamXDMACChannel),
        VMSTATE_END_OF_LIST()
    }
};

static void sam_xdmac_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, sam_xdmac_reset);
    dc->vmsd = &vmstate_sam_xdmac;
}

static const TypeInfo sam_xdmac_info = {
    .name          = TYPE_SAM_XDMAC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamXDMACState),
    .instance_init = sam_xdmac_init,
    .class_init    = sam_xdmac_class_init,
};

static void sam_xdmac_register_types(void)
{
    type_register_static(&sam_xdmac_info);
}

type_init(sam_xdmac_register_types)
