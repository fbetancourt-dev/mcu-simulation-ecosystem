/*
 * Renesas RX66N USB 2.0 Full-Speed Module (USBF / USB0)
 *
 * Hardware Manual: RX66N Group User's Manual: Hardware (R01UH0852EJ)
 * Chapter 39: USB 2.0 Full-Speed Module (USB)
 *
 * Implements hardware MMIO registers, DCP (Control Pipe 0), PIPESEL indirect
 * window, hardware-enforced pipe capabilities (NC-28), and DCP STALL
 * mechanics (NC-27).
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/rx/rx_usbf.h"
#include "hw/core/irq.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "system/memory.h"

/* Immutable Pipe Capabilities for Renesas RX66N USBb */
static const RxUSBFPipeCap rx66n_pipe_caps[USB_PIPE_MAX] = {
    [0] = { .pipe_num = 0, .allowed_types_mask = 0,               .max_capacity = 64,  .double_buffer_allowed = false },
    [1] = { .pipe_num = 1, .allowed_types_mask = (1 << USB_TYP_BULK) | (1 << USB_TYP_ISO), .max_capacity = 256, .double_buffer_allowed = true },
    [2] = { .pipe_num = 2, .allowed_types_mask = (1 << USB_TYP_BULK) | (1 << USB_TYP_ISO), .max_capacity = 256, .double_buffer_allowed = true },
    [3] = { .pipe_num = 3, .allowed_types_mask = (1 << USB_TYP_BULK),                      .max_capacity = 64,  .double_buffer_allowed = true },
    [4] = { .pipe_num = 4, .allowed_types_mask = (1 << USB_TYP_BULK),                      .max_capacity = 64,  .double_buffer_allowed = true },
    [5] = { .pipe_num = 5, .allowed_types_mask = (1 << USB_TYP_BULK),                      .max_capacity = 64,  .double_buffer_allowed = true },
    [6] = { .pipe_num = 6, .allowed_types_mask = (1 << USB_TYP_INT),                       .max_capacity = 64,  .double_buffer_allowed = false },
    [7] = { .pipe_num = 7, .allowed_types_mask = (1 << USB_TYP_INT),                       .max_capacity = 64,  .double_buffer_allowed = false },
    [8] = { .pipe_num = 8, .allowed_types_mask = (1 << USB_TYP_INT),                       .max_capacity = 64,  .double_buffer_allowed = false },
    [9] = { .pipe_num = 9, .allowed_types_mask = (1 << USB_TYP_INT),                       .max_capacity = 64,  .double_buffer_allowed = false },
};

static void rx_usbf_update_irq(RxUSBFState *s)
{
    bool level = false;
    /* Check enabled interrupt flags in INTSTS0 against INTENB0 */
    if ((s->intsts0 & s->intenb0 & 0xFF00) != 0) {
        level = true;
    }
    /* BRDY, BEMP, NRDY interrupts only assert if enabled in INTENB0 */
    if ((s->intenb0 & (1U << 8)) && (s->brdysts & s->brdyenb)) {
        level = true;
    }
    if ((s->intenb0 & (1U << 9)) && (s->bempsts & s->bempenb)) {
        level = true;
    }
    if ((s->intenb0 & (1U << 10)) && (s->nrdysts & s->nrdyenb)) {
        level = true;
    }
    qemu_set_irq(s->irq, level ? 1 : 0);
}

