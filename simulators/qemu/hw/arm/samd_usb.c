/*
 * Microchip SAMD USB Full-Speed Controller (Device Mode) Model for QEMU
 *
 * Implements ATSAMD51 USB Full-Speed Device Controller (Base 0x41000000)
 * with in-SRAM descriptor tables (DESCADD), 8 endpoints, EP0 SETUP DMA,
 * sub-word byte lanes, bus reset simulation, and 4 discrete vector IRQs (NVIC 80..83).
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/samd_usb.h"
#include "hw/core/irq.h"
#include "system/dma.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* SRAM valid window for ATSAMD51 (192KB: 0x20000000..0x20030000) */
#define SAMD51_SRAM_START 0x20000000ULL
#define SAMD51_SRAM_END   0x20030000ULL

static inline bool samd_usb_is_sram_range(uint32_t addr, size_t size)
{
    uint64_t start = addr;
    uint64_t end = start + size;
    return (start >= SAMD51_SRAM_START && end <= SAMD51_SRAM_END && end > start);
}

static void samd_usb_update_irqs(SAMDUsbState *s)
{
    /* IRQ 0: USB_OTHER (Summary of common device interrupts excluding SOF) */
    uint16_t other_flags = s->intflag & ~(1U << 2); /* Exclude SOF */
    uint16_t other_en    = s->inten   & ~(1U << 2);
    bool other = (other_flags & other_en) != 0;
    qemu_set_irq(s->irq[0], other);

    /* IRQ 1: USB_SOF_HSOF */
    bool sof = (s->intflag & (1U << 2)) && (s->inten & (1U << 2));
    qemu_set_irq(s->irq[1], sof);

    /* IRQ 2: USB_TRCPT0 (Transfer Complete 0 / RXSTP on Bank 0) */
    bool trcpt0 = false;
    for (int i = 0; i < SAMD_USB_MAX_ENDPOINTS; i++) {
        uint8_t flags = s->ep[i].epintflag & s->ep[i].epinten;
        if (flags & ((1U << 0) | (1U << 4))) { /* TRCPT0 or RXSTP */
            trcpt0 = true;
            break;
        }
    }
    qemu_set_irq(s->irq[2], trcpt0);

    /* IRQ 3: USB_TRCPT1 (Transfer Complete 1 on Bank 1) */
    bool trcpt1 = false;
    for (int i = 0; i < SAMD_USB_MAX_ENDPOINTS; i++) {
        uint8_t flags = s->ep[i].epintflag & s->ep[i].epinten;
        if (flags & (1U << 1)) { /* TRCPT1 */
            trcpt1 = true;
            break;
        }
    }
    qemu_set_irq(s->irq[3], trcpt1);
}

bool samd_usb_inject_setup(SAMDUsbState *s, const uint8_t *packet, size_t len)
{
    /* Validation Rule 1: Controller must be enabled and attached */
    bool enabled = (s->ctrla & (1U << 1)) != 0;
    bool attached = !(s->ctrlb & (1U << 0));
    if (!enabled || !attached || !s->dma_as) {
        return false;
    }

    /* Validation Rule 2: SETUP packet payload is strictly 8 bytes in USB 2.0 */
    if (len != 8 || !packet) {
        return false;
    }

    /* Validation Rule 3: DESCADD must be in SRAM and 4-byte aligned */
    if ((s->descadd & 0x03) || !samd_usb_is_sram_range(s->descadd, 32)) {
        s->intflag |= (1U << 7); /* RAMACER */
        samd_usb_update_irqs(s);
        return false;
    }

    /* Read Endpoint 0 Bank 0 buffer address (little-endian) */
    uint32_t buf_addr_le = 0;
    MemTxResult res = dma_memory_read(s->dma_as, s->descadd, &buf_addr_le, 4, MEMTXATTRS_UNSPECIFIED);
    if (res != MEMTX_OK) {
        s->intflag |= (1U << 7); /* RAMACER */
        samd_usb_update_irqs(s);
        return false;
    }
    uint32_t buf_addr = le32_to_cpu(buf_addr_le);

    /* Validation Rule 4: Payload target buffer must be inside SRAM */
    if (!samd_usb_is_sram_range(buf_addr, 8)) {
        s->intflag |= (1U << 7); /* RAMACER */
        samd_usb_update_irqs(s);
        return false;
    }

    /* Write 8-byte SETUP packet to buffer */
    res = dma_memory_write(s->dma_as, buf_addr, packet, 8, MEMTXATTRS_UNSPECIFIED);
    if (res != MEMTX_OK) {
        s->intflag |= (1U << 7); /* RAMACER */
        samd_usb_update_irqs(s);
        return false;
    }

    /* Read and update PCKSIZE with BYTE_COUNT = 8 */
    uint32_t pcksize_le = 0;
    res = dma_memory_read(s->dma_as, s->descadd + 4, &pcksize_le, 4, MEMTXATTRS_UNSPECIFIED);
    if (res != MEMTX_OK) {
        s->intflag |= (1U << 7); /* RAMACER */
        samd_usb_update_irqs(s);
        return false;
    }
    uint32_t pcksize = le32_to_cpu(pcksize_le);
    pcksize = (pcksize & ~0x3FFFU) | 8;
    pcksize_le = cpu_to_le32(pcksize);
    res = dma_memory_write(s->dma_as, s->descadd + 4, &pcksize_le, 4, MEMTXATTRS_UNSPECIFIED);
    if (res != MEMTX_OK) {
        s->intflag |= (1U << 7); /* RAMACER */
        samd_usb_update_irqs(s);
        return false;
    }

    /* Silicon Invariant: New SETUP automatically cancels pending stalls */
    s->ep[0].epstatus &= ~((1U << 4) | (1U << 5)); /* Clear STALLRQ0 / STALLRQ1 */
    s->ep[0].epstatus |= (1U << 6); /* BK0RDY = 1 */
    s->ep[0].epintflag &= ~((1U << 5) | (1U << 6)); /* Clear STALL0 / STALL1 */

    /* Assert RXSTP and TRCPT0 flags */
    s->ep[0].epintflag |= (1U << 4) | (1U << 0);
    samd_usb_update_irqs(s);
    return true;
}

