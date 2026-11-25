/*
 * Microchip PIC32CX-SG SoC (Cortex-M4F)
 *
 * Target: PIC32CX1025SG41128T-I/Z2X (DS60001715)
 * Silicon Truth:
 *   - Cortex-M4F @ 120 MHz with FPU
 *   - 1024 KB Dual-Panel Flash (2x 512KB) at 0x00000000
 *   - 256 KB ECC SRAM at 0x20000000 (0x20000000 - 0x20040000)
 *   - DSU DID at 0x41002018 = 0x61870005 (Rev B1)
 *
 * Copyright (c) 2026 Francisco Betancourt / Antigravity
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "hw/arm/boot.h"
#include "hw/arm/pic32cx_sg_soc.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/qdev-clock.h"
#include "system/system.h"
#include "system/address-spaces.h"
#include "chardev/char-serial.h"
#include "hw/misc/unimp.h"
#include "qemu/log.h"

/* DSU (Device Service Unit) Register Offsets */
#define DSU_CTRL_OFFSET   0x00
#define DSU_STATUSA_OFFSET 0x01
#define DSU_STATUSB_OFFSET 0x02
#define DSU_DID_OFFSET    0x18

static uint64_t pic32cx_dsu_read(void *opaque, hwaddr offset, unsigned size)
{
    PIC32CXSGState *s = PIC32CX_SG_SOC(opaque);
    switch (offset) {
    case DSU_CTRL_OFFSET:
        return 0;
    case DSU_STATUSA_OFFSET:
        return 0x02; /* DONE = 1 */
    case DSU_STATUSB_OFFSET:
        return 0x00; /* Unprotected / DBGPROT = 0 */
    case DSU_DID_OFFSET:
        return s->dsu_did; /* 0x61870005 (PIC32CX1025SG41128 Rev B1) */
    default:
        return 0;
    }
}

static void pic32cx_dsu_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
}

static const MemoryRegionOps pic32cx_dsu_ops = {
    .read = pic32cx_dsu_read,
    .write = pic32cx_dsu_write,
    .endianness = DEVICE_NATIVE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

/* PAC (Peripheral Access Controller @ 0x40000000) per DS60001507 §27 */
static uint64_t pic32cx_pac_read(void *opaque, hwaddr offset, unsigned size)
{
    PIC32CXSGState *s = PIC32CX_SG_SOC(opaque);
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

static void pic32cx_pac_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    PIC32CXSGState *s = PIC32CX_SG_SOC(opaque);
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
                                  "PIC32CX PAC: Peripheral %u is PERMANENTLY LOCKED, cannot CLEAR\n", perid);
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
                      "PIC32CX PAC: Direct write to read-only STATUS at offset 0x%" HWADDR_PRIX " ignored\n", offset);
        break;
    default:
        break;
    }
}