static uint64_t rx_usbf_read(void *opaque, hwaddr offset, unsigned size)
{
    RxUSBFState *s = RX_USBF(opaque);
    uint16_t val = 0;

    switch (offset) {
    case USB_SYSCFG:
        val = s->syscfg;
        break;
    case USB_SYSSTS0:
        val = s->syssts0;
        break;
    case USB_DVSTCTR0:
        val = s->dvstctr0;
        break;
    case USB_USBADDR:
        val = s->usbaddr;
        break;
    case USB_CFIFOSEL:
        val = s->cfifosel;
        break;
    case USB_CFIFOCTR:
        /* Bit 15: BVAL, Bit 13: FRDY (always ready for CPU FIFO access) */
        {
            uint8_t p = s->cfifosel & 0x0F;
            val = (1U << 13); /* FRDY */
            if (p < USB_PIPE_MAX) {
                if (s->pipes[p].fifo_count > 0) {
                    val |= (1U << 15); /* BVAL */
                }
                val |= (s->pipes[p].fifo_count & 0x01FF);
            }
        }
        break;
    case USB_CFIFO:
        {
            uint8_t p = s->cfifosel & 0x0F;
            if (p < USB_PIPE_MAX && s->pipes[p].fifo_count > 0) {
                uint8_t b0 = s->pipes[p].fifo[s->pipes[p].fifo_tail++];
                s->pipes[p].fifo_count--;
                s->pipes[p].fifo_tail %= USB_PIPE_FIFO_MAX_SIZE;
                uint8_t b1 = 0;
                if (s->pipes[p].fifo_count > 0) {
                    b1 = s->pipes[p].fifo[s->pipes[p].fifo_tail++];
                    s->pipes[p].fifo_count--;
                    s->pipes[p].fifo_tail %= USB_PIPE_FIFO_MAX_SIZE;
                }
                val = b0 | ((uint16_t)b1 << 8);
                if (s->pipes[p].fifo_count == 0) {
                    s->bempsts |= (1U << p);
                    rx_usbf_update_irq(s);
                }
            }
        }
        break;
    case USB_D0FIFOSEL:
        val = s->d0fifosel;
        break;
    case USB_D0FIFOCTR:
        val = s->d0fifoctr | (1U << 13);
        break;
    case USB_D1FIFOSEL:
        val = s->d1fifosel;
        break;
    case USB_D1FIFOCTR:
        val = s->d1fifoctr | (1U << 13);
        break;
    case USB_INTENB0:
        val = s->intenb0;
        break;
    case USB_INTSTS0:
        val = s->intsts0;
        break;
    case USB_BRDYENB:
        val = s->brdyenb;
        break;
    case USB_BRDYSTS:
        val = s->brdysts;
        break;
    case USB_NRDYENB:
        val = s->nrdyenb;
        break;
    case USB_NRDYSTS:
        val = s->nrdysts;
        break;
    case USB_BEMPENB:
        val = s->bempenb;
        break;
    case USB_BEMPSTS:
        val = s->bempsts;
        break;
    case USB_DCPCFG:
        val = s->dcpcfg;
        break;
    case USB_DCPMAXP:
        val = s->dcpmaxp;
        break;
    case USB_DCPCTR:
        val = s->dcpctr;
        break;
    case USB_PIPESEL:
        val = s->pipesel;
        break;
    case USB_PIPECFG:
        {
            uint8_t p = s->pipesel & 0x0F;
            if (p > 0 && p < USB_PIPE_MAX) {
                val = s->pipes[p].cfg;
            }
        }
        break;
    case USB_PIPEMAXP:
        {
            uint8_t p = s->pipesel & 0x0F;
            if (p > 0 && p < USB_PIPE_MAX) {
                val = s->pipes[p].maxp;
            }
        }
        break;
    case USB_PIPEPERI:
        {
            uint8_t p = s->pipesel & 0x0F;
            if (p > 0 && p < USB_PIPE_MAX) {
                val = s->pipes[p].peri;
            }
        }
        break;
    case USB_PIPE1CTR ... USB_PIPE9CTR:
        {
            uint8_t p = 1 + ((offset - USB_PIPE1CTR) >> 1);
            if (p < USB_PIPE_MAX) {
                val = s->pipes[p].ctr;
            }
        }
        break;
    case USB_USBREQ:
        val = s->usbreq;
        break;
    case USB_USBVAL:
        val = s->usbval;
        break;
    case USB_USBINDX:
        val = s->usbindx;
        break;
    case USB_USBLENG:
        val = s->usbleng;
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "rx_usbf: unimplemented read at 0x%" HWADDR_PRIx "\n", offset);
        break;
    }

    return val;
}

