/*
 * NXP Kinetis Enhanced Direct Memory Access (eDMA) Controller Implementation
 *
 * Implements 16 Channels with Transfer Control Descriptors (TCDs)
 * Executes autonomous memory-to-memory and peripheral transfers via address_space_memory.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/kinetis_edma.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "system/memory.h"
#include "system/address-spaces.h"

/* eDMA Register Offsets */
#define EDMA_CR       0x0000
#define EDMA_ES       0x0004
#define EDMA_ERQ      0x000C
#define EDMA_EEI      0x0014
#define EDMA_CEEI     0x0018
#define EDMA_SEEI     0x0019
#define EDMA_CERQ     0x001A
#define EDMA_SERQ     0x001B
#define EDMA_CDNE     0x001C
#define EDMA_SSRT     0x001D
#define EDMA_CERR     0x001E
#define EDMA_CINT     0x001F
#define EDMA_INT      0x0024
#define EDMA_ERR      0x002C
#define EDMA_HRS      0x0034

#define EDMA_TCD_BASE 0x1000
#define EDMA_TCD_SIZE 0x20 /* 32 bytes per channel */

/* TCD Control and Status Register (CSR) Bits */
#define TCD_CSR_START      (1U << 0)
#define TCD_CSR_INTMAJOR   (1U << 1)
#define TCD_CSR_INTHALF    (1U << 2)
#define TCD_CSR_DREQ       (1U << 3)
#define TCD_CSR_ESG        (1U << 4)
#define TCD_CSR_MAJORELINK (1U << 5)
#define TCD_CSR_ACTIVE     (1U << 6)
#define TCD_CSR_DONE       (1U << 7)

static void kinetis_edma_update_irq(KinetisEDMAState *s, int ch)
{
    bool level = (s->int_status & (1U << ch)) != 0;
    qemu_set_irq(s->irq[ch], level ? 1 : 0);
}

static void kinetis_edma_update_err_irq(KinetisEDMAState *s)
{
    bool level = (s->err_status & s->eei) != 0;
    qemu_set_irq(s->irq_err, level ? 1 : 0);
}

/* Helper to convert TCD struct to 8 x 32-bit raw words */
static uint32_t kinetis_edma_get_tcd_word(const KinetisEDMATCD *tcd, int word_idx)
{
    switch (word_idx) {
    case 0: return tcd->saddr;
    case 1: return ((uint32_t)(uint16_t)tcd->soff) | (((uint32_t)tcd->attr) << 16);
    case 2: return tcd->nbytes;
    case 3: return (uint32_t)tcd->slast;
    case 4: return tcd->daddr;
    case 5: return ((uint32_t)(uint16_t)tcd->doff) | (((uint32_t)tcd->citer) << 16);
    case 6: return (uint32_t)tcd->dlast_sga;
    case 7: return ((uint32_t)tcd->csr) | (((uint32_t)tcd->biter) << 16);
    default: return 0;
    }
}

/* Helper to update TCD struct from 8 x 32-bit raw words */
static void kinetis_edma_set_tcd_word(KinetisEDMATCD *tcd, int word_idx, uint32_t val32)
{
    switch (word_idx) {
    case 0: tcd->saddr = val32; break;
    case 1:
        tcd->soff = (int16_t)(val32 & 0xFFFF);
        tcd->attr = (uint16_t)(val32 >> 16);
        break;
    case 2: tcd->nbytes = val32; break;
    case 3: tcd->slast = (int32_t)val32; break;
    case 4: tcd->daddr = val32; break;
    case 5:
        tcd->doff = (int16_t)(val32 & 0xFFFF);
        tcd->citer = (uint16_t)(val32 >> 16);
        break;
    case 6: tcd->dlast_sga = (int32_t)val32; break;
    case 7:
        tcd->csr = (uint16_t)(val32 & 0xFFFF);
        tcd->biter = (uint16_t)(val32 >> 16);
        break;
    default: break;
    }
}

