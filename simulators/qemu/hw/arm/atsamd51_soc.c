/*
 * Microchip ATSAMD51 SoC Model for QEMU
 *
 * Production-hardened with DSU (DID), MCLK, NVMCTRL, 4-Port GPIO, and 4-line SERCOM vectoring.
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "system/address-spaces.h"
#include "system/system.h"
#include "hw/arm/atsamd51_soc.h"
#include "hw/core/qdev-clock.h"
#include "hw/misc/unimp.h"
#include "qemu/log.h"
#include "qemu/module.h"

/* DSU (Device Service Unit) */
#define DSU_DID 0x18

static uint64_t atsamd51_dsu_read(void *opaque, hwaddr offset, unsigned size)
{
    if (offset == DSU_DID) {
        return ATSAMD51P19A_DSU_DID;
    }
    return 0;
}

static void atsamd51_dsu_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
}

static const MemoryRegionOps atsamd51_dsu_ops = {
    .read = atsamd51_dsu_read,
    .write = atsamd51_dsu_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

/* PAC (Peripheral Access Controller @ 0x40000000) per DS60001507 §27 */
static uint64_t atsamd51_pac_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAMD51SoCState *s = opaque;
    switch (offset) {
    case 0x00: /* WRCTRL */
        return s->pac_wrctrl;
    case 0x04: /* EVCTRL */
        return s->pac_evctrl;
    case 0x10: /* INTFLAGAHB */
        return s->pac_intflagahb;
    case 0x34: /* STATUSA (Bridge A) */
        return s->pac_status[0];
    case 0x38: /* STATUSB (Bridge B) */
        return s->pac_status[1];
    case 0x3C: /* STATUSC (Bridge C) */
        return s->pac_status[2];
    case 0x40: /* STATUSD (Bridge D) */
        return s->pac_status[3];
    default:
        return 0;
    }
}

static void atsamd51_pac_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAMD51SoCState *s = opaque;
    uint32_t val32 = (uint32_t)value;

    switch (offset) {
    case 0x00: { /* WRCTRL */
        s->pac_wrctrl = val32;
        uint16_t perid = val32 & 0xFFFF;
        uint8_t key = (val32 >> 16) & 0xFF;
        int bank = perid / 32;
        int bit = perid % 32;

        if (bank >= 0 && bank < 4) {
            if (key == 0x01) { /* CLEAR: Unlock write protection if not permanently locked */
                if (!(s->pac_locked[bank] & (1U << bit))) {
                    s->pac_status[bank] &= ~(1U << bit);
                } else {
                    qemu_log_mask(LOG_GUEST_ERROR,
                                  "ATSAMD51 PAC: Peripheral %u is PERMANENTLY LOCKED, cannot CLEAR\n", perid);
                }
            } else if (key == 0x02) { /* SET: Enable write protection */
                s->pac_status[bank] |= (1U << bit);
            } else if (key == 0x03) { /* LOCK: Enable and lock permanently until reset */
                s->pac_status[bank] |= (1U << bit);
                s->pac_locked[bank] |= (1U << bit);
            }
        }
        break;
    }
    case 0x04: /* EVCTRL */
        s->pac_evctrl = val32;
        break;
    case 0x10: /* INTFLAGAHB: W1C */
        s->pac_intflagahb &= ~val32;
        break;
    case 0x34: /* STATUSA */
    case 0x38: /* STATUSB */
    case 0x3C: /* STATUSC */
    case 0x40: /* STATUSD */
        /* Silicon Truth: STATUS registers are strictly Read-Only */
        qemu_log_mask(LOG_GUEST_ERROR,
                      "ATSAMD51 PAC: Direct write to read-only STATUS at offset 0x%" HWADDR_PRIX " ignored\n", offset);
        break;
    default:
        break;
    }
}

