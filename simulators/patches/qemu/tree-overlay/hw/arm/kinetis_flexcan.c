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

#define CAN_MCR    0x00
#define CAN_CTRL1  0x04
#define CAN_TIMER  0x08
#define CAN_ECR    0x1C
#define CAN_ESR1   0x20
#define CAN_IMASK1 0x28
#define CAN_IFLAG1 0x30

#define CAN_MB_BASE 0x80
#define CAN_MB_SIZE 0x10

/* MCR Bits */
#define MCR_MDIS    (1U << 31)
#define MCR_FRZ     (1U << 30)
#define MCR_HALT    (1U << 28)
#define MCR_NOTRDY  (1U << 27)
#define MCR_SOFTRST (1U << 25)

/* CTRL1 Bits */
#define CTRL1_LPB   (1U << 12) /* Loop Back Mode */

static void kinetis_flexcan_update_irq(KinetisFlexcanState *s)
{
    bool mb_irq = (s->iflag1 & s->imask1) != 0;
    qemu_set_irq(s->irq_mb, mb_irq ? 1 : 0);
}

static uint64_t kinetis_flexcan_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisFlexcanState *s = opaque;

    if (offset >= CAN_MB_BASE && offset < (CAN_MB_BASE + KINETIS_FLEXCAN_NUM_MB * CAN_MB_SIZE)) {
        int mb_idx = (offset - CAN_MB_BASE) / CAN_MB_SIZE;
        int word_idx = ((offset - CAN_MB_BASE) % CAN_MB_SIZE) / 4;
        switch (word_idx) {
        case 0: return s->mb[mb_idx].cs;
        case 1: return s->mb[mb_idx].id;
        case 2: return s->mb[mb_idx].data[0];
        case 3: return s->mb[mb_idx].data[1];
        default: return 0;
        }
    }

    switch (offset) {
    case CAN_MCR:    return s->mcr;
    case CAN_CTRL1:  return s->ctrl1;
    case CAN_TIMER:  return s->timer++;
    case CAN_ECR:    return s->ecr;
    case CAN_ESR1:   return s->esr1;
    case CAN_IMASK1: return s->imask1;
    case CAN_IFLAG1: return s->iflag1;
    default:         return 0;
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
            uint8_t code = (val32 >> 24) & 0x0F;
            uint8_t dlc = (val32 >> 16) & 0x0F;

            /* Code 0x0C = TX Data Frame Transmission */
            if (code == 0x0C) {
                uint32_t tx_id = (s->mb[mb_idx].id >> 18) & 0x7FF; /* Standard 11-bit ID */
                printf("\n>>> [QEMU %s] CAN TX Frame MB%d: ID=0x%03X, DLC=%d, Payload=0x%08X %08X\n",
                       s->name ? s->name : "FlexCAN0", mb_idx, tx_id, dlc,
                       s->mb[mb_idx].data[0], s->mb[mb_idx].data[1]);
                fflush(stdout);

                /* MB0 transmission done flag */
                s->iflag1 |= (1U << mb_idx);
                s->mb[mb_idx].cs = (s->mb[mb_idx].cs & ~(0x0F << 24)) | (0x08 << 24); /* Code 0x8 = Inactive */

                /* If Loopback enabled -> route into MB1 (RX buffer) */
                if (s->ctrl1 & CTRL1_LPB) {
                    s->mb[1].id = s->mb[mb_idx].id;
                    s->mb[1].data[0] = s->mb[mb_idx].data[0];
                    s->mb[1].data[1] = s->mb[mb_idx].data[1];
                    s->mb[1].cs = (0x02 << 24) | (dlc << 16); /* Code 0x2 = FULL */
                    s->iflag1 |= (1U << 1); /* MB1 RX Flag */

                    printf(">>> [QEMU %s] CAN RX Loopback into MB1: ID=0x%03X, DLC=%d (IFLAG1=0x%02X)\n",
                           s->name ? s->name : "FlexCAN0", tx_id, dlc, s->iflag1);
                    fflush(stdout);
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

    s->mcr = 0xD890000F; /* Reset default: Freeze, Halt, 16 MBs */
    s->ctrl1 = 0;
    s->timer = 0;
    s->ecr = 0;
    s->esr1 = 0;
    s->imask1 = 0;
    s->iflag1 = 0;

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
