/*
 * NXP Kinetis FlexCAN Controller Implementation for QEMU
 *
 * Features:
 * - 16 Message Buffers (Standard 11-bit & Extended 29-bit frames)
 * - Internal Loop Back Mode (CTRL1_LPB)
 * - Interrupt Flag Management (IFLAG1 with W1C)
 * - Deterministic Zero-Host-Jitter execution
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/kinetis_flexcan.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

#define CAN_MCR        0x00
#define CAN_CTRL1      0x04
#define CAN_TIMER      0x08
#define CAN_RXMGMASK   0x10
#define CAN_RX14MASK   0x14
#define CAN_RX15MASK   0x18
#define CAN_ECR        0x1C
#define CAN_ESR1       0x20
#define CAN_IMASK1     0x28
#define CAN_IFLAG1     0x30

#define CAN_MB_BASE    0x80
#define CAN_MB_SIZE    0x10

#define CAN_RXIMR_BASE 0x880

/* MCR Bits */
#define MCR_MDIS    (1U << 31)
#define MCR_FRZ     (1U << 30)
#define MCR_HALT    (1U << 28)
#define MCR_NOTRDY  (1U << 27)
#define MCR_SOFTRST (1U << 25)
#define MCR_IRMQ    (1U << 20)

/* CTRL1 Bits */
#define CTRL1_LPB   (1U << 12) /* Loop Back Mode */

static void kinetis_flexcan_update_irq(KinetisFlexcanState *s)
{
    bool mb_irq = (s->iflag1 & s->imask1) != 0;
    qemu_set_irq(s->irq_mb, mb_irq ? 1 : 0);
}

void kinetis_flexcan_rx_frame(KinetisFlexcanState *s, int src_mb, uint32_t raw_id,
                              bool ide, bool rtr, uint8_t dlc,
                              uint32_t data0, uint32_t data1)
{
    int target_mb = -1;
    bool is_overrun = false;

    for (int i = 0; i < KINETIS_FLEXCAN_NUM_MB; i++) {
        if (i == src_mb) {
            continue; /* Skip transmitting mailbox */
        }

        uint8_t code = (s->mb[i].cs >> 24) & 0x0F;
        /* Only active RX buffers (EMPTY 0x4, FULL 0x2, OVERRUN 0x6) can match */
        if (code != 0x04 && code != 0x02 && code != 0x06) {
            continue;
        }

        /* Match IDE bit */
        bool mb_ide = (s->mb[i].cs & (1U << 21)) != 0;
        if (mb_ide != ide) {
            continue;
        }

        /* Determine mask */
        uint32_t mask;
        if (s->mcr & MCR_IRMQ) { /* Individual Rx Masking */
            mask = s->rximr[i];
        } else {
            mask = (i == 14) ? s->rx14mask : ((i == 15) ? s->rx15mask : s->rxmgmask);
        }

        /* Check ID matching */
        bool match = false;
        if (!ide) {
            /* Standard 11-bit ID in bits 28..18 */
            match = (((raw_id ^ s->mb[i].id) & mask & 0x1FFC0000) == 0);
        } else {
            /* Extended 29-bit ID in bits 28..0 */
            match = (((raw_id ^ s->mb[i].id) & mask & 0x1FFFFFFF) == 0);
        }

        if (!match) {
            continue;
        }

        /* Candidate match found */
        if (code == 0x04 && !s->mb[i].rx_locked) {
            /* Preferred: first unlocked EMPTY mailbox */
            target_mb = i;
            is_overrun = false;
            break;
        } else if ((code == 0x02 || code == 0x06) && target_mb == -1) {
            /* Potential OVERRUN candidate if no EMPTY mailbox found */
            target_mb = i;
            is_overrun = true;
        }
    }

    if (target_mb == -1) {
        /* Frame rejected by acceptance filters: discard silently without setting IFLAG */
        return;
    }

    /* If the selected mailbox is currently read-locked by CPU, protect buffer */
    if (s->mb[target_mb].rx_locked) {
        /* Mark OVERRUN flag without corrupting data buffer currently being read */
        s->mb[target_mb].cs = (0x06 << 24) | (s->mb[target_mb].cs & 0x00FFFFFF);
        s->iflag1 |= (1U << target_mb);
        kinetis_flexcan_update_irq(s);
        return;
    }

    /* Store frame into target mailbox */
    s->mb[target_mb].id = raw_id;
    s->mb[target_mb].data[0] = data0;
    s->mb[target_mb].data[1] = data1;

    uint8_t new_code = is_overrun ? 0x06 : 0x02; /* 0x06 = OVERRUN, 0x02 = FULL */
    s->mb[target_mb].cs = (new_code << 24) | (s->mb[target_mb].cs & (1U << 21)) |
                          ((uint32_t)dlc << 16) | (s->timer & 0xFFFF);
    s->iflag1 |= (1U << target_mb);
    kinetis_flexcan_update_irq(s);
}