/* Executes an autonomous hardware DMA transfer for channel `ch` */
static void kinetis_edma_execute_channel(KinetisEDMAState *s, int ch)
{
    KinetisEDMATCD *tcd = &s->tcd[ch];

    /* Check if eDMA engine is halted via DMA_CR[HALT] (Bit 2) */
    if (s->cr & (1U << 2)) {
        return;
    }

    /* Decode TCDn_NBYTES: MLOFFNO (32-bit linear) vs MLOFFYES (10-bit NBYTES + 20-bit signed MLOFF)
     * Bit 31: SMLOE (Source Minor Loop Offset Enable)
     * Bit 30: DMLOE (Destination Minor Loop Offset Enable)
     */
    bool smloe = (tcd->nbytes & (1U << 31)) != 0;
    bool dmloe = (tcd->nbytes & (1U << 30)) != 0;
    uint32_t actual_nbytes;
    int32_t mloff = 0;

    if (smloe || dmloe) {
        actual_nbytes = tcd->nbytes & 0x03FF; /* 10-bit byte count [9:0] */
        /* Extract 20-bit signed offset [29:10] with two's complement sign-extension */
        mloff = ((int32_t)(tcd->nbytes << 2)) >> 12;
    } else {
        actual_nbytes = tcd->nbytes;
    }

    if (actual_nbytes == 0 || tcd->citer == 0) {
        return;
    }

    tcd->csr |= TCD_CSR_ACTIVE;

    /* Decode transfer size from ATTR:
     * ATTR[2:0] = SSIZE (0=8b, 1=16b, 2=32b, 4=16B, 5=32B)
     * ATTR[10:8] = DSIZE
     */
    uint32_t ssize_code = tcd->attr & 0x07;
    uint32_t dsize_code = (tcd->attr >> 8) & 0x07;
    uint32_t ssize = (ssize_code <= 2) ? (1U << ssize_code) : 4;
    uint32_t dsize = (dsize_code <= 2) ? (1U << dsize_code) : 4;
    uint32_t unit_size = (ssize < dsize) ? ssize : dsize;

    /* Autonomous physical memory/peripheral transfer */
    uint32_t bytes_transferred = 0;
    uint32_t src = tcd->saddr;
    uint32_t dst = tcd->daddr;
    bool read_error = false;
    bool write_error = false;

    while (bytes_transferred < actual_nbytes) {
        uint32_t xfer_size = unit_size;
        if (bytes_transferred + xfer_size > actual_nbytes) {
            xfer_size = actual_nbytes - bytes_transferred;
        }

        uint32_t data = 0;
        MemTxResult res;
        res = address_space_read(&address_space_memory, src, MEMTXATTRS_UNSPECIFIED,
                                 &data, xfer_size);
        if (res != MEMTX_OK) {
            read_error = true;
            break;
        }

        /* Silicon Truth check: Direct DMA write into Read-Only Flash memory space
         * (0x00000000 - 0x1FFFEFFF) violates bus mastering rules. Flash programming
         * requires the FTFE command sequence. Direct writes must trigger DBE. */
        if (dst < 0x1FFF0000) {
            write_error = true;
            break;
        }

        res = address_space_write(&address_space_memory, dst, MEMTXATTRS_UNSPECIFIED,
                                  &data, xfer_size);
        if (res != MEMTX_OK) {
            write_error = true;
            break;
        }

        /* Advance addresses by offsets (per transfer) */
        src += tcd->soff;
        dst += tcd->doff;
        bytes_transferred += xfer_size;
    }

    /* Apply Minor Loop Offsets if enabled */
    if (smloe) {
        src += mloff;
    }
    if (dmloe) {
        dst += mloff;
    }

    if (read_error || write_error) {
        /* Error handling:
         * ES[31] = VLD (Logical OR of all error status bits)
         * ES[11:8] = ERRCHN (Error Channel Number)
         * ES[1] = SBE (Source Bus Error)
         * ES[0] = DBE (Destination Bus Error)
         */
        uint32_t err_bits = (1U << 31) | (((uint32_t)ch & 0x0F) << 8);
        if (read_error) {
            err_bits |= (1U << 1); /* SBE */
        }
        if (write_error) {
            err_bits |= (1U << 0); /* DBE */
        }
        s->es = err_bits;
        s->err_status |= (1U << ch);
        kinetis_edma_update_err_irq(s);
        tcd->csr &= ~TCD_CSR_ACTIVE;
        tcd->csr &= ~TCD_CSR_START;
        return;
    }

    /* Update TCD addresses after minor loop */
    tcd->saddr = src;
    tcd->daddr = dst;
    tcd->citer--;

    /* Major Loop Complete */
    if (tcd->citer == 0) {
        /* Apply major loop final adjustments */
        tcd->saddr += tcd->slast;
        if (!(tcd->csr & TCD_CSR_ESG)) {
            tcd->daddr += tcd->dlast_sga;
        }

        tcd->citer = tcd->biter; /* Reload CITER from BITER */
        tcd->csr &= ~TCD_CSR_ACTIVE;
        tcd->csr |= TCD_CSR_DONE;
        tcd->csr &= ~TCD_CSR_START;

        /* Auto-disable hardware request if DREQ is set */
        if (tcd->csr & TCD_CSR_DREQ) {
            s->erq &= ~(1U << ch);
        }

        /* Latch Interrupt Flag and trigger NVIC IRQ if INTMAJOR is enabled */
        if (tcd->csr & TCD_CSR_INTMAJOR) {
            s->int_status |= (1U << ch);
            kinetis_edma_update_irq(s, ch);
        }
    } else {
        /* Minor loop ended; clear active and start flags */
        tcd->csr &= ~TCD_CSR_ACTIVE;
        tcd->csr &= ~TCD_CSR_START;
    }
}