static const MemoryRegionOps atsamd51_pac_ops = {
    .read = atsamd51_pac_read,
    .write = atsamd51_pac_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

/* MCLK Registers */
static uint64_t atsamd51_mclk_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAMD51SoCState *s = opaque;
    switch (offset) {
    case 0x05: /* CPUDIV */
        return s->mclk_cpudiv;
    case 0x10: /* AHBMASK */
        return s->mclk_ahbmask;
    case 0x14: /* APBAMASK */
        return s->mclk_apbamask;
    case 0x18: /* APBBMASK */
        return s->mclk_apbbmask;
    case 0x1C: /* APBCMASK */
        return s->mclk_apbcmask;
    case 0x20: /* APBDMASK */
        return s->mclk_apbdmask;
    default:
        return 0;
    }
}

static void atsamd51_mclk_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAMD51SoCState *s = opaque;
    uint32_t val32 = (uint32_t)value;
    switch (offset) {
    case 0x05:
        s->mclk_cpudiv = val32;
        break;
    case 0x10:
        s->mclk_ahbmask = val32;
        break;
    case 0x14:
        s->mclk_apbamask = val32;
        break;
    case 0x18:
        s->mclk_apbbmask = val32;
        break;
    case 0x1C:
        s->mclk_apbcmask = val32;
        break;
    case 0x20:
        s->mclk_apbdmask = val32;
        break;
    default:
        break;
    }
}

static const MemoryRegionOps atsamd51_mclk_ops = {
    .read = atsamd51_mclk_read,
    .write = atsamd51_mclk_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

static uint64_t atsamd51_oscctrl_read(void *opaque, hwaddr offset, unsigned size)
{
    /* DFLL and DPLL ready flags */
    if (offset == 0x18 || offset == 0x1C) {
        return 0xFFFFFFFF;
    }
    return 0;
}

static void atsamd51_oscctrl_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
}

static const MemoryRegionOps atsamd51_oscctrl_ops = {
    .read = atsamd51_oscctrl_read,
    .write = atsamd51_oscctrl_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

static void atsamd51_flash_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAMD51SoCState *s = opaque;
    samd_nvmctrl_flash_write(&s->nvmctrl, offset, value, size);
}

static const MemoryRegionOps atsamd51_flash_ops = {
    .write = atsamd51_flash_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

/* PORT (GPIO Controller for Port A, B, C, D) */
static uint64_t atsamd51_port_read(void *opaque, hwaddr offset, unsigned size)
{
    ATSAMD51SoCState *s = opaque;
    int group = (offset >> 7) & 0x3; /* 0x00, 0x80, 0x100, 0x180 */
    hwaddr reg_off = offset & 0x7F;

    switch (reg_off) {
    case 0x00: /* DIR */
        return s->port_dir[group];
    case 0x10: /* OUT */
        return s->port_out[group];
    case 0x20: /* IN */
        return s->port_out[group];
    default:
        return 0;
    }
}

static void atsamd51_port_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    ATSAMD51SoCState *s = opaque;
    int group = (offset >> 7) & 0x3;
    hwaddr reg_off = offset & 0x7F;
    uint32_t val32 = (uint32_t)value;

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
}

static const MemoryRegionOps atsamd51_port_ops = {
    .read = atsamd51_port_read,
    .write = atsamd51_port_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};


