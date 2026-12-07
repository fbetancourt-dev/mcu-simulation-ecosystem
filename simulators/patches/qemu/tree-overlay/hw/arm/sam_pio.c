/*
 * Microchip / Atmel SAM Parallel I/O Controller (PIO)
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/sam_pio.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/main-loop.h"

/* Register Offsets */
#define PIO_PER   0x00 /* PIO Enable Register */
#define PIO_PDR   0x04 /* PIO Disable Register */
#define PIO_PSR   0x08 /* PIO Status Register */
#define PIO_OER   0x10 /* Output Enable Register */
#define PIO_ODR   0x14 /* Output Disable Register */
#define PIO_OSR     0x18 /* Output Status Register */
#define PIO_IFER    0x20 /* Glitch Input Filter Enable */
#define PIO_IFDR    0x24 /* Glitch Input Filter Disable */
#define PIO_IFSR    0x28 /* Glitch Input Filter Status */
#define PIO_SODR    0x30 /* Set Output Data Register */
#define PIO_CODR  0x34 /* Clear Output Data Register */
#define PIO_ODSR    0x38 /* Output Data Status Register */
#define PIO_PDSR    0x3C /* Pin Data Status Register */
#define PIO_IER     0x40 /* Interrupt Enable Register */
#define PIO_IDR     0x44 /* Interrupt Disable Register */
#define PIO_IMR     0x48 /* Interrupt Mask Register */
#define PIO_ISR     0x4C /* Interrupt Status Register */
#define PIO_MDER    0x50 /* Multi-driver Enable */
#define PIO_MDDR    0x54 /* Multi-driver Disable */
#define PIO_MDSR    0x58 /* Multi-driver Status */
#define PIO_PUDR    0x60 /* Pull-up Disable Register */
#define PIO_PUER    0x64 /* Pull-up Enable Register */
#define PIO_PUSR    0x68 /* Pull-up Status Register */
#define PIO_ABCDSR1 0x70 /* Peripheral Select Register 1 */
#define PIO_ABCDSR2 0x74 /* Peripheral Select Register 2 */
#define PIO_IFSCDR  0x80 /* Input Filter Slow Clock Disable */
#define PIO_IFSCER  0x84 /* Input Filter Slow Clock Enable */
#define PIO_IFSCSR  0x88 /* Input Filter Slow Clock Status */
#define PIO_SCDR    0x8C /* Slow Clock Divider Debouncing */
#define PIO_PPDDR   0x90 /* Pad Pull-down Disable */
#define PIO_PPDER   0x94 /* Pad Pull-down Enable */
#define PIO_PPDSR   0x98 /* Pad Pull-down Status */
#define PIO_OWER    0xA0 /* Output Write Enable Register */
#define PIO_OWDR    0xA4 /* Output Write Disable Register */
#define PIO_OWSR    0xA8 /* Output Write Status Register */
#define PIO_AIMER   0xB0 /* Additional Interrupt Modes Enable */
#define PIO_AIMDR   0xB4 /* Additional Interrupt Modes Disable */
#define PIO_AIMMR   0xB8 /* Additional Interrupt Modes Mask */
#define PIO_ESR     0xC0 /* Edge Select */
#define PIO_LSR     0xC4 /* Level Select */
#define PIO_ELSR    0xC8 /* Edge/Level Status */
#define PIO_FELLSR  0xD0 /* Falling Edge / Low-Level Select */
#define PIO_REHLSR  0xD4 /* Rising Edge / High-Level Select */
#define PIO_FRLHSR  0xD8 /* Fall/Rise - Low/High Status */
#define PIO_LOCKSR  0xE0 /* Lock Status */
#define PIO_WPMR    0xE4 /* Write Protection Mode Register */
#define PIO_WPSR    0xE8 /* Write Protection Status Register */
#define PIO_SCHMITT 0x100 /* Schmitt Trigger Register */
#define PIO_DRIVER  0x118 /* I/O Drive Register */
#define PIO_PCMR    0x150 /* Parallel Capture Mode Register */
#define PIO_PCIER   0x154 /* Parallel Capture Interrupt Enable */
#define PIO_PCIDR   0x158 /* Parallel Capture Interrupt Disable */
#define PIO_PCIMR   0x15C /* Parallel Capture Interrupt Mask */
#define PIO_PCISR   0x160 /* Parallel Capture Interrupt Status */
#define PIO_PCRHR   0x164 /* Parallel Capture Reception Holding */
#define PIO_VERSION 0x1FC /* Version Register */
#define PIO_WPKEY   0x50494F00U /* "PIO" */

static void sam_pio_update_irq(SamPioState *s)
{
    qemu_set_irq(s->irq, (s->isr & s->imr) != 0 ? 1 : 0);
}