static uint64_t kinetis_edma_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisEDMAState *s = opaque;

    /* TCD space (0x1000 to 0x11FF) */
    if (offset >= EDMA_TCD_BASE && offset < (EDMA_TCD_BASE + KINETIS_EDMA_NUM_CHANNELS * EDMA_TCD_SIZE)) {
        int ch = (offset - EDMA_TCD_BASE) / EDMA_TCD_SIZE;
        hwaddr tcd_off = (offset - EDMA_TCD_BASE) % EDMA_TCD_SIZE;
        int word_idx = tcd_off / 4;
        int byte_in_word = tcd_off % 4;

        uint32_t word = kinetis_edma_get_tcd_word(&s->tcd[ch], word_idx);
        uint64_t res = (word >> (byte_in_word * 8));
        if (size < 4) {
            res &= ((1ULL << (size * 8)) - 1);
        }
        return res;
    }

    switch (offset) {
    case EDMA_CR:       return s->cr;
    case EDMA_ES:       return s->es;
    case EDMA_ERQ:      return s->erq;
    case EDMA_EEI:      return s->eei;
    case EDMA_INT:      return s->int_status;
    case EDMA_ERR:      return s->err_status;
    case EDMA_HRS:      return s->hrs;
    default:            return 0;
    }
}

static void kinetis_edma_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisEDMAState *s = opaque;
    uint32_t val32 = (uint32_t)value;

    /* TCD space */
    if (offset >= EDMA_TCD_BASE && offset < (EDMA_TCD_BASE + KINETIS_EDMA_NUM_CHANNELS * EDMA_TCD_SIZE)) {
        int ch = (offset - EDMA_TCD_BASE) / EDMA_TCD_SIZE;
        hwaddr tcd_off = (offset - EDMA_TCD_BASE) % EDMA_TCD_SIZE;
        int word_idx = tcd_off / 4;
        int byte_in_word = tcd_off % 4;

        uint32_t current_word = kinetis_edma_get_tcd_word(&s->tcd[ch], word_idx);
        uint32_t mask = (size == 4) ? 0xFFFFFFFFU : ((1U << (size * 8)) - 1);
        uint32_t new_word = (current_word & ~(mask << (byte_in_word * 8))) |
                            ((val32 & mask) << (byte_in_word * 8));

        kinetis_edma_set_tcd_word(&s->tcd[ch], word_idx, new_word);

        /* Trigger execution if START bit is set */
        if (word_idx == 7 && (s->tcd[ch].csr & TCD_CSR_START)) {
            kinetis_edma_execute_channel(s, ch);
        }
        return;
    }

    switch (offset) {
    case EDMA_CR:
        s->cr = val32;
        break;
    case EDMA_ERQ:
        s->erq = val32;
        break;
    case EDMA_EEI:
        s->eei = val32;
        kinetis_edma_update_err_irq(s);
        break;
    case EDMA_CEEI: {
        uint8_t ch = val32 & 0x0F;
        if (val32 & 0x40) { /* CAEE */
            s->eei = 0;
        } else {
            s->eei &= ~(1U << ch);
        }
        kinetis_edma_update_err_irq(s);
        break;
    }
    case EDMA_SEEI: {
        uint8_t ch = val32 & 0x0F;
        if (val32 & 0x40) { /* SAEE */
            s->eei = 0xFFFF;
        } else {
            s->eei |= (1U << ch);
        }
        kinetis_edma_update_err_irq(s);
        break;
    }
    case EDMA_CERQ: {
        uint8_t ch = val32 & 0x0F;
        if (val32 & 0x40) { /* CAER */
            s->erq = 0;
        } else {
            s->erq &= ~(1U << ch);
        }
        break;
    }
    case EDMA_SERQ: {
        uint8_t ch = val32 & 0x0F;
        if (val32 & 0x40) { /* SAER */
            s->erq = 0xFFFF;
        } else {
            s->erq |= (1U << ch);
        }
        break;
    }
    case EDMA_CDNE: {
        uint8_t ch = val32 & 0x0F;
        if (val32 & 0x40) { /* CADN */
            for (int i = 0; i < KINETIS_EDMA_NUM_CHANNELS; i++) {
                s->tcd[i].csr &= ~TCD_CSR_DONE;
            }
        } else {
            s->tcd[ch].csr &= ~TCD_CSR_DONE;
        }
        break;
    }
    case EDMA_SSRT: { /* Set START bit */
        uint8_t ch = val32 & 0x0F;
        s->tcd[ch].csr |= TCD_CSR_START;
        kinetis_edma_execute_channel(s, ch);
        break;
    }
    case EDMA_CERR: {
        uint8_t ch = val32 & 0x0F;
        if (val32 & 0x40) { /* CAERR */
            s->err_status = 0;
            s->es = 0;
        } else {
            s->err_status &= ~(1U << ch);
            if (!s->err_status) {
                s->es = 0;
            }
        }
        kinetis_edma_update_err_irq(s);
        break;
    }
    case EDMA_CINT: { /* Clear Interrupt Request */
        uint8_t ch = val32 & 0x0F;
        if (val32 & 0x40) { /* CAIR */
            s->int_status = 0;
            for (int i = 0; i < KINETIS_EDMA_NUM_CHANNELS; i++) {
                kinetis_edma_update_irq(s, i);
            }
        } else {
            s->int_status &= ~(1U << ch);
            kinetis_edma_update_irq(s, ch);
        }
        break;
    }
    case EDMA_INT: /* W1C */
        s->int_status &= ~val32;
        for (int i = 0; i < KINETIS_EDMA_NUM_CHANNELS; i++) {
            if (val32 & (1U << i)) {
                kinetis_edma_update_irq(s, i);
            }
        }
        break;
    case EDMA_ERR: /* W1C */
        s->err_status &= ~val32;
        if (!s->err_status) {
            s->es = 0;
        }
        kinetis_edma_update_err_irq(s);
        break;
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_edma_ops = {
    .read = kinetis_edma_read,
    .write = kinetis_edma_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void kinetis_edma_reset(DeviceState *dev)
{
    KinetisEDMAState *s = KINETIS_EDMA(dev);

    s->cr = 0;
    s->es = 0;
    s->erq = 0;
    s->eei = 0;
    s->int_status = 0;
    s->err_status = 0;
    s->hrs = 0;

    memset(s->tcd, 0, sizeof(s->tcd));
    for (int i = 0; i < KINETIS_EDMA_NUM_CHANNELS; i++) {
        qemu_set_irq(s->irq[i], 0);
    }
    qemu_set_irq(s->irq_err, 0);
}

static void kinetis_edma_init(Object *obj)
{
    KinetisEDMAState *s = KINETIS_EDMA(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &kinetis_edma_ops, s,
                          "kinetis.edma", 0x4000);
    sysbus_init_mmio(sbd, &s->iomem);

    for (int i = 0; i < KINETIS_EDMA_NUM_CHANNELS; i++) {
        sysbus_init_irq(sbd, &s->irq[i]);
    }
    sysbus_init_irq(sbd, &s->irq_err);
}

static const VMStateDescription vmstate_kinetis_edma_tcd = {
    .name = "kinetis_edma_tcd",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(saddr, KinetisEDMATCD),
        VMSTATE_INT16(soff, KinetisEDMATCD),
        VMSTATE_UINT16(attr, KinetisEDMATCD),
        VMSTATE_UINT32(nbytes, KinetisEDMATCD),
        VMSTATE_INT32(slast, KinetisEDMATCD),
        VMSTATE_UINT32(daddr, KinetisEDMATCD),
        VMSTATE_INT16(doff, KinetisEDMATCD),
        VMSTATE_UINT16(citer, KinetisEDMATCD),
        VMSTATE_INT32(dlast_sga, KinetisEDMATCD),
        VMSTATE_UINT16(csr, KinetisEDMATCD),
        VMSTATE_UINT16(biter, KinetisEDMATCD),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_kinetis_edma = {
    .name = "kinetis_edma",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT32(cr, KinetisEDMAState),
        VMSTATE_UINT32(es, KinetisEDMAState),
        VMSTATE_UINT32(erq, KinetisEDMAState),
        VMSTATE_UINT32(eei, KinetisEDMAState),
        VMSTATE_UINT32(int_status, KinetisEDMAState),
        VMSTATE_UINT32(err_status, KinetisEDMAState),
        VMSTATE_UINT32(hrs, KinetisEDMAState),
        VMSTATE_STRUCT_ARRAY(tcd, KinetisEDMAState, KINETIS_EDMA_NUM_CHANNELS, 1,
                             vmstate_kinetis_edma_tcd, KinetisEDMATCD),
        VMSTATE_END_OF_LIST()
    }
};

static void kinetis_edma_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, kinetis_edma_reset);
    dc->vmsd = &vmstate_kinetis_edma;
}

static const TypeInfo kinetis_edma_info = {
    .name          = TYPE_KINETIS_EDMA,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisEDMAState),
    .instance_init = kinetis_edma_init,
    .class_init    = kinetis_edma_class_init,
};

static void kinetis_edma_register_types(void)
{
    type_register_static(&kinetis_edma_info);
}

type_init(kinetis_edma_register_types)