static void atsamd51_soc_init(Object *obj)
{
    ATSAMD51SoCState *s = ATSAMD51_SOC(obj);

    s->sysclk = qdev_init_clock_in(DEVICE(s), "sysclk", NULL, NULL, 0);

    object_initialize_child(obj, "armv7m", &s->armv7m, TYPE_ARMV7M);
    object_initialize_child(obj, "dmac", &s->dmac, TYPE_SAMD51_DMAC);
    object_initialize_child(obj, "sercom0", &s->sercom0, TYPE_SAMD_SERCOM);
    object_initialize_child(obj, "sercom3", &s->sercom3, TYPE_SAMD5_UART);
    object_initialize_child(obj, "gclk", &s->gclk, TYPE_SAMD51_GCLK);
    object_initialize_child(obj, "tc0", &s->tc0, TYPE_SAMD51_TC);
    object_initialize_child(obj, "tcc0", &s->tcc0, TYPE_SAMD_TCC);
    object_initialize_child(obj, "tcc1", &s->tcc1, TYPE_SAMD_TCC);
    object_initialize_child(obj, "evsys", &s->evsys, TYPE_SAMD_EVSYS);
    object_initialize_child(obj, "adc0", &s->adc0, TYPE_SAMD_ADC);
    object_initialize_child(obj, "adc1", &s->adc1, TYPE_SAMD_ADC);
    object_initialize_child(obj, "dac", &s->dac, TYPE_SAMD_DAC);
    object_initialize_child(obj, "usb", &s->usb, TYPE_SAMD_USB);
    object_initialize_child(obj, "nvmctrl", &s->nvmctrl, TYPE_SAMD_NVMCTRL);
    object_initialize_child(obj, "wdt", &s->wdt, TYPE_SAMD_WDT);
    object_initialize_child(obj, "trng", &s->trng, TYPE_SAMD_TRNG);
    object_initialize_child(obj, "eic", &s->eic, TYPE_SAMD_EIC);
    object_initialize_child(obj, "qspi", &s->qspi, TYPE_SAMD_QSPI);
    object_initialize_child(obj, "aes", &s->aes, TYPE_SAMD_AES);
    object_initialize_child(obj, "hmatrix", &s->hmatrix, TYPE_SAM_MATRIX);
    qdev_prop_set_bit(DEVICE(&s->hmatrix), "is-hmatrix", true);
}