static bool sam_pio_check_wp(SamPioState *s, hwaddr offset)
{
    if (s->wpmr & 1U) {
        s->wpsr = 1U | (((uint32_t)offset & 0xFFFFU) << 8);
        return false;
    }
    return true;
}

static void sam_pio_update_pins(SamPioState *s)
{
    uint32_t active_outputs = s->per & s->oer;
    uint32_t old_pdsr = s->pdsr;

    s->pdsr = (s->pdsr & ~active_outputs) | (s->odsr & active_outputs);

    /* Telemetry for PA5 User LED (Active Low) */
    if ((active_outputs & (1U << 5)) && ((old_pdsr ^ s->pdsr) & (1U << 5))) {
        bool led_on = !(s->pdsr & (1U << 5));
        printf("\n>>> [QEMU %s] User LED (Pin 5) -> %s (level=%d)\n",
               s->port_name, led_on ? "ON (Active Low)" : "OFF", (s->pdsr >> 5) & 1);
        fflush(stdout);
    }

    for (int i = 0; i < 32; i++) {
        if (active_outputs & (1U << i)) {
            qemu_set_irq(s->pin_out[i], (s->pdsr >> i) & 1);
        }
    }
    if (old_pdsr != s->pdsr) {
        s->isr |= (old_pdsr ^ s->pdsr);
        sam_pio_update_irq(s);
    }
}

static void sam_pio_set_input_pin(void *opaque, int pin, int level)
{
    SamPioState *s = opaque;
    if (pin < 0 || pin >= 32) {
        return;
    }

    /* Only update if configured as input */
    if (!(s->oer & (1U << pin))) {
        uint32_t old_pdsr = s->pdsr;
        if (level) {
            s->pdsr |= (1U << pin);
        } else {
            s->pdsr &= ~(1U << pin);
        }

        /* Telemetry for PA6 SD Card Detect (Active Low: 0=Card Inserted, 1=Card Ejected) */
        if (pin == 6 && ((old_pdsr ^ s->pdsr) & (1U << 6))) {
            bool card_inserted = !(s->pdsr & (1U << 6));
            printf("\n>>> [QEMU %s] SD Card Detect (Pin 6) -> %s (level=%d)\n",
                   s->port_name, card_inserted ? "CARD INSERTED (Active Low)" : "CARD EJECTED",
                   (s->pdsr >> 6) & 1);
            fflush(stdout);
        }

        /* Telemetry for PA11 Button (Active Low) */
        if (pin == 11 && ((old_pdsr ^ s->pdsr) & (1U << 11))) {
            bool btn_pressed = !(s->pdsr & (1U << 11));
            printf("\n>>> [QEMU %s] User Button SW0 (Pin 11) -> %s (level=%d)\n",
                   s->port_name, btn_pressed ? "PRESSED (Active Low)" : "RELEASED",
                   (s->pdsr >> 11) & 1);
            fflush(stdout);
        }
        if (old_pdsr != s->pdsr) {
            s->isr |= (old_pdsr ^ s->pdsr);
            sam_pio_update_irq(s);
        }
    }
}

static void sam_pio_fifo_read(void *opaque)
{
    SamPioState *s = opaque;
    char buf[128];
    ssize_t n = read(s->fifo_fd, buf, sizeof(buf) - 1);
    if (n <= 0) {
        return;
    }
    buf[n] = '\0';

    char *saveptr = NULL;
    char *line = strtok_r(buf, "\r\n;", &saveptr);
    while (line != NULL) {
        while (*line == ' ' || *line == '\t') {
            line++;
        }
        int pin = -1, level = -1;
        if (strncmp(line, "PA", 2) == 0 || strncmp(line, "pa", 2) == 0) {
            if (sscanf(line + 2, "%d=%d", &pin, &level) == 2) {
                sam_pio_set_input_pin(s, pin, level);
            }
        } else if (sscanf(line, "%d=%d", &pin, &level) == 2) {
            sam_pio_set_input_pin(s, pin, level);
        }
        line = strtok_r(NULL, "\r\n;", &saveptr);
    }
}

