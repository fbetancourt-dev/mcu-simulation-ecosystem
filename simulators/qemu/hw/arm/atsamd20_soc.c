/*
 * Microchip ATSAMD20 SoC Model for QEMU
 *
 * Production-hardened with DSU (DID), NVMCTRL (INTFLAG/STATUS), and PORT GPIO.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "system/address-spaces.h"
#include "system/system.h"
#include "hw/arm/atsamd20_soc.h"
#include "hw/core/qdev-clock.h"
#include "hw/misc/unimp.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* DSU (Device Service Unit) */
#define DSU_CTRL 0x00
#define DSU_STATUSA 0x01
#define DSU_STATUSB 0x02
#define DSU_DID  0x18

static uint64_t atsamd20_dsu_read(void *opaque, hwaddr offset, unsigned size)
{
    if (offset == DSU_DID) {
        return ATSAMD20E18A_DSU_DID;
    }
    return 0;
}

static void atsamd20_dsu_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
}

static const MemoryRegionOps atsamd20_dsu_ops = {
    .read = atsamd20_dsu_read,
    .write = atsamd20_dsu_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

/* SYSCTRL Register Offsets */
#define SYSCTRL_PCLKSR 0x0C

static uint64_t atsamd20_sysctrl_read(void *opaque, hwaddr offset, unsigned size)
{
    if (offset == SYSCTRL_PCLKSR) {
        /* All oscillators ready and locked (OSC8M, DFLL48M, etc.) */
        return 0x0000FFFF;
    }
    return 0;
}

static void atsamd20_sysctrl_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
}

static const MemoryRegionOps atsamd20_sysctrl_ops = {
    .read = atsamd20_sysctrl_read,
    .write = atsamd20_sysctrl_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

/* NVMCTRL Register Offsets */
#define NVMCTRL_INTFLAG 0x14
#define NVMCTRL_STATUS  0x18

static void atsamd20_flash_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAMD20SoCState *s = opaque;
    samd_nvmctrl_flash_write(&s->nvmctrl, offset, value, size);
}

static const MemoryRegionOps atsamd20_flash_ops = {
    .write = atsamd20_flash_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

/* PORT (GPIO Controller) with atomic SET/CLR/TGL */
static uint64_t atsamd20_port_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAMD20SoCState *s = opaque;
    int group = (offset >= 0x80) ? 1 : 0;
    hwaddr reg_off = offset & 0x7F;

    switch (reg_off) {
    case 0x00: /* DIR */
        return s->port_dir[group];
    case 0x10: /* OUT */
        return s->port_out[group];
    case 0x20: /* IN */
        return s->port_out[group]; /* Reflect output state */
    default:
        return 0;
    }
}

static void atsamd20_port_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAMD20SoCState *s = opaque;
    int group = (offset >= 0x80) ? 1 : 0;
    hwaddr reg_off = offset & 0x7F;
    uint32_t val32 = (uint32_t)value;
    uint32_t prev_out = s->port_out[group];

    switch (reg_off) {
    case 0x00: /* DIR */
        s->port_dir[group] = val32;
        break;
    case 0x04: /* DIRCLR */
        s->port_dir[group] &= ~val32;
        break;
    case 0x08: /* DIRSET */
        s->port_dir[group] |= val32;
        break;
    case 0x0C: /* DIRTGL */
        s->port_dir[group] ^= val32;
        break;
    case 0x10: /* OUT */
        s->port_out[group] = val32;
        break;
    case 0x14: /* OUTCLR */
        s->port_out[group] &= ~val32;
        break;
    case 0x18: /* OUTSET */
        s->port_out[group] |= val32;
        break;
    case 0x1C: /* OUTTGL */
        s->port_out[group] ^= val32;
        break;
    default:
        break;
    }

    /*
     * Architectural Signal Coupling Abstraction:
     * In physical ATSAMD20 silicon, EXTINT[15:0] lines enter through PORT.PMUX
     * (with PINCFG.PMUXEN = 1 selecting peripheral function A). In this QEMU model,
     * transitions on PORTA.OUT[15:0] directly drive samd_eic_set_extint() to provide
     * a clean, deterministic stimulus injection point for bare-metal qualification tests
     * without requiring PMUX/PINCFG configuration overhead or pin aliasing (PA16+/PB).
     */
    if (group == 0 && s->port_out[0] != prev_out) {
        uint32_t diff = s->port_out[0] ^ prev_out;
        for (int pin = 0; pin < 16; pin++) {
            if (diff & (1 << pin)) {
                samd_eic_set_extint(&s->eic, pin, (s->port_out[0] >> pin) & 1);
            }
        }
    }
}