static void atsamd51_soc_realize(DeviceState *dev, Error **errp)
{
    ATSAMD51SoCState *s = ATSAMD51_SOC(dev);
    MemoryRegion *system_memory = get_system_memory();
    DeviceState *armv7m;

    /* 1. Flash memory (512 KB) with write interception for page buffer */
    memory_region_init_rom_device(&s->flash, OBJECT(dev), &atsamd51_flash_ops, s,
                                  "atsamd51.flash", ATSAMD51_FLASH_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, ATSAMD51_FLASH_BASE, &s->flash);

    /* 2. SRAM memory (192 KB) */
    memory_region_init_ram(&s->sram, OBJECT(dev), "atsamd51.sram",
                           ATSAMD51_SRAM_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, ATSAMD51_SRAM_BASE, &s->sram);

    /* 3. Core: ARM Cortex-M4F */
    armv7m = DEVICE(&s->armv7m);
    qdev_prop_set_uint32(armv7m, "num-irq", 137);
    qdev_prop_set_string(armv7m, "cpu-type", ARM_CPU_TYPE_NAME("cortex-m4"));
    qdev_prop_set_bit(armv7m, "enable-bitband", false);
    qdev_connect_clock_in(armv7m, "cpuclk", s->sysclk);
    object_property_set_link(OBJECT(&s->armv7m), "memory",
                             OBJECT(system_memory), &error_abort);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->armv7m), errp)) {
        return;
    }

    /* 4. Peripheral Controllers */
    memory_region_init_io(&s->pac_iomem, OBJECT(dev), &atsamd51_pac_ops,
                          s, "atsamd51.pac", 0x4000);
    memory_region_add_subregion(system_memory, ATSAMD51_PAC_BASE, &s->pac_iomem);

    memory_region_init_io(&s->mclk_iomem, OBJECT(dev), &atsamd51_mclk_ops,
                          s, "atsamd51.mclk", 0x400);
    memory_region_add_subregion(system_memory, ATSAMD51_MCLK_BASE, &s->mclk_iomem);

    memory_region_init_io(&s->oscctrl_iomem, OBJECT(dev), &atsamd51_oscctrl_ops,
                          s, "atsamd51.oscctrl", 0x400);
    memory_region_add_subregion(system_memory, ATSAMD51_OSCCTRL_BASE, &s->oscctrl_iomem);

    /* Real GCLK v2 Model */
    qdev_connect_clock_in(DEVICE(&s->gclk), "pclk", s->sysclk);
    qdev_connect_clock_in(DEVICE(&s->gclk), "gen_in", s->sysclk);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->gclk), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->gclk), 0, ATSAMD51_GCLK_BASE);

    memory_region_init_io(&s->dsu_iomem, OBJECT(dev), &atsamd51_dsu_ops,
                          s, "atsamd51.dsu", 0x100);
    memory_region_add_subregion(system_memory, ATSAMD51_DSU_BASE, &s->dsu_iomem);

    /* Real NVMCTRL v2 Model */
    qdev_prop_set_uint8(DEVICE(&s->nvmctrl), "version", SAMD_NVMCTRL_VERSION_V2);
    qdev_prop_set_uint32(DEVICE(&s->nvmctrl), "flash-size", ATSAMD51_FLASH_SIZE);
    s->nvmctrl.flash_data = memory_region_get_ram_ptr(&s->flash);
    s->nvmctrl.flash_mr = &s->flash;
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->nvmctrl), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->nvmctrl), 0, ATSAMD51_NVMCTRL_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->nvmctrl), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD51_NVMCTRL_IRQ0));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->nvmctrl), 1,
                       qdev_get_gpio_in(armv7m, ATSAMD51_NVMCTRL_IRQ1));

    memory_region_init_io(&s->port_iomem, OBJECT(dev), &atsamd51_port_ops,
                          s, "atsamd51.port", 0x800);
    memory_region_add_subregion(system_memory, ATSAMD51_PORT_BASE, &s->port_iomem);

    /* Real DMAC (Direct Memory Access Controller) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->dmac), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->dmac), 0, ATSAMD51_DMAC_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->dmac), 0, qdev_get_gpio_in(armv7m, 31)); /* DMAC_0 */
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->dmac), 1, qdev_get_gpio_in(armv7m, 32)); /* DMAC_1 */
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->dmac), 2, qdev_get_gpio_in(armv7m, 33)); /* DMAC_2 */
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->dmac), 3, qdev_get_gpio_in(armv7m, 34)); /* DMAC_3 */
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->dmac), 4, qdev_get_gpio_in(armv7m, 35)); /* DMAC_OTHER */

    /* Real TC0 Model */
    qdev_connect_clock_in(DEVICE(&s->tc0), "pclk", s->sysclk);
    qdev_connect_clock_in(DEVICE(&s->tc0), "gclk",
                          qdev_get_clock_out(DEVICE(&s->gclk), "channel_out[9]")); /* Channel 9 is TC0/TC1 in SAMD51 */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->tc0), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->tc0), 0, ATSAMD51_TC0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->tc0), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD51_TC0_IRQ));

    /* TCC0 (6 Compare/Capture Channels, GCLK Channel 25) */
    qdev_prop_set_uint32(DEVICE(&s->tcc0), "num-channels", 6);
    qdev_connect_clock_in(DEVICE(&s->tcc0), "pclk", s->sysclk);
    qdev_connect_clock_in(DEVICE(&s->tcc0), "gclk",
                          qdev_get_clock_out(DEVICE(&s->gclk), "channel_out[25]"));
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->tcc0), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->tcc0), 0, ATSAMD51_TCC0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->tcc0), 0, qdev_get_gpio_in(armv7m, ATSAMD51_TCC0_IRQ_OVF));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->tcc0), 1, qdev_get_gpio_in(armv7m, ATSAMD51_TCC0_IRQ_MC0));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->tcc0), 2, qdev_get_gpio_in(armv7m, ATSAMD51_TCC0_IRQ_MC1));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->tcc0), 3, qdev_get_gpio_in(armv7m, ATSAMD51_TCC0_IRQ_MC2));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->tcc0), 4, qdev_get_gpio_in(armv7m, ATSAMD51_TCC0_IRQ_MC3));

    /* TCC1 (4 Compare/Capture Channels, GCLK Channel 25) */
    qdev_prop_set_uint32(DEVICE(&s->tcc1), "num-channels", 4);
    qdev_connect_clock_in(DEVICE(&s->tcc1), "pclk", s->sysclk);
    qdev_connect_clock_in(DEVICE(&s->tcc1), "gclk",
                          qdev_get_clock_out(DEVICE(&s->gclk), "channel_out[25]"));
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->tcc1), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->tcc1), 0, ATSAMD51_TCC1_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->tcc1), 0, qdev_get_gpio_in(armv7m, ATSAMD51_TCC1_IRQ_OVF));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->tcc1), 1, qdev_get_gpio_in(armv7m, ATSAMD51_TCC1_IRQ_MC0));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->tcc1), 2, qdev_get_gpio_in(armv7m, ATSAMD51_TCC1_IRQ_MC1));

    /* SERCOM0 Unified (SPI Master/Slave, I2C, USART) */
    qdev_prop_set_bit(DEVICE(&s->sercom0), "is-samd51", true);
    qdev_prop_set_bit(DEVICE(&s->sercom0), "spi-loopback", true);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->sercom0), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->sercom0), 0, ATSAMD51_SERCOM0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->sercom0), 0, qdev_get_gpio_in(armv7m, 46)); /* 0 */
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->sercom0), 1, qdev_get_gpio_in(armv7m, 47)); /* 1 */
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->sercom0), 2, qdev_get_gpio_in(armv7m, 48)); /* 2 */
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->sercom0), 3, qdev_get_gpio_in(armv7m, 49)); /* 3 */

    /* 5. SERCOM3 -> Connect 4 discrete IRQs to NVIC 58, 59, 60, 61 */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->sercom3), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->sercom3), 0, ATSAMD51_SERCOM3_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->sercom3), 0, qdev_get_gpio_in(armv7m, 58)); /* DRE */
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->sercom3), 1, qdev_get_gpio_in(armv7m, 59)); /* TXC */
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->sercom3), 2, qdev_get_gpio_in(armv7m, 60)); /* RXC */
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->sercom3), 3, qdev_get_gpio_in(armv7m, 61)); /* ERR */

    /* 6. EVSYS v2 Controller (0x4100E000, IRQs 36..40) */
    qdev_prop_set_bit(DEVICE(&s->evsys), "is-v2", true);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->evsys), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->evsys), 0, ATSAMD51_EVSYS_BASE);
    for (int i = 0; i < 5; i++) {
        sysbus_connect_irq(SYS_BUS_DEVICE(&s->evsys), i,
                           qdev_get_gpio_in(armv7m, ATSAMD51_EVSYS_IRQ0 + i));
    }

    /* 7. ADC0 (0x43001C00, IRQs 118, 119) */
    qdev_prop_set_bit(DEVICE(&s->adc0), "is-v2", true);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->adc0), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->adc0), 0, ATSAMD51_ADC0_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->adc0), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD51_ADC0_IRQ0));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->adc0), 1,
                       qdev_get_gpio_in(armv7m, ATSAMD51_ADC0_IRQ1));

    /* 8. ADC1 (0x43002000, IRQs 120, 121) */
    qdev_prop_set_bit(DEVICE(&s->adc1), "is-v2", true);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->adc1), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->adc1), 0, ATSAMD51_ADC1_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->adc1), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD51_ADC1_IRQ0));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->adc1), 1,
                       qdev_get_gpio_in(armv7m, ATSAMD51_ADC1_IRQ1));

    /* Connect EVSYS User 44 (ADC0 START) to ADC0 event-in */
    qdev_connect_gpio_out_named(DEVICE(&s->evsys), "user-out", 44,
                                qdev_get_gpio_in(DEVICE(&s->adc0), 0));

    /* Connect EVSYS User 46 (ADC1 START) to ADC1 event-in */
    qdev_connect_gpio_out_named(DEVICE(&s->evsys), "user-out", 46,
                                qdev_get_gpio_in(DEVICE(&s->adc1), 0));

    /* 9. DAC Dual 12-bit Controller (0x43002400, IRQs 123..127) */
    qdev_prop_set_bit(DEVICE(&s->dac), "is-v2", true);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->dac), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->dac), 0, ATSAMD51_DAC_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->dac), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD51_DAC_IRQ_OTHER));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->dac), 1,
                       qdev_get_gpio_in(armv7m, ATSAMD51_DAC_IRQ_EMPTY0));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->dac), 2,
                       qdev_get_gpio_in(armv7m, ATSAMD51_DAC_IRQ_EMPTY1));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->dac), 3,
                       qdev_get_gpio_in(armv7m, ATSAMD51_DAC_IRQ_RESRDY0));
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->dac), 4,
                       qdev_get_gpio_in(armv7m, ATSAMD51_DAC_IRQ_RESRDY1));

    /* 10. USB Full-Speed Device Controller (Base 0x41000000, IRQs 80..83) */
    s->usb.dma_as = &address_space_memory;
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->usb), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->usb), 0, ATSAMD51_USB_BASE);
    for (int i = 0; i < 4; i++) {
        sysbus_connect_irq(SYS_BUS_DEVICE(&s->usb), i,
                           qdev_get_gpio_in(armv7m, ATSAMD51_USB_IRQ0 + i));
    }

    /* 11. WDT v2 Watchdog Timer (Base 0x40002000, IRQ 10) */
    qdev_prop_set_bit(DEVICE(&s->wdt), "is-v2", true);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->wdt), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->wdt), 0, ATSAMD51_WDT_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->wdt), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD51_WDT_IRQ));

    /* 12. EIC v2 External Interrupt Controller (Base 0x40002800, IRQs 12..27) */
    qdev_prop_set_bit(DEVICE(&s->eic), "is-v2", true);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->eic), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->eic), 0, ATSAMD51_EIC_BASE);
    for (int i = 0; i < 16; i++) {
        sysbus_connect_irq(SYS_BUS_DEVICE(&s->eic), i + 1,
                           qdev_get_gpio_in(armv7m, ATSAMD51_EIC_IRQ_BASE + i));
    }

    /* 13. TRNG True Random Number Generator (Base 0x42002800, IRQ 131) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->trng), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->trng), 0, ATSAMD51_TRNG_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->trng), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD51_TRNG_IRQ));

    /* 14. QSPI Controller (Base 0x42003400, AHB XIP 0x04000000, IRQ 134) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->qspi), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->qspi), 0, ATSAMD51_QSPI_BASE);
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->qspi), 1, ATSAMD51_QSPI_AHB_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->qspi), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD51_QSPI_IRQ));

    /* 15. AES Controller (Base 0x42002400, IRQ 130) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->aes), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->aes), 0, ATSAMD51_AES_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(&s->aes), 0,
                       qdev_get_gpio_in(armv7m, ATSAMD51_AES_IRQ));

    /* 16. HMATRIX HSB Matrix (Base 0x4100C000) */
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->hmatrix), errp)) {
        return;
    }
    sysbus_mmio_map(SYS_BUS_DEVICE(&s->hmatrix), 0, ATSAMD51_HMATRIX_BASE);
}