void samd_usb_bus_reset(SAMDUsbState *s)
{
    /* Clear device address back to 0 (Default USB Address) */
    s->dadd = 0;
    s->fnum = 0;
    s->ctrlb &= ~(1U << 1); /* Clear UPRSM on bus reset */

    /* Line state returns to FS-J, Speed FS, FSM ON */
    s->status = (s->status & ~(3U << 6)) | (1U << 6); /* LINESTATE = 1 (FS-J) */
    s->fsmstatus = 0x02; /* ON */

    /* Clear per-endpoint runtime state; exempt EP0 EPCFG per silicon specification */
    s->ep[0].epstatus = 0;
    s->ep[0].epintflag = 0;

    for (int i = 1; i < SAMD_USB_MAX_ENDPOINTS; i++) {
        s->ep[i].epcfg = 0; /* Disable non-zero endpoints */
        s->ep[i].epstatus = 0;
        s->ep[i].epintflag = 0;
        s->ep[i].epinten = 0;
    }

    /* Raise EORST (End of Reset) flag and notify NVIC 80 */
    s->intflag |= (1U << 3);
    samd_usb_update_irqs(s);
}

static uint64_t samd_usb_read(void *opaque, hwaddr addr, unsigned size)
{
    SAMDUsbState *s = opaque;

    /* Common Control Registers (0x00..0x28) */
    if (addr < 0x100) {
        uint64_t reg_val = 0;
        switch (addr & ~0x03ULL) {
        case 0x00: { /* CTRLA(0), SYNCBUSY(2), QOSCTRL(3) */
            uint32_t val32 = s->ctrla | ((uint32_t)s->qosctrl << 24);
            reg_val = (val32 >> ((addr & 3) * 8));
            break;
        }
        case 0x08: { /* CTRLB(8..9), DADD(10) */
            uint32_t val32 = (uint32_t)s->ctrlb | ((uint32_t)s->dadd << 16);
            reg_val = (val32 >> ((addr & 3) * 8));
            break;
        }
        case 0x0C: { /* STATUS(12), FSMSTATUS(13) */
            uint32_t val32 = (uint32_t)s->status | ((uint32_t)s->fsmstatus << 8);
            reg_val = (val32 >> ((addr & 3) * 8));
            break;
        }
        case 0x10: { /* FNUM(16..17) */
            reg_val = ((uint32_t)s->fnum >> ((addr & 3) * 8));
            break;
        }
        case 0x14: { /* INTENCLR(20..21) */
            reg_val = ((uint32_t)s->inten >> ((addr & 3) * 8));
            break;
        }
        case 0x18: { /* INTENSET(24..25) */
            reg_val = ((uint32_t)s->inten >> ((addr & 3) * 8));
            break;
        }
        case 0x1C: { /* INTFLAG(28..29) */
            reg_val = ((uint32_t)s->intflag >> ((addr & 3) * 8));
            break;
        }
        case 0x20: { /* EPINTSMRY(32..33) */
            uint16_t smry = 0;
            for (int i = 0; i < SAMD_USB_MAX_ENDPOINTS; i++) {
                if (s->ep[i].epintflag & s->ep[i].epinten) {
                    smry |= (1U << i);
                }
            }
            reg_val = ((uint32_t)smry >> ((addr & 3) * 8));
            break;
        }
        case 0x24: { /* DESCADD(36..39) */
            reg_val = (s->descadd >> ((addr & 3) * 8));
            break;
        }
        case 0x28: { /* PADCAL(40..41) */
            reg_val = ((uint32_t)s->padcal >> ((addr & 3) * 8));
            break;
        }
        default:
            return 0;
        }

        /* Mask according to access size */
        if (size == 1) return reg_val & 0xFF;
        if (size == 2) return reg_val & 0xFFFF;
        return reg_val & 0xFFFFFFFF;
    }

    /* Endpoint Register Cluster at 0x100 + 0x20 * ep */
    if (addr >= 0x100 && addr < 0x200) {
        unsigned ep = (addr - 0x100) / 0x20;
        unsigned offset = (addr - 0x100) % 0x20;

        if (ep >= SAMD_USB_MAX_ENDPOINTS) {
            return 0;
        }

        switch (offset) {
        case 0x00:
            return s->ep[ep].epcfg;
        case 0x04:
        case 0x05:
            return 0; /* EPSTATUSCLR/SET are write-only */
        case 0x06:
            return s->ep[ep].epstatus;
        case 0x07:
            return s->ep[ep].epintflag;
        case 0x08:
        case 0x09:
            return s->ep[ep].epinten;
        default:
            return 0;
        }
    }

    return 0;
}