static void rx_usbf_write(void *opaque, hwaddr offset, uint64_t val64, unsigned size)
{
    RxUSBFState *s = RX_USBF(opaque);
    uint16_t val = (uint16_t)val64;

    switch (offset) {
    case USB_SYSCFG:
        s->syscfg = val & 0x07DF; /* Bits 10: SCKE, 0: USBE */
        if (s->syscfg & 0x0001) { /* USBE enabled */
            s->syssts0 = (s->syssts0 & ~0x0003) | 0x0001; /* LNST: 01b (FS) */
        } else {
            s->syssts0 &= ~0x0003;
        }
        break;
    case USB_DVSTCTR0:
        s->dvstctr0 = val & 0x007F;
        break;
    case USB_USBADDR:
        s->usbaddr = val & 0x007F;
        break;
    case USB_CFIFOSEL:
        /* Retain ISEL (bit 5), MBW (bit 10), BIGEND (bit 8), Pipe (bits 3:0) */
        s->cfifosel = val & 0xCF2F;
        break;
    case USB_CFIFOCTR:
        /* Bit 14: BCLR (Buffer Clear) */
        if (val & (1U << 14)) {
            uint8_t p = s->cfifosel & 0x0F;
            if (p < USB_PIPE_MAX) {
                s->pipes[p].fifo_head = 0;
                s->pipes[p].fifo_tail = 0;
                s->pipes[p].fifo_count = 0;
            }
        }
        /* Bit 15: BVAL write (commit buffer) */
        if (val & (1U << 15)) {
            uint8_t p = s->cfifosel & 0x0F;
            if (p < USB_PIPE_MAX) {
                s->brdysts |= (1U << p);
                rx_usbf_update_irq(s);
            }
        }
        break;
    case USB_CFIFO:
        {
            uint8_t p = s->cfifosel & 0x0F;
            if (p < USB_PIPE_MAX) {
                const RxUSBFPipeCap *cap = &rx66n_pipe_caps[p];
                /* Enforce hardware buffer limits (NC-28) */
                if (s->pipes[p].fifo_count + 2 <= cap->max_capacity) {
                    s->pipes[p].fifo[s->pipes[p].fifo_head++] = (uint8_t)(val & 0xFF);
                    s->pipes[p].fifo_head %= USB_PIPE_FIFO_MAX_SIZE;
                    s->pipes[p].fifo[s->pipes[p].fifo_head++] = (uint8_t)((val >> 8) & 0xFF);
                    s->pipes[p].fifo_head %= USB_PIPE_FIFO_MAX_SIZE;
                    s->pipes[p].fifo_count += 2;
                    s->brdysts |= (1U << p);
                    s->bempsts &= ~(1U << p);
                    rx_usbf_update_irq(s);
                } else {
                    qemu_log_mask(LOG_GUEST_ERROR,
                                  "rx_usbf: Pipe %d FIFO overflow attempted (capacity %d B)!\n",
                                  p, cap->max_capacity);
                }
            }
        }
        break;
    case USB_INTENB0:
        s->intenb0 = val & 0xFF00;
        rx_usbf_update_irq(s);
        break;
    case USB_INTSTS0:
        /* W0C for interrupt status flags only (upper byte 0xFF00) */
        s->intsts0 = (s->intsts0 & ~0xFF00) | (s->intsts0 & val & 0xFF00);
        rx_usbf_update_irq(s);
        break;
    case USB_BRDYENB:
        s->brdyenb = val & 0x03FF;
        rx_usbf_update_irq(s);
        break;
    case USB_BRDYSTS:
        s->brdysts &= val & 0x03FF;
        rx_usbf_update_irq(s);
        break;
    case USB_NRDYENB:
        s->nrdyenb = val & 0x03FF;
        rx_usbf_update_irq(s);
        break;
    case USB_NRDYSTS:
        s->nrdysts &= val & 0x03FF;
        rx_usbf_update_irq(s);
        break;
    case USB_BEMPENB:
        s->bempenb = val & 0x03FF;
        rx_usbf_update_irq(s);
        break;
    case USB_BEMPSTS:
        s->bempsts &= val & 0x03FF;
        rx_usbf_update_irq(s);
        break;
    case USB_DCPCFG:
        s->dcpcfg = val & 0x007F;
        break;
    case USB_DCPMAXP:
        s->dcpmaxp = val & 0x007F;
        if ((s->dcpmaxp & 0x7F) > 64) {
            s->dcpmaxp = 64; /* DCP hardware max is 64 */
        }
        break;
    case USB_DCPCTR:
        {
            uint16_t pid = val & 0x0003;
            uint16_t new_ctr = s->dcpctr & ~0x0003;
            new_ctr |= pid;
            /* Command bits: SQSET (bit 7), SQCLR (bit 8) executed then read as 0 */
            if (val & (1U << 7)) {
                new_ctr |= (1U << 6); /* SQMON toggle set */
            }
            if (val & (1U << 8)) {
                new_ctr &= ~(1U << 6); /* SQMON toggle cleared */
            }
            /* CCPL (bit 2) */
            if (val & (1U << 2)) {
                new_ctr |= (1U << 2);
            }
            s->dcpctr = new_ctr;
        }
        break;
    case USB_PIPESEL:
        s->pipesel = val & 0x000F;
        break;
    case USB_PIPECFG:
        {
            uint8_t p = s->pipesel & 0x0F;
            if (p > 0 && p < USB_PIPE_MAX) {
                const RxUSBFPipeCap *cap = &rx66n_pipe_caps[p];
                uint8_t requested_type = (val >> 14) & 0x03;
                bool requested_dblb = (val & (1U << 9)) != 0;

                /* NC-28: Enforce silicon capabilities */
                if (!(cap->allowed_types_mask & (1 << requested_type))) {
                    qemu_log_mask(LOG_GUEST_ERROR,
                                  "rx_usbf: Pipe %d cannot be configured as type 0x%X (allowed: mask 0x%02X)!\n",
                                  p, requested_type, cap->allowed_types_mask);
                    val &= ~(0x03U << 14);
                }

                if (requested_dblb && !cap->double_buffer_allowed) {
                    qemu_log_mask(LOG_GUEST_ERROR,
                                  "rx_usbf: Pipe %d does not support double-buffering (DBLB=1)!\n", p);
                    val &= ~(1U << 9);
                }

                s->pipes[p].cfg = val & 0xE73F;
            }
        }
        break;
    case USB_PIPEMAXP:
        {
            uint8_t p = s->pipesel & 0x0F;
            if (p > 0 && p < USB_PIPE_MAX) {
                const RxUSBFPipeCap *cap = &rx66n_pipe_caps[p];
                uint16_t mxps = val & 0x03FF;
                if (mxps > cap->max_capacity) {
                    qemu_log_mask(LOG_GUEST_ERROR,
                                  "rx_usbf: Pipe %d MXPS %d exceeds hardware capacity %d!\n",
                                  p, mxps, cap->max_capacity);
                    val = (val & ~0x03FF) | cap->max_capacity;
                }
                s->pipes[p].maxp = val & 0x03FF;
            }
        }
        break;
    case USB_PIPEPERI:
        {
            uint8_t p = s->pipesel & 0x0F;
            if (p > 0 && p < USB_PIPE_MAX) {
                s->pipes[p].peri = val & 0x000F;
            }
        }
        break;
    case USB_PIPE1CTR ... USB_PIPE9CTR:
        {
            uint8_t p = 1 + ((offset - USB_PIPE1CTR) >> 1);
            if (p < USB_PIPE_MAX) {
                uint16_t pid = val & 0x0003;
                uint16_t new_ctr = s->pipes[p].ctr & ~0x0003;
                new_ctr |= pid;
                if (val & (1U << 7)) {
                    new_ctr |= (1U << 6);
                }
                if (val & (1U << 8)) {
                    new_ctr &= ~(1U << 6);
                }
                s->pipes[p].ctr = new_ctr;
            }
        }
        break;
    case USB_USBREQ:
        s->usbreq = val;
        break;
    case USB_USBVAL:
        s->usbval = val;
        break;
    case USB_USBINDX:
        s->usbindx = val;
        break;
    case USB_USBLENG:
        s->usbleng = val;
        break;
    default:
        qemu_log_mask(LOG_UNIMP, "rx_usbf: unimplemented write at 0x%" HWADDR_PRIx "\n", offset);
        break;
    }
}