static uint64_t sam_pio_read(void *opaque, hwaddr offset, unsigned size)
{
    SamPioState *s = opaque;
    uint32_t val = 0;

    switch (offset) {
    case PIO_PSR:
        val = s->per;
        break;
    case PIO_OSR:
        val = s->oer;
        break;
    case PIO_IFSR:
        val = s->ifsr;
        break;
    case PIO_MDSR:
        val = s->mdsr;
        break;
    case PIO_IFSCSR:
        val = s->ifscsr;
        break;
    case PIO_SCDR:
        val = s->scdr;
        break;
    case PIO_PPDSR:
        val = s->ppdsr;
        break;
    case PIO_AIMMR:
        val = s->aimmr;
        break;
    case PIO_ELSR:
        val = s->elsr;
        break;
    case PIO_FRLHSR:
        val = s->frlhsr;
        break;
    case PIO_LOCKSR:
        val = 0;
        break;
    case PIO_ODSR:
        val = s->odsr;
        break;
    case PIO_PDSR:
        val = s->pdsr;
        break;
    case PIO_PUSR:
        val = s->puer;
        break;
    case PIO_IMR:
        val = s->imr;
        break;
    case PIO_ISR:
        val = s->isr;
        s->isr = 0;
        sam_pio_update_irq(s);
        break;
    case PIO_ABCDSR1:
        val = s->abcdsr1;
        break;
    case PIO_ABCDSR2:
        val = s->abcdsr2;
        break;
    case PIO_OWSR:
        val = s->owsr;
        break;
    case PIO_WPMR:
        val = s->wpmr & 1U;
        break;
    case PIO_WPSR:
        val = s->wpsr;
        s->wpsr = 0;
        break;
    case PIO_SCHMITT:
        val = s->schmitt;
        break;
    case PIO_DRIVER:
        val = s->driver;
        break;
    case PIO_PCMR:
        val = s->pcmr;
        break;
    case PIO_PCIMR:
        val = s->pcimr;
        break;
    case PIO_PCISR:
        val = s->pcisr;
        break;
    case PIO_PCRHR:
        val = s->pcrhr;
        break;
    case PIO_VERSION:
        val = 0x00000210U;
        break;
    default:
        break;
    }
    return val;
}

static void sam_pio_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    SamPioState *s = opaque;
    uint32_t val32 = value;

    switch (offset) {
    case PIO_PER:
        if (sam_pio_check_wp(s, offset)) {
            s->per |= val32;
            sam_pio_update_pins(s);
        }
        break;
    case PIO_PDR:
        if (sam_pio_check_wp(s, offset)) {
            s->per &= ~val32;
            sam_pio_update_pins(s);
        }
        break;
    case PIO_OER:
        if (sam_pio_check_wp(s, offset)) {
            s->oer |= val32;
            sam_pio_update_pins(s);
        }
        break;
    case PIO_ODR:
        if (sam_pio_check_wp(s, offset)) {
            s->oer &= ~val32;
            sam_pio_update_pins(s);
        }
        break;
    case PIO_IFER:
        if (sam_pio_check_wp(s, offset)) {
            s->ifsr |= val32;
        }
        break;
    case PIO_IFDR:
        if (sam_pio_check_wp(s, offset)) {
            s->ifsr &= ~val32;
        }
        break;
    case PIO_MDER:
        if (sam_pio_check_wp(s, offset)) {
            s->mdsr |= val32;
        }
        break;
    case PIO_MDDR:
        if (sam_pio_check_wp(s, offset)) {
            s->mdsr &= ~val32;
        }
        break;
    case PIO_IFSCDR:
        s->ifscsr &= ~val32;
        break;
    case PIO_IFSCER:
        s->ifscsr |= val32;
        break;
    case PIO_SCDR:
        s->scdr = val32 & 0x3FFFU;
        break;
    case PIO_PPDDR:
        if (sam_pio_check_wp(s, offset)) {
            s->ppdsr &= ~val32;
        }
        break;
    case PIO_PPDER:
        if (sam_pio_check_wp(s, offset)) {
            s->ppdsr |= val32;
        }
        break;
    case PIO_AIMER:
        s->aimmr |= val32;
        break;
    case PIO_AIMDR:
        s->aimmr &= ~val32;
        break;
    case PIO_ESR:
        s->elsr &= ~val32;
        break;
    case PIO_LSR:
        s->elsr |= val32;
        break;
    case PIO_FELLSR:
        s->frlhsr &= ~val32;
        break;
    case PIO_REHLSR:
        s->frlhsr |= val32;
        break;
    case PIO_SODR:
        s->odsr |= val32;
        sam_pio_update_pins(s);
        break;
    case PIO_CODR:
        s->odsr &= ~val32;
        sam_pio_update_pins(s);
        break;
    case PIO_ODSR:
        s->odsr = (s->odsr & ~s->owsr) | (val32 & s->owsr);
        sam_pio_update_pins(s);
        break;
    case PIO_IER:
        s->imr |= val32;
        sam_pio_update_irq(s);
        break;
    case PIO_IDR:
        s->imr &= ~val32;
        sam_pio_update_irq(s);
        break;
    case PIO_PUER:
        if (sam_pio_check_wp(s, offset)) {
            /* PUSR is active-low per DS60001527D §32.6.1: 0 = pull-up enabled */
            s->puer &= ~val32;
        }
        break;
    case PIO_PUDR:
        if (sam_pio_check_wp(s, offset)) {
            s->puer |= val32;
        }
        break;
    case PIO_ABCDSR1:
        if (sam_pio_check_wp(s, offset)) {
            s->abcdsr1 = val32;
        }
        break;
    case PIO_ABCDSR2:
        if (sam_pio_check_wp(s, offset)) {
            s->abcdsr2 = val32;
        }
        break;
    case PIO_OWER:
        if (sam_pio_check_wp(s, offset)) {
            s->owsr |= val32;
        }
        break;
    case PIO_OWDR:
        if (sam_pio_check_wp(s, offset)) {
            s->owsr &= ~val32;
        }
        break;
    case PIO_WPMR:
        if ((val32 & 0xFFFFFF00U) == PIO_WPKEY) {
            s->wpmr = val32 & 1U;
        } else if (s->wpmr & 1U) {
            s->wpsr = 1U | (((uint32_t)offset & 0xFFFFU) << 8);
        }
        break;
    case PIO_SCHMITT:
        if (sam_pio_check_wp(s, offset)) {
            s->schmitt = val32;
        }
        break;
    case PIO_DRIVER:
        if (sam_pio_check_wp(s, offset)) {
            s->driver = val32;
        }
        break;
    case PIO_PCMR:
        s->pcmr = val32 & 0x331U;
        break;
    case PIO_PCIER:
        s->pcimr |= (val32 & 0xFU);
        break;
    case PIO_PCIDR:
        s->pcimr &= ~(val32 & 0xFU);
        break;
    default:
        break;
    }
}