static void samd_usb_write(void *opaque, hwaddr addr, uint64_t val, unsigned size)
{
    SAMDUsbState *s = opaque;
    bool enabled = (s->ctrla & (1U << 1)) != 0;

    /* Handle Common Control Registers (0x00..0x28) with Byte-Lane fidelity */
    if (addr < 0x100) {
        for (unsigned byte_idx = 0; byte_idx < size; byte_idx++) {
            hwaddr b_addr = addr + byte_idx;
            uint8_t b_val = (val >> (byte_idx * 8)) & 0xFF;

            switch (b_addr) {
            case 0x00: /* CTRLA */
                if (b_val & (1U << 0)) { /* SWRST */
                    device_cold_reset(DEVICE(s));
                    return;
                }
                s->ctrla = b_val;
                if (b_val & (1U << 1)) { /* ENABLE */
                    if (!(s->ctrlb & (1U << 0))) { /* DETACH == 0 */
                        s->fsmstatus = 0x02; /* ON */
                    }
                } else {
                    s->fsmstatus = 0x01; /* OFF */
                }
                break;
            case 0x03: /* QOSCTRL */
                s->qosctrl = b_val;
                break;
            case 0x08: /* CTRLB Low Byte */
                s->ctrlb = (s->ctrlb & 0xFF00) | b_val;
                if (b_val & (1U << 0)) { /* DETACH = 1 */
                    s->fsmstatus = 0x01; /* OFF */
                } else if (enabled) {
                    s->fsmstatus = 0x02; /* ON */
                }
                break;
            case 0x09: /* CTRLB High Byte */
                s->ctrlb = (s->ctrlb & 0x00FF) | ((uint16_t)b_val << 8);
                break;
            case 0x0A: /* DADD */
                s->dadd = b_val;
                break;
            case 0x14: /* INTENCLR Low Byte */
                s->inten &= ~(uint16_t)b_val;
                samd_usb_update_irqs(s);
                break;
            case 0x15: /* INTENCLR High Byte */
                s->inten &= ~((uint16_t)b_val << 8);
                samd_usb_update_irqs(s);
                break;
            case 0x18: /* INTENSET Low Byte */
                s->inten |= (uint16_t)b_val;
                samd_usb_update_irqs(s);
                break;
            case 0x19: /* INTENSET High Byte */
                s->inten |= ((uint16_t)b_val << 8);
                samd_usb_update_irqs(s);
                break;
            case 0x1C: /* INTFLAG (W1C) Low Byte */
                s->intflag &= ~(uint16_t)b_val;
                samd_usb_update_irqs(s);
                break;
            case 0x1D: /* INTFLAG (W1C) High Byte */
                s->intflag &= ~((uint16_t)b_val << 8);
                samd_usb_update_irqs(s);
                break;
            case 0x24: /* DESCADD Byte 0 */
            case 0x25: /* DESCADD Byte 1 */
            case 0x26: /* DESCADD Byte 2 */
            case 0x27: { /* DESCADD Byte 3 */
                /* Enable Protection: DESCADD cannot be modified while ENABLE=1 */
                if (!enabled) {
                    unsigned shift = (b_addr - 0x24) * 8;
                    s->descadd &= ~(0xFFU << shift);
                    s->descadd |= ((uint32_t)b_val << shift);
                    s->descadd &= ~0x03U; /* maintain 4-byte alignment */
                }
                break;
            }
            case 0x28: /* PADCAL Low Byte */
                s->padcal = (s->padcal & 0xFF00) | b_val;
                break;
            case 0x29: /* PADCAL High Byte */
                s->padcal = (s->padcal & 0x00FF) | ((uint16_t)b_val << 8);
                break;
            default:
                break;
            }
        }
        return;
    }

    /* Endpoint Register Cluster at 0x100 + 0x20 * ep */
    if (addr >= 0x100 && addr < 0x200) {
        unsigned ep = (addr - 0x100) / 0x20;
        unsigned offset = (addr - 0x100) % 0x20;

        if (ep >= SAMD_USB_MAX_ENDPOINTS) {
            return;
        }

        switch (offset) {
        case 0x00: /* EPCFG */
            s->ep[ep].epcfg = (uint8_t)val;
            break;
        case 0x04: /* EPSTATUSCLR */
            s->ep[ep].epstatus &= ~(uint8_t)val;
            break;
        case 0x05: /* EPSTATUSSET */
            s->ep[ep].epstatus |= (uint8_t)val;
            break;
        case 0x07: /* EPINTFLAG (W1C) */
            s->ep[ep].epintflag &= ~(uint8_t)val;
            samd_usb_update_irqs(s);
            break;
        case 0x08: /* EPINTENCLR */
            s->ep[ep].epinten &= ~(uint8_t)val;
            samd_usb_update_irqs(s);
            break;
        case 0x09: /* EPINTENSET */
            s->ep[ep].epinten |= (uint8_t)val;
            samd_usb_update_irqs(s);
            break;
        default:
            break;
        }
    }
}