static void atsamd51_soc_reset(DeviceState *dev)
{
    ATSAMD51SoCState *s = ATSAMD51_SOC(dev);
    s->mclk_cpudiv = 1;
    s->mclk_ahbmask = 0xFFFFFFFF;
    s->mclk_apbamask = 0xFFFFFFFF;
    s->mclk_apbbmask = 0xFFFFFFFF;
    s->mclk_apbcmask = 0xFFFFFFFF;
    s->mclk_apbdmask = 0xFFFFFFFF;
    for (int i = 0; i < 4; i++) {
        s->port_dir[i] = 0;
        s->port_out[i] = 0;
        s->pac_status[i] = 0;
        s->pac_locked[i] = 0;
    }
    s->pac_wrctrl = 0;
    s->pac_evctrl = 0;
    s->pac_intflagahb = 0;
}

static void atsamd51_soc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->realize = atsamd51_soc_realize;
    device_class_set_legacy_reset(dc, atsamd51_soc_reset);
}

static const TypeInfo atsamd51_soc_info = {
    .name          = TYPE_ATSAMD51_SOC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(ATSAMD51SoCState),
    .instance_init = atsamd51_soc_init,
    .class_init    = atsamd51_soc_class_init,
};

static void atsamd51_soc_register_types(void)
{
    type_register_static(&atsamd51_soc_info);
}

type_init(atsamd51_soc_register_types)
