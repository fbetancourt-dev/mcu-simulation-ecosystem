/*
 * Microchip SAM D20E18A and SAM D51P19A Board / Machine Models
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "hw/core/boards.h"
#include "hw/arm/boot.h"
#include "hw/core/qdev-clock.h"
#include "hw/arm/machines-qom.h"
#include "hw/core/qdev-properties-system.h"
#include "chardev/char-serial.h"
#include "system/system.h"
#include "hw/arm/atsamd20_soc.h"
#include "hw/arm/atsamd51_soc.h"

/* Clock frequencies */
#define ATSAMD20_CPU_FREQ  48000000ULL  /* 48 MHz */
#define ATSAMD51_CPU_FREQ 120000000ULL  /* 120 MHz */

/* ATSAMD20E18A Machine Init */
static void atsamd20e18a_init(MachineState *machine)
{
    DeviceState *dev;
    Clock *sysclk;
    ATSAMD20SoCState *soc;

    sysclk = clock_new(OBJECT(machine), "SYSCLK");
    clock_set_hz(sysclk, ATSAMD20_CPU_FREQ);

    dev = qdev_new(TYPE_ATSAMD20_SOC);
    soc = ATSAMD20_SOC(dev);
    qdev_connect_clock_in(dev, "sysclk", sysclk);

    if (serial_hd(0)) {
        qdev_prop_set_chr(DEVICE(&soc->sercom0), "chardev", serial_hd(0));
    }
    if (serial_hd(1)) {
        qdev_prop_set_chr(DEVICE(&soc->sercom1), "chardev", serial_hd(1));
    }

    sysbus_realize_and_unref(SYS_BUS_DEVICE(dev), &error_fatal);

    armv7m_load_kernel(soc->armv7m.cpu, machine->kernel_filename,
                       ATSAMD20_FLASH_BASE, ATSAMD20_FLASH_SIZE);
}

static void atsamd20e18a_machine_init(MachineClass *mc)
{
    mc->desc = "Microchip SAM D20E18A MCU (Cortex-M0+, 256KB Flash, 32KB SRAM)";
    mc->init = atsamd20e18a_init;
    mc->default_cpu_type = ARM_CPU_TYPE_NAME("cortex-m0");
    mc->default_ram_size = ATSAMD20_SRAM_SIZE;
}

DEFINE_MACHINE_ARM("atsamd20e18a", atsamd20e18a_machine_init)

/* ATSAMD51P19A Machine Init */
static void atsamd51p19a_init(MachineState *machine)
{
    DeviceState *dev;
    Clock *sysclk;
    ATSAMD51SoCState *soc;

    sysclk = clock_new(OBJECT(machine), "SYSCLK");
    clock_set_hz(sysclk, ATSAMD51_CPU_FREQ);

    dev = qdev_new(TYPE_ATSAMD51_SOC);
    soc = ATSAMD51_SOC(dev);
    qdev_connect_clock_in(dev, "sysclk", sysclk);

    if (serial_hd(0)) {
        qdev_prop_set_chr(DEVICE(&soc->sercom3), "chardev", serial_hd(0));
    }

    sysbus_realize_and_unref(SYS_BUS_DEVICE(dev), &error_fatal);

    armv7m_load_kernel(soc->armv7m.cpu, machine->kernel_filename,
                       ATSAMD51_FLASH_BASE, ATSAMD51_FLASH_SIZE);
}

static void atsamd51p19a_machine_init(MachineClass *mc)
{
    mc->desc = "Microchip SAM D51P19A MCU (Cortex-M4F, 512KB Flash, 192KB SRAM)";
    mc->init = atsamd51p19a_init;
    mc->default_cpu_type = ARM_CPU_TYPE_NAME("cortex-m4");
    mc->default_ram_size = ATSAMD51_SRAM_SIZE;
}

DEFINE_MACHINE_ARM("atsamd51p19a", atsamd51p19a_machine_init)
