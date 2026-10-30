/*
 * NXP Kinetis General Purpose Input/Output (GPIO) Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "hw/arm/kinetis_gpio.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "qemu/log.h"
#include "qemu/module.h"

#define GPIO_PDOR 0x00
#define GPIO_PSOR 0x04
#define GPIO_PCOR 0x08
#define GPIO_PTOR 0x0C
#define GPIO_PDIR 0x10
#define GPIO_PDDR 0x14

static void kinetis_gpio_update_pins(KinetisGpioState *s)
{
    uint32_t active_outputs = s->pddr;
    uint32_t old_pdir = s->pdir;

    /* Update PDIR for pins configured as output to reflect PDOR */
    s->pdir = (s->pdir & ~active_outputs) | (s->pdor & active_outputs);

    /* Telemetry for FRDM-K64F & FRDM-K66F RGB LEDs (Active Low) */
    if (s->port_name && strcmp(s->port_name, "PORTB") == 0) {
        /* K64F Red: PTB22 */
        if ((active_outputs & (1U << 22)) && ((old_pdir ^ s->pdir) & (1U << 22))) {
            bool led_on = !(s->pdir & (1U << 22));
            printf("\n>>> [QEMU %s] RED LED (PTB22) -> %s (level=%d)\n",
                   s->port_name, led_on ? "ON (Active Low)" : "OFF", (s->pdir >> 22) & 1);
            fflush(stdout);
        }
        /* K64F Blue: PTB21 */
        if ((active_outputs & (1U << 21)) && ((old_pdir ^ s->pdir) & (1U << 21))) {
            bool led_on = !(s->pdir & (1U << 21));
            printf("\n>>> [QEMU %s] BLUE LED (PTB21) -> %s (level=%d)\n",
                   s->port_name, led_on ? "ON (Active Low)" : "OFF", (s->pdir >> 21) & 1);
            fflush(stdout);
        }
    } else if (s->port_name && strcmp(s->port_name, "PORTC") == 0) {
        /* K66F Red: PTC9 */
        if ((active_outputs & (1U << 9)) && ((old_pdir ^ s->pdir) & (1U << 9))) {
            bool led_on = !(s->pdir & (1U << 9));
            printf("\n>>> [QEMU %s] RED LED (PTC9) -> %s (level=%d)\n",
                   s->port_name, led_on ? "ON (Active Low)" : "OFF", (s->pdir >> 9) & 1);
            fflush(stdout);
        }
    } else if (s->port_name && strcmp(s->port_name, "PORTA") == 0) {
        /* K66F Blue: PTA11 */
        if ((active_outputs & (1U << 11)) && ((old_pdir ^ s->pdir) & (1U << 11))) {
            bool led_on = !(s->pdir & (1U << 11));
            printf("\n>>> [QEMU %s] BLUE LED (PTA11) -> %s (level=%d)\n",
                   s->port_name, led_on ? "ON (Active Low)" : "OFF", (s->pdir >> 11) & 1);
            fflush(stdout);
        }
    } else if (s->port_name && strcmp(s->port_name, "PORTE") == 0) {
        /* K64F Green: PTE26 */
        if ((active_outputs & (1U << 26)) && ((old_pdir ^ s->pdir) & (1U << 26))) {
            bool led_on = !(s->pdir & (1U << 26));
            printf("\n>>> [QEMU %s] GREEN LED (PTE26) -> %s (level=%d)\n",
                   s->port_name, led_on ? "ON (Active Low)" : "OFF", (s->pdir >> 26) & 1);
            fflush(stdout);
        }
        /* K66F Green: PTE6 */
        if ((active_outputs & (1U << 6)) && ((old_pdir ^ s->pdir) & (1U << 6))) {
            bool led_on = !(s->pdir & (1U << 6));
            printf("\n>>> [QEMU %s] GREEN LED (PTE6) -> %s (level=%d)\n",
                   s->port_name, led_on ? "ON (Active Low)" : "OFF", (s->pdir >> 6) & 1);
            fflush(stdout);
        }
    }

    for (int i = 0; i < KINETIS_GPIO_PIN_COUNT; i++) {
        if (active_outputs & (1U << i)) {
            qemu_set_irq(s->pin_out[i], (s->pdir >> i) & 1);
        }
    }
}