static const MemoryRegionOps pic32cx_pac_ops = {
    .read = pic32cx_pac_read,
    .write = pic32cx_pac_write,
    .endianness = DEVICE_NATIVE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

static void pic32cx_sg_soc_init(Object *obj)
{
    PIC32CXSGState *s = PIC32CX_SG_SOC(obj);

    s->pac_wrctrl = 0;
    s->pac_evctrl = 0;
    s->pac_intflagahb = 0;
    for (int p = 0; p < 4; p++) {
        s->pac_status[p] = 0;
        s->pac_locked[p] = 0;
    }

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
    object_initialize_child(obj, "gmac", &s->gmac, TYPE_CADENCE_GEM);

    s->dsu_did = PIC32CX1025SG41128_DID;
}

static void pic32cx_flash_write(void *opaque, hwaddr offset, uint64_t value, unsigned size)
{
    PIC32CXSGState *s = opaque;
    samd_nvmctrl_flash_write(&s->nvmctrl, offset, value, size);
}

static const MemoryRegionOps pic32cx_flash_ops = {
    .write = pic32cx_flash_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
};

static void pic32cx_sg_soc_realize(DeviceState *dev, Error **errp)
{
    PIC32CXSGState *s = PIC32CX_SG_SOC(dev);
    MemoryRegion *system_memory = get_system_memory();
    DeviceState *armv7m;
    SysBusDevice *sbd;
    int i;

    /* 1. Flash memory (1024 KB dual-panel at 0x00000000) */
    memory_region_init_rom_device(&s->flash, OBJECT(dev), &pic32cx_flash_ops, s,
                                  "pic32cx.flash", PIC32CX_FLASH_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, PIC32CX_FLASH_BASE, &s->flash);

    /* 2. SRAM (256 KB ECC SRAM at 0x20000000) */
    memory_region_init_ram(&s->sram, OBJECT(dev), "pic32cx.sram",
                           PIC32CX_SRAM_SIZE, &error_fatal);
    memory_region_add_subregion(system_memory, PIC32CX_SRAM_BASE, &s->sram);

    /* 3. Cortex-M4F CPU with 138 NVIC lines */
    armv7m = DEVICE(&s->armv7m);
    qdev_prop_set_uint32(armv7m, "num-irq", PIC32CX_NUM_IRQS);
    qdev_prop_set_string(armv7m, "cpu-type", s->cpu_type ? s->cpu_type : ARM_CPU_TYPE_NAME("cortex-m4"));
    qdev_prop_set_bit(armv7m, "enable-bitband", false);
    qdev_connect_clock_in(armv7m, "cpuclk", s->sysclk);
    object_property_set_link(OBJECT(&s->armv7m), "memory",
                             OBJECT(system_memory), &error_abort);
    if (!sysbus_realize(SYS_BUS_DEVICE(&s->armv7m), errp)) {
        return;
    }

    /* 4. DSU (Device Service Unit at 0x41002000) */
    memory_region_init_io(&s->dsu_mem, OBJECT(dev), &pic32cx_dsu_ops, s,
                          "pic32cx.dsu", 0x1000);
    memory_region_add_subregion(system_memory, PIC32CX_DSU_BASE, &s->dsu_mem);

    /* 4b. PAC (Peripheral Access Controller at 0x40000000) per DS60001507 §27 */
    memory_region_init_io(&s->pac_mem, OBJECT(dev), &pic32cx_pac_ops, s,
                          "pic32cx.pac", 0x4000);
    memory_region_add_subregion(system_memory, PIC32CX_PAC_BASE, &s->pac_mem);

    /* 5. GCLK v2 */
    sbd = SYS_BUS_DEVICE(&s->gclk);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_GCLK_BASE);

    /* 6. NVMCTRL v2 */
    qdev_prop_set_uint8(DEVICE(&s->nvmctrl), "version", SAMD_NVMCTRL_VERSION_V2);
    qdev_prop_set_uint32(DEVICE(&s->nvmctrl), "flash-size", PIC32CX_FLASH_SIZE);
    s->nvmctrl.flash_data = memory_region_get_ram_ptr(&s->flash);
    s->nvmctrl.flash_mr = &s->flash;
    sbd = SYS_BUS_DEVICE(&s->nvmctrl);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_NVMCTRL_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_NVMCTRL_0));
    sysbus_connect_irq(sbd, 1, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_NVMCTRL_1));

    /* 7. SERCOM3 (Debug UART Console at 0x41014000) */
    sbd = SYS_BUS_DEVICE(&s->sercom3);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_SERCOM3_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, 58)); /* DRE */
    sysbus_connect_irq(sbd, 1, qdev_get_gpio_in(armv7m, 59)); /* TXC */
    sysbus_connect_irq(sbd, 2, qdev_get_gpio_in(armv7m, 60)); /* RXC */
    sysbus_connect_irq(sbd, 3, qdev_get_gpio_in(armv7m, 61)); /* ERR */

    /* 8. SERCOM0 (at 0x40003000) */
    sbd = SYS_BUS_DEVICE(&s->sercom0);
    qdev_prop_set_bit(DEVICE(&s->sercom0), "is-samd51", true);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_SERCOM0_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, 46));
    sysbus_connect_irq(sbd, 1, qdev_get_gpio_in(armv7m, 47));
    sysbus_connect_irq(sbd, 2, qdev_get_gpio_in(armv7m, 48));
    sysbus_connect_irq(sbd, 3, qdev_get_gpio_in(armv7m, 49));

    /* 9. DMAC (32-channel at 0x4100A000) */
    sbd = SYS_BUS_DEVICE(&s->dmac);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_DMAC_BASE);
    for (i = 0; i < 5; i++) {
        sysbus_connect_irq(sbd, i, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_DMAC_0 + i));
    }

    /* 10. TC0 (at 0x40003800) */
    sbd = SYS_BUS_DEVICE(&s->tc0);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_TC0_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_TC0));

    /* 11. TCC0 & TCC1 */
    sbd = SYS_BUS_DEVICE(&s->tcc0);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_TCC0_BASE);
    for (i = 0; i < 5; i++) {
        sysbus_connect_irq(sbd, i, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_TCC0_0 + i));
    }

    sbd = SYS_BUS_DEVICE(&s->tcc1);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_TCC1_BASE);
    for (i = 0; i < 3; i++) {
        sysbus_connect_irq(sbd, i, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_TCC1_0 + i));
    }

    /* 12. EVSYS v2 */
    qdev_prop_set_bit(DEVICE(&s->evsys), "is-v2", true);
    sbd = SYS_BUS_DEVICE(&s->evsys);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_EVSYS_BASE);
    for (i = 0; i < 5; i++) {
        sysbus_connect_irq(sbd, i, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_EVSYS_0 + i));
    }

    /* 13. ADC0 & ADC1 */
    qdev_prop_set_bit(DEVICE(&s->adc0), "is-v2", true);
    sbd = SYS_BUS_DEVICE(&s->adc0);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_ADC0_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_ADC0_RESRDY));
    sysbus_connect_irq(sbd, 1, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_ADC0_OTHER));

    qdev_prop_set_bit(DEVICE(&s->adc1), "is-v2", true);
    sbd = SYS_BUS_DEVICE(&s->adc1);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_ADC1_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_ADC1_RESRDY));
    sysbus_connect_irq(sbd, 1, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_ADC1_OTHER));

    /* 14. DAC Dual 12-bit (at 0x43002400) */
    qdev_prop_set_bit(DEVICE(&s->dac), "is-v2", true);
    sbd = SYS_BUS_DEVICE(&s->dac);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_DAC_BASE);
    for (i = 0; i < 5; i++) {
        sysbus_connect_irq(sbd, i, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_DAC_UNDERRUN0 + i));
    }

    /* 15. USB */
    s->usb.dma_as = &address_space_memory;
    sbd = SYS_BUS_DEVICE(&s->usb);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_USB_BASE);
    for (i = 0; i < 4; i++) {
        sysbus_connect_irq(sbd, i, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_USB_0 + i));
    }

    /* 16. WDT v2 */
    qdev_prop_set_bit(DEVICE(&s->wdt), "is-v2", true);
    sbd = SYS_BUS_DEVICE(&s->wdt);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_WDT_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_WDT));

    /* 17. TRNG */
    sbd = SYS_BUS_DEVICE(&s->trng);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_TRNG_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_TRNG));

    /* 18. EIC v2 */
    qdev_prop_set_bit(DEVICE(&s->eic), "is-v2", true);
    sbd = SYS_BUS_DEVICE(&s->eic);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_EIC_BASE);
    for (i = 0; i < 16; i++) {
        sysbus_connect_irq(sbd, i + 1, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_EIC_0 + i));
    }

    /* 19. QSPI Controller & AHB XIP Window (16MB at 0x04000000) */
    sbd = SYS_BUS_DEVICE(&s->qspi);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_QSPI_BASE);
    sysbus_mmio_map(sbd, 1, PIC32CX_QSPI_AHB_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_QSPI));

    /* 20. GMAC (Cadence GEM 10/100 Ethernet MAC at 0x42000800) -> IRQ 84 */
    object_property_set_link(OBJECT(&s->gmac), "dma",
                             OBJECT(system_memory), &error_fatal);
    qdev_prop_set_uint8(DEVICE(&s->gmac), "num-priority-queues", 1);
    sbd = SYS_BUS_DEVICE(&s->gmac);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_GMAC_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_GMAC));

    /* 20b. AES Controller at 0x42002400 -> IRQ 130 */
    sbd = SYS_BUS_DEVICE(&s->aes);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_AES_BASE);
    sysbus_connect_irq(sbd, 0, qdev_get_gpio_in(armv7m, PIC32CX_IRQ_AES));

    /* 20c. HMATRIX HSB Matrix at 0x4100C000 */
    sbd = SYS_BUS_DEVICE(&s->hmatrix);
    if (!sysbus_realize(sbd, errp)) {
        return;
    }
    sysbus_mmio_map(sbd, 0, PIC32CX_HMATRIX_BASE);

    /* 21. Benign / unimplemented peripherals */
    create_unimplemented_device("pic32cx.mclk", PIC32CX_MCLK_BASE, 0x400);
    create_unimplemented_device("pic32cx.oscctrl", PIC32CX_OSCCTRL_BASE, 0x400);
    create_unimplemented_device("pic32cx.osc32k", PIC32CX_OSC32K_BASE, 0x400);
    create_unimplemented_device("pic32cx.rtc", PIC32CX_RTC_BASE, 0x400);
    create_unimplemented_device("pic32cx.port", PIC32CX_PORT_BASE, 0x800);
    create_unimplemented_device("pic32cx.mcan0", PIC32CX_MCAN0_BASE, 0x400);
    create_unimplemented_device("pic32cx.mcan1", PIC32CX_MCAN1_BASE, 0x400);
}

static const Property pic32cx_sg_soc_properties[] = {
    DEFINE_PROP_STRING("cpu-type", PIC32CXSGState, cpu_type),
    DEFINE_PROP_UINT32("dsu-did", PIC32CXSGState, dsu_did, PIC32CX1025SG41128_DID),
};

static void pic32cx_sg_soc_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = pic32cx_sg_soc_realize;
    device_class_set_props(dc, pic32cx_sg_soc_properties);
}

static const TypeInfo pic32cx_sg_soc_type_info = {
    .name = TYPE_PIC32CX_SG_SOC,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(PIC32CXSGState),
    .instance_init = pic32cx_sg_soc_init,
    .class_init = pic32cx_sg_soc_class_init,
};

static void pic32cx_sg_soc_register_types(void)
{
    type_register_static(&pic32cx_sg_soc_type_info);
}

type_init(pic32cx_sg_soc_register_types)