static uint64_t kinetis_flexcan_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisFlexcanState *s = opaque;

    if (offset >= CAN_MB_BASE && offset < (CAN_MB_BASE + KINETIS_FLEXCAN_NUM_MB * CAN_MB_SIZE)) {
        int mb_idx = (offset - CAN_MB_BASE) / CAN_MB_SIZE;
        int word_idx = ((offset - CAN_MB_BASE) % CAN_MB_SIZE) / 4;
        switch (word_idx) {
        case 0: {
            uint32_t cs = s->mb[mb_idx].cs;
            uint8_t code = (cs >> 24) & 0x0F;
            /* Reading CS of received FULL (0x2) or OVERRUN (0x6) buffer activates CPU read lock */
            if (code == 0x02 || code == 0x06) {
                s->mb[mb_idx].rx_locked = true;
            }
            return cs;
        }
        case 1: return s->mb[mb_idx].id;
        case 2: return s->mb[mb_idx].data[0];
        case 3: return s->mb[mb_idx].data[1];
        default: return 0;
        }
    }

    if (offset >= CAN_RXIMR_BASE && offset < (CAN_RXIMR_BASE + KINETIS_FLEXCAN_NUM_MB * 4)) {
        int imr_idx = (offset - CAN_RXIMR_BASE) / 4;
        return s->rximr[imr_idx];
    }

    switch (offset) {
    case CAN_MCR:      return s->mcr;
    case CAN_CTRL1:    return s->ctrl1;
    case CAN_TIMER: {
        /* Reading CAN_TIMER unlocks all CPU read-locked mailboxes */
        for (int i = 0; i < KINETIS_FLEXCAN_NUM_MB; i++) {
            s->mb[i].rx_locked = false;
        }
        return s->timer++;
    }
    case CAN_RXMGMASK: return s->rxmgmask;
    case CAN_RX14MASK: return s->rx14mask;
    case CAN_RX15MASK: return s->rx15mask;
    case CAN_ECR:      return s->ecr;
    case CAN_ESR1:     return s->esr1;
    case CAN_IMASK1:   return s->imask1;
    case CAN_IFLAG1:   return s->iflag1;
    default:           return 0;
    }
}