static const MemoryRegionOps rx_usbf_ops = {
    .read = rx_usbf_read,
    .write = rx_usbf_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 2,
        .max_access_size = 2,
    },
    .impl = {
        .min_access_size = 2,
        .max_access_size = 2,
    },
};

static void rx_usbf_reset(DeviceState *dev)
{
    RxUSBFState *s = RX_USBF(dev);

    s->syscfg = 0;
    s->syssts0 = 0;
    s->dvstctr0 = 0;
    s->cfifosel = 0;
    s->cfifoctr = 0;
    s->d0fifosel = 0;
    s->d0fifoctr = 0;
    s->d1fifosel = 0;
    s->d1fifoctr = 0;
    s->intenb0 = 0;
    s->intsts0 = 0;
    s->brdyenb = 0;
    s->brdysts = 0;
    s->nrdyenb = 0;
    s->nrdysts = 0;
    s->bempenb = 0;
    s->bempsts = 0;
    s->usbaddr = 0;

    s->dcpcfg = 0;
    s->dcpmaxp = 64;
    s->dcpctr = 0;
    s->usbreq = 0;
    s->usbval = 0;
    s->usbindx = 0;
    s->usbleng = 0;

    s->pipesel = 0;

    for (int i = 0; i < USB_PIPE_MAX; i++) {
        s->pipes[i].cfg = 0;
        s->pipes[i].maxp = (i == 0) ? 64 : 0;
        s->pipes[i].peri = 0;
        s->pipes[i].ctr = 0;
        memset(s->pipes[i].fifo, 0, USB_PIPE_FIFO_MAX_SIZE);
        s->pipes[i].fifo_head = 0;
        s->pipes[i].fifo_tail = 0;
        s->pipes[i].fifo_count = 0;
    }

    qemu_set_irq(s->irq, 0);
}