static const MemoryRegionOps atsamd20_port_ops = {
    .read = atsamd20_port_read,
    .write = atsamd20_port_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

static uint64_t atsamd20_stub_read(void *opaque, hwaddr offset, unsigned size)
{
    return 0;
}

static void atsamd20_stub_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
}

static const MemoryRegionOps atsamd20_stub_ops = {
    .read = atsamd20_stub_read,
    .write = atsamd20_stub_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

static void atsamd20_soc_init(Object *obj)
{
    ATSAMD20SoCState *s = ATSAMD20_SOC(obj);

    s->sysclk = qdev_init_clock_in(DEVICE(s), "sysclk", NULL, NULL, 0);

    object_initialize_child(obj, "armv7m", &s->armv7m, TYPE_ARMV7M);

    object_initialize_child(obj, "sercom0", &s->sercom0, TYPE_SAMD20_UART);
    object_initialize_child(obj, "sercom1", &s->sercom1, TYPE_SAMD20_UART);
    object_initialize_child(obj, "gclk", &s->gclk, TYPE_SAMD20_GCLK);
    object_initialize_child(obj, "tc0", &s->tc0, TYPE_SAMD20_TC);
    object_initialize_child(obj, "evsys", &s->evsys, TYPE_SAMD_EVSYS);
    object_initialize_child(obj, "adc", &s->adc, TYPE_SAMD_ADC);
    object_initialize_child(obj, "eic", &s->eic, TYPE_SAMD_EIC);
    object_initialize_child(obj, "wdt", &s->wdt, TYPE_SAMD_WDT);
    object_initialize_child(obj, "rtc", &s->rtc, TYPE_SAMD_RTC);
    object_initialize_child(obj, "pm", &s->pm, TYPE_SAMD_PM);
    object_initialize_child(obj, "nvmctrl", &s->nvmctrl, TYPE_SAMD_NVMCTRL);
}

static void atsamd20_soc_realize(DeviceState *dev, Error **errp)
{
    ATSAMD20SoCState *s = ATSAMD20_SOC(dev);
    MemoryRegion *system_memory = get_system_memory();
    DeviceState *armv7m;

    /* 1. Flash memory (256 KB) with write interception for page buffer */
    memory_region_init_rom_device(&s->flash, OBJECT(dev), &atsamd20_flash_ops, s,
                                  "atsamd20.flash", ATSAMD20_FLASH_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, ATSAMD20_FLASH_BASE, &s->flash);

    /* 2. SRAM memory (32 KB) */
    memory_region_init_ram(&s->sram, OBJECT(dev), "atsamd20.sram",
                           ATSAMD20_SRAM_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, ATSAMD20_SRAM_BASE, &s->sram);

    /* 3. Core: ARM Cortex-M0+ */
    armv7m = DEVICE(&s->armv7m);
    qdev_prop_set_uint32(armv7m, "num-irq", 32);
    qdev_prop_set_string(armv7m, "cpu-type", ARM_CPU_TYPE_NAME("cortex-m0"));
    qdev_prop_set_bit(armv7m, "enable-bitband", false);
    qdev_connect_clock_in(armv7m, "cpuclk", s->sysclk);
    object_property_set_link(OBJECT(&s->armv7m), "memory",
                             OBJECT(system_memory), &error_abort);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->armv7m), errp)) {
        return;
    }

    /* 4. Peripheral Stubs & Hardware Controllers */
    memory_region_init_io(&s->dsu_iomem, OBJECT(dev), &atsamd20_dsu_ops,
                          s, "atsamd20.dsu", 0x100);
    memory_region_add_subregion(system_memory, ATSAMD20_DSU_BASE, &s->dsu_iomem);

    memory_region_init_io(&s->sysctrl_iomem, OBJECT(dev), &atsamd20_sysctrl_ops,
                          s, "atsamd20.sysctrl", 0x80);
    memory_region_add_subregion(system_memory, ATSAMD20_SYSCTRL_BASE, &s->sysctrl_iomem);

    /* Real PM (Power Manager) Model */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->pm), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->pm), 0, ATSAMD20_PM_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->pm), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD20_PM_IRQ));

    /* Real GCLK v1 Model */
    qdev_connect_clock_in(DEVICE(&s->gclk), "pclk", s->sysclk);
    qdev_connect_clock_in(DEVICE(&s->gclk), "gen_in", s->sysclk);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->gclk), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->gclk), 0, ATSAMD20_GCLK_BASE);

    /* Real NVMCTRL v1 Model */
    qdev_prop_set_uint8(DEVICE(&s->nvmctrl), "version", SAMD_NVMCTRL_VERSION_V1);
    qdev_prop_set_uint32(DEVICE(&s->nvmctrl), "flash-size", ATSAMD20_FLASH_SIZE);
    s->nvmctrl.flash_data = memory_region_get_ram_ptr(&s->flash);
    s->nvmctrl.flash_mr = &s->flash;
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->nvmctrl), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->nvmctrl), 0, ATSAMD20_NVMCTRL_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->nvmctrl), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD20_NVMCTRL_IRQ));

    memory_region_init_io(&s->port_iomem, OBJECT(dev), &atsamd20_port_ops,
                          s, "atsamd20.port", 0x200);
    memory_region_add_subregion(system_memory, ATSAMD20_PORT_BASE, &s->port_iomem);

    /* Real TC0 Model */
    qdev_connect_clock_in(DEVICE(&s->tc0), "pclk", s->sysclk);
    qdev_connect_clock_in(DEVICE(&s->tc0), "gclk",
                          qdev_get_clock_out(DEVICE(&s->gclk), "channel_out[20]"));
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->tc0), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->tc0), 0, ATSAMD20_TC0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->tc0), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD20_TC0_IRQ));

    /* 5. SERCOM0 -> IRQ 9 */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->sercom0), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->sercom0), 0, ATSAMD20_SERCOM0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->sercom0), 0,
                       qdev_get_gpio_in(armv7m, 9));

    /* 6. SERCOM1 -> IRQ 10 */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->sercom1), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->sercom1), 0, ATSAMD20_SERCOM1_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->sercom1), 0,
                       qdev_get_gpio_in(armv7m, 10));

    /* 7. EVSYS v1 (0x42000400, IRQ 8) */
    qdev_prop_set_bit(DEVICE(&s->evsys), "is-v2", false);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->evsys), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->evsys), 0, ATSAMD20_EVSYS_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->evsys), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD20_EVSYS_IRQ));

    /* 8. ADC v1 (0x42004000, IRQ 23) */
    qdev_prop_set_bit(DEVICE(&s->adc), "is-v2", false);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->adc), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->adc), 0, ATSAMD20_ADC_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->adc), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD20_ADC_IRQ));

    /* Connect EVSYS User 10 (ADC Start Conversion) to ADC event-in */
    qdev_connect_gpio_out_named(DEVICE(&s->evsys), "user-out", 10,
                                qdev_get_gpio_in(DEVICE(&s->adc), 0));

    /* 9. EIC (0x40001800, IRQ 4) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->eic), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->eic), 0, ATSAMD20_EIC_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->eic), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD20_EIC_IRQ));

    /* 10. WDT (0x40001000, IRQ 2) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->wdt), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->wdt), 0, ATSAMD20_WDT_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->wdt), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD20_WDT_IRQ));

    /* 11. RTC (0x40001400, IRQ 3) */
    qdev_connect_clock_in(DEVICE(&s->rtc), "gclk",
                          qdev_get_clock_out(DEVICE(&s->gclk), "channel_out[2]"));
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->rtc), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->rtc), 0, ATSAMD20_RTC_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->rtc), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD20_RTC_IRQ));
}

static void atsamd20_soc_reset(DeviceState *dev)
{
    ATSAMD20SoCState *s = ATSAMD20_SOC(dev);
    s->port_dir[0] = 0;
    s->port_dir[1] = 0;
    s->port_out[0] = 0;
    s->port_out[1] = 0;
}

static void atsamd20_soc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->realize = atsamd20_soc_realize;
    device_class_set_legacy_reset(dc, atsamd20_soc_reset);
}

static const TypeInfo atsamd20_soc_info = {
    .name          = TYPE_ATSAMD20_SOC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(ATSAMD20SoCState),
    .instance_init = atsamd20_soc_init,
    .class_init    = atsamd20_soc_class_init,
};

static void atsamd20_soc_register_types(void)
{
    type_register_static(&atsamd20_soc_info);
}

type_init(atsamd20_soc_register_types)