static void kinetis_flexcan_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisFlexcanState *s = opaque;
    uint32_t val32 = (uint32_t)value;

    if (offset >= CAN_MB_BASE && offset < (CAN_MB_BASE + KINETIS_FLEXCAN_NUM_MB * CAN_MB_SIZE)) {
        int mb_idx = (offset - CAN_MB_BASE) / CAN_MB_SIZE;
        int word_idx = ((offset - CAN_MB_BASE) % CAN_MB_SIZE) / 4;

        switch (word_idx) {
        case 0: { /* CS Register write */
            s->mb[mb_idx].cs = val32;
            s->mb[mb_idx].rx_locked = false;
            uint8_t code = (val32 >> 24) & 0x0F;
            uint8_t dlc = (val32 >> 16) & 0x0F;
            bool ide = (val32 & (1U << 21)) != 0;
            bool rtr = (val32 & (1U << 20)) != 0;

            /* Code 0x0C = TX Data Frame Transmission */
            if (code == 0x0C) {
                uint32_t tx_id = ide ? (s->mb[mb_idx].id & 0x1FFFFFFF) : ((s->mb[mb_idx].id >> 18) & 0x7FF);
                printf("\n>>> [QEMU %s] CAN TX Frame MB%d: %s ID=0x%X, DLC=%d, Payload=0x%08X %08X\n",
                       s->name ? s->name : "FlexCAN0", mb_idx,
                       ide ? "EXT" : "STD", tx_id, dlc,
                       s->mb[mb_idx].data[0], s->mb[mb_idx].data[1]);
                fflush(stdout);

                /* MB transmission done flag */
                s->iflag1 |= (1U << mb_idx);
                s->mb[mb_idx].cs = (s->mb[mb_idx].cs & ~(0x0F << 24)) | (0x08 << 24); /* Code 0x8 = Inactive */

                /* If Loopback enabled -> route into acceptance filters */
                if (s->ctrl1 & CTRL1_LPB) {
                    kinetis_flexcan_rx_frame(s, mb_idx, s->mb[mb_idx].id, ide, rtr, dlc,
                                             s->mb[mb_idx].data[0], s->mb[mb_idx].data[1]);
                }
                kinetis_flexcan_update_irq(s);
            }
            break;
        }
        case 1:
            s->mb[mb_idx].id = val32;
            break;
        case 2:
            s->mb[mb_idx].data[0] = val32;
            break;
        case 3:
            s->mb[mb_idx].data[1] = val32;
            break;
        default:
            break;
        }
        return;
    }

    if (offset >= CAN_RXIMR_BASE && offset < (CAN_RXIMR_BASE + KINETIS_FLEXCAN_NUM_MB * 4)) {
        int imr_idx = (offset - CAN_RXIMR_BASE) / 4;
        s->rximr[imr_idx] = val32;
        return;
    }

    switch (offset) {
    case CAN_MCR:
        s->mcr = val32;
        if (val32 & MCR_SOFTRST) {
            s->mcr &= ~MCR_SOFTRST;
        }
        if (val32 & MCR_MDIS) {
            s->mcr |= (1U << 24); /* Low-power acknowledge (LPMACK) */
        }
        break;
    case CAN_CTRL1:
        s->ctrl1 = val32;
        break;
    case CAN_TIMER:
        s->timer = val32;
        for (int i = 0; i < KINETIS_FLEXCAN_NUM_MB; i++) {
            s->mb[i].rx_locked = false;
        }
        break;
    case CAN_RXMGMASK:
        s->rxmgmask = val32;
        break;
    case CAN_RX14MASK:
        s->rx14mask = val32;
        break;
    case CAN_RX15MASK:
        s->rx15mask = val32;
        break;
    case CAN_ECR:
        s->ecr = val32;
        break;
    case CAN_ESR1:
        s->esr1 &= ~val32; /* W1C */
        break;
    case CAN_IMASK1:
        s->imask1 = val32;
        kinetis_flexcan_update_irq(s);
        break;
    case CAN_IFLAG1:
        s->iflag1 &= ~val32; /* W1C */
        kinetis_flexcan_update_irq(s);
        break;
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_flexcan_ops = {
    .read = kinetis_flexcan_read,
    .write = kinetis_flexcan_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

static void kinetis_flexcan_reset(DeviceState *dev)
{
    KinetisFlexcanState *s = KINETIS_FLEXCAN(dev);

    s->mcr = 0xD880000F; /* Reset default: Freeze, Halt, 16 MBs, IRMQ=0 (Global Masking) */
    s->ctrl1 = 0;
    s->timer = 0;
    s->rxmgmask = 0xFFFFFFFF;
    s->rx14mask = 0xFFFFFFFF;
    s->rx15mask = 0xFFFFFFFF;
    s->ecr = 0;
    s->esr1 = 0;
    s->imask1 = 0;
    s->iflag1 = 0;

    for (int i = 0; i < KINETIS_FLEXCAN_NUM_MB; i++) {
        s->rximr[i] = 0xFFFFFFFF;
    }

    memset(s->mb, 0, sizeof(s->mb));
    qemu_set_irq(s->irq_mb, 0);
    qemu_set_irq(s->irq_busoff, 0);
}

static void kinetis_flexcan_init(Object *obj)
{
    KinetisFlexcanState *s = KINETIS_FLEXCAN(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &kinetis_flexcan_ops, s,
                          "kinetis-flexcan", 0x1000);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq_mb);
    sysbus_init_irq(sbd, &s->irq_busoff);
}

static const Property kinetis_flexcan_properties[] = {
    DEFINE_PROP_STRING("name", KinetisFlexcanState, name),
};

static void kinetis_flexcan_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, kinetis_flexcan_reset);
    device_class_set_props(dc, kinetis_flexcan_properties);
}

static const TypeInfo kinetis_flexcan_info = {
    .name          = TYPE_KINETIS_FLEXCAN,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisFlexcanState),
    .instance_init = kinetis_flexcan_init,
    .class_init    = kinetis_flexcan_class_init,
};

static void kinetis_flexcan_register_types(void)
{
    type_register_static(&kinetis_flexcan_info);
}

type_init(kinetis_flexcan_register_types)