static const MemoryRegionOps sam_pio_ops = {
    .read = sam_pio_read,
    .write = sam_pio_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
};

static void sam_pio_init(Object *obj)
{
    SamPioState *s = SAM_PIO(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &sam_pio_ops, s, TYPE_SAM_PIO, 0x200);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);

    qdev_init_gpio_out(DEVICE(obj), s->pin_out, 32);
    qdev_init_gpio_in(DEVICE(obj), sam_pio_set_input_pin, 32);
    s->port_name = g_strdup("PIOA");
    s->fifo_fd = -1;
}

static void sam_pio_realize(DeviceState *dev, Error **errp)
{
    SamPioState *s = SAM_PIO(dev);

    /* Only PIOA owns /tmp/qemu_gpio_in so PIOB..PIOE do not clobber the FIFO inode */
    if (!s->port_name || strcmp(s->port_name, "PIOA") != 0) {
        return;
    }

    /* Open Named Pipe /tmp/qemu_gpio_in for external stimulus injection */
    const char *fifo_path = "/tmp/qemu_gpio_in";
    unlink(fifo_path);
    if (mkfifo(fifo_path, 0666) == 0 || errno == EEXIST) {
        /* Open O_RDWR | O_NONBLOCK so FIFO does not close when external writers exit */
        s->fifo_fd = open(fifo_path, O_RDWR | O_NONBLOCK);
        if (s->fifo_fd >= 0) {
            qemu_set_fd_handler(s->fifo_fd, sam_pio_fifo_read, NULL, s);
            printf(">>> [QEMU %s] External GPIO Stimulus FIFO ready at %s\n",
                   s->port_name ? s->port_name : "PIOA", fifo_path);
            fflush(stdout);
        }
    }
}

static void sam_pio_reset(DeviceState *dev)
{
    SamPioState *s = SAM_PIO(dev);
    s->per = 0xFFFFFFFF;  /* Reset value: all pins controlled by PIO */
    s->oer = 0x00000000;
    s->odsr = 0x00000000;
    s->pdsr = 0xFFFFFFFF; /* Pull-ups keep input pins high by default */
    s->puer = 0x00000000; /* Active-low PUSR: 0 = pull-ups enabled at reset */
    s->imr = 0;
    s->isr = 0;
    s->abcdsr1 = 0;
    s->abcdsr2 = 0;
    s->owsr = 0;
    s->ifsr = 0;
    s->mdsr = 0;
    s->ifscsr = 0;
    s->scdr = 0;
    s->ppdsr = 0;
    s->schmitt = 0;
    s->driver = 0;
    s->pcmr = 0;
    s->pcimr = 0;
    s->wpmr = 0;
    s->wpsr = 0;
    sam_pio_update_irq(s);
}

static const Property sam_pio_properties[] = {
    DEFINE_PROP_STRING("port-name", SamPioState, port_name),
};

static void sam_pio_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = sam_pio_realize;
    device_class_set_legacy_reset(dc, sam_pio_reset);
    device_class_set_props(dc, sam_pio_properties);
}

static const TypeInfo sam_pio_info = {
    .name          = TYPE_SAM_PIO,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(SamPioState),
    .instance_init = sam_pio_init,
    .class_init    = sam_pio_class_init,
};

static void sam_pio_register_types(void)
{
    type_register_static(&sam_pio_info);
}

type_init(sam_pio_register_types)