static const MemoryRegionOps samd_usb_ops = {
    .read = samd_usb_read,
    .write = samd_usb_write,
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

static void samd_usb_reset(DeviceState *dev)
{
    SAMDUsbState *s = SAMD_USB(dev);

    s->ctrla = 0x00;
    s->syncbusy = 0x00;
    s->qosctrl = 0x0F;
    s->ctrlb = 0x0001; /* DETACH = 1 */
    s->dadd = 0x00;
    s->status = 0x40; /* FS Speed */
    s->fsmstatus = 0x01; /* OFF */
    s->fnum = 0x0000;
    s->inten = 0x0000;
    s->intflag = 0x0000;
    s->descadd = 0x00000000;
    s->padcal = 0x0000;

    memset(s->ep, 0, sizeof(s->ep));
    samd_usb_update_irqs(s);
}

static void samd_usb_realize(DeviceState *dev, Error **errp)
{
    SAMDUsbState *s = SAMD_USB(dev);

    memory_region_init_io(&s->iomem, OBJECT(s), &samd_usb_ops, s,
                          "samd-usb", 0x200);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->iomem);

    for (int i = 0; i < 4; i++) {
        sysbus_init_irq(SYS_BUS_DEVICE(dev), &s->irq[i]);
    }
}

static const VMStateDescription vmstate_samd_usb_endpoint = {
    .name = "samd_usb_endpoint",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8(epcfg, SAMDUsbEndpoint),
        VMSTATE_UINT8(epstatus, SAMDUsbEndpoint),
        VMSTATE_UINT8(epintflag, SAMDUsbEndpoint),
        VMSTATE_UINT8(epinten, SAMDUsbEndpoint),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_samd_usb = {
    .name = "samd_usb",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8(ctrla, SAMDUsbState),
        VMSTATE_UINT8(syncbusy, SAMDUsbState),
        VMSTATE_UINT8(qosctrl, SAMDUsbState),
        VMSTATE_UINT16(ctrlb, SAMDUsbState),
        VMSTATE_UINT8(dadd, SAMDUsbState),
        VMSTATE_UINT8(status, SAMDUsbState),
        VMSTATE_UINT8(fsmstatus, SAMDUsbState),
        VMSTATE_UINT16(fnum, SAMDUsbState),
        VMSTATE_UINT16(inten, SAMDUsbState),
        VMSTATE_UINT16(intflag, SAMDUsbState),
        VMSTATE_UINT32(descadd, SAMDUsbState),
        VMSTATE_UINT16(padcal, SAMDUsbState),
        VMSTATE_STRUCT_ARRAY(ep, SAMDUsbState, SAMD_USB_MAX_ENDPOINTS, 1,
                             vmstate_samd_usb_endpoint, SAMDUsbEndpoint),
        VMSTATE_END_OF_LIST()
    }
};

static void samd_usb_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = samd_usb_realize;
    device_class_set_legacy_reset(dc, samd_usb_reset);
    dc->vmsd = &vmstate_samd_usb;
}

static const TypeInfo samd_usb_info = {
    .name          = TYPE_SAMD_USB,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SAMDUsbState),
    .class_init    = samd_usb_class_init,
};

static void samd_usb_register_types(void)
{
    type_register_static(&samd_usb_info);
}

type_init(samd_usb_register_types)