static int rx_usbf_post_load(void *opaque, int version_id)
{
    RxUSBFState *s = opaque;

    for (int i = 0; i < USB_PIPE_MAX; i++) {
        s->pipes[i].fifo_head %= USB_PIPE_FIFO_MAX_SIZE;
        s->pipes[i].fifo_tail %= USB_PIPE_FIFO_MAX_SIZE;
        if (s->pipes[i].fifo_count > USB_PIPE_FIFO_MAX_SIZE) {
            s->pipes[i].fifo_count = USB_PIPE_FIFO_MAX_SIZE;
        }
    }
    rx_usbf_update_irq(s);
    return 0;
}

static void rx_usbf_init(Object *obj)
{
    SysBusDevice *d = SYS_BUS_DEVICE(obj);
    RxUSBFState *s = RX_USBF(obj);

    memory_region_init_io(&s->mmio, obj, &rx_usbf_ops, s,
                          TYPE_RX_USBF, 0x1000);
    sysbus_init_mmio(d, &s->mmio);
    sysbus_init_irq(d, &s->irq);
}

static const VMStateDescription vmstate_rx_usbf_pipe = {
    .name = "rx_usbf_pipe",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(cfg, RxUSBFPipe),
        VMSTATE_UINT16(maxp, RxUSBFPipe),
        VMSTATE_UINT16(peri, RxUSBFPipe),
        VMSTATE_UINT16(ctr, RxUSBFPipe),
        VMSTATE_BUFFER(fifo, RxUSBFPipe),
        VMSTATE_UINT16(fifo_head, RxUSBFPipe),
        VMSTATE_UINT16(fifo_tail, RxUSBFPipe),
        VMSTATE_UINT16(fifo_count, RxUSBFPipe),
        VMSTATE_END_OF_LIST()
    }
};

static const VMStateDescription vmstate_rx_usbf = {
    .name = "rx_usbf",
    .version_id = 1,
    .minimum_version_id = 1,
    .post_load = rx_usbf_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(syscfg, RxUSBFState),
        VMSTATE_UINT16(syssts0, RxUSBFState),
        VMSTATE_UINT16(dvstctr0, RxUSBFState),
        VMSTATE_UINT16(cfifosel, RxUSBFState),
        VMSTATE_UINT16(cfifoctr, RxUSBFState),
        VMSTATE_UINT16(d0fifosel, RxUSBFState),
        VMSTATE_UINT16(d0fifoctr, RxUSBFState),
        VMSTATE_UINT16(d1fifosel, RxUSBFState),
        VMSTATE_UINT16(d1fifoctr, RxUSBFState),
        VMSTATE_UINT16(intenb0, RxUSBFState),
        VMSTATE_UINT16(intsts0, RxUSBFState),
        VMSTATE_UINT16(brdyenb, RxUSBFState),
        VMSTATE_UINT16(brdysts, RxUSBFState),
        VMSTATE_UINT16(nrdyenb, RxUSBFState),
        VMSTATE_UINT16(nrdysts, RxUSBFState),
        VMSTATE_UINT16(bempenb, RxUSBFState),
        VMSTATE_UINT16(bempsts, RxUSBFState),
        VMSTATE_UINT16(usbaddr, RxUSBFState),
        VMSTATE_UINT16(dcpcfg, RxUSBFState),
        VMSTATE_UINT16(dcpmaxp, RxUSBFState),
        VMSTATE_UINT16(dcpctr, RxUSBFState),
        VMSTATE_UINT16(usbreq, RxUSBFState),
        VMSTATE_UINT16(usbval, RxUSBFState),
        VMSTATE_UINT16(usbindx, RxUSBFState),
        VMSTATE_UINT16(usbleng, RxUSBFState),
        VMSTATE_UINT16(pipesel, RxUSBFState),
        VMSTATE_STRUCT_ARRAY(pipes, RxUSBFState, USB_PIPE_MAX, 1,
                             vmstate_rx_usbf_pipe, RxUSBFPipe),
        VMSTATE_END_OF_LIST()
    }
};

static void rx_usbf_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, rx_usbf_reset);
    dc->vmsd = &vmstate_rx_usbf;
}

static const TypeInfo rx_usbf_info = {
    .name          = TYPE_RX_USBF,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(RxUSBFState),
    .instance_init = rx_usbf_init,
    .class_init    = rx_usbf_class_init,
};

static void rx_usbf_register_types(void)
{
    type_register_static(&rx_usbf_info);
}

type_init(rx_usbf_register_types)