static void kinetis_gpio_set_input_pin(void *opaque, int pin, int level)
{
    KinetisGpioState *s = opaque;
    if (pin < 0 || pin >= KINETIS_GPIO_PIN_COUNT) {
        return;
    }

    /* Only update if configured as input */
    if (!(s->pddr & (1U << pin))) {
        if (level) {
            s->pdir |= (1U << pin);
        } else {
            s->pdir &= ~(1U << pin);
        }

        /* Telemetry for FRDM-K64F Buttons (Active Low) */
        if (s->port_name && strcmp(s->port_name, "PORTC") == 0 && pin == 6) {
            bool pressed = !(s->pdir & (1U << 6));
            printf("\n>>> [QEMU %s] User Button SW2 (PTC6) -> %s (level=%d)\n",
                   s->port_name, pressed ? "PRESSED (Active Low)" : "RELEASED",
                   (s->pdir >> 6) & 1);
            fflush(stdout);
        } else if (s->port_name && strcmp(s->port_name, "PORTA") == 0 && pin == 4) {
            bool pressed = !(s->pdir & (1U << 4));
            printf("\n>>> [QEMU %s] User Button SW3 (PTA4/NMI) -> %s (level=%d)\n",
                   s->port_name, pressed ? "PRESSED (Active Low)" : "RELEASED",
                   (s->pdir >> 4) & 1);
            fflush(stdout);
        }
    }
}

static uint64_t kinetis_gpio_read(void *opaque, hwaddr offset, unsigned size)
{
    KinetisGpioState *s = opaque;
    uint32_t val = 0;

    switch (offset) {
    case GPIO_PDOR:
        val = s->pdor;
        break;
    case GPIO_PDIR:
        val = s->pdir;
        break;
    case GPIO_PDDR:
        val = s->pddr;
        break;
    default:
        break;
    }
    return val;
}

static void kinetis_gpio_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    KinetisGpioState *s = opaque;
    uint32_t val32 = value;

    switch (offset) {
    case GPIO_PDOR:
        s->pdor = val32;
        kinetis_gpio_update_pins(s);
        break;
    case GPIO_PSOR:
        s->pdor |= val32;
        kinetis_gpio_update_pins(s);
        break;
    case GPIO_PCOR:
        s->pdor &= ~val32;
        kinetis_gpio_update_pins(s);
        break;
    case GPIO_PTOR:
        s->pdor ^= val32;
        kinetis_gpio_update_pins(s);
        break;
    case GPIO_PDDR:
        s->pddr = val32;
        kinetis_gpio_update_pins(s);
        break;
    default:
        break;
    }
}

static const MemoryRegionOps kinetis_gpio_ops = {
    .read = kinetis_gpio_read,
    .write = kinetis_gpio_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void kinetis_gpio_init(Object *obj)
{
    KinetisGpioState *s = KINETIS_GPIO(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &kinetis_gpio_ops, s,
                          "kinetis.gpio", 0x40);
    sysbus_init_mmio(sbd, &s->iomem);

    qdev_init_gpio_in(DEVICE(s), kinetis_gpio_set_input_pin, KINETIS_GPIO_PIN_COUNT);
    qdev_init_gpio_out(DEVICE(s), s->pin_out, KINETIS_GPIO_PIN_COUNT);

    /* Default inputs high with pull-ups */
    s->pdir = 0xFFFFFFFF;
    s->pdor = 0x00000000;
    s->pddr = 0x00000000;
}

static void kinetis_gpio_reset(DeviceState *dev)
{
    KinetisGpioState *s = KINETIS_GPIO(dev);
    s->pdir = 0xFFFFFFFF;
    s->pdor = 0x00000000;
    s->pddr = 0x00000000;
}

static const Property kinetis_gpio_properties[] = {
    DEFINE_PROP_STRING("port-name", KinetisGpioState, port_name),
};

static void kinetis_gpio_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    device_class_set_legacy_reset(dc, kinetis_gpio_reset);
    device_class_set_props(dc, kinetis_gpio_properties);
}

static const TypeInfo kinetis_gpio_info = {
    .name          = TYPE_KINETIS_GPIO,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(KinetisGpioState),
    .instance_init = kinetis_gpio_init,
    .class_init    = kinetis_gpio_class_init,
};

static void kinetis_gpio_register_types(void)
{
    type_register_static(&kinetis_gpio_info);
}

type_init(kinetis_gpio_register_types)
