/*
 * NXP FRDM-K64F / MK64F12 / MK65 / MK66 Board Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "hw/core/boards.h"
#include "hw/arm/boot.h"
#include "hw/arm/kinetis_k6x.h"
#include "hw/core/qdev-clock.h"
#include "hw/arm/machines-qom.h"
#include "hw/core/qdev-properties-system.h"
#include "chardev/char-serial.h"
#include "system/system.h"

/* Default 120 MHz CPU Clock for K64, 180 MHz for K65/K66 */
#define K64F_CPU_FREQ 120000000ULL
#define K66F_CPU_FREQ 180000000ULL

static void frdm_k64f_init_common(MachineState *machine, uint32_t flash_size,
                                  uint32_t sram_u_size, uint64_t cpu_freq)
{
    DeviceState *dev;
    Clock *sysclk;
    KinetisK6xSoCState *soc;

    sysclk = clock_new(OBJECT(machine), "SYSCLK");
    clock_set_hz(sysclk, cpu_freq);

    dev = qdev_new(TYPE_KINETIS_K6X_SOC);
    soc = KINETIS_K6X_SOC(dev);
    qdev_prop_set_uint32(dev, "flash-size", flash_size);
    qdev_prop_set_uint32(dev, "sram-u-size", sram_u_size);
    qdev_connect_clock_in(dev, "sysclk", sysclk);

    /* Connect serial_hd(0) to UART0 */
    if (serial_hd(0)) {
        qdev_prop_set_chr(DEVICE(&soc->uart0), "chardev", serial_hd(0));
    }

    sysbus_realize_and_unref(SYS_BUS_DEVICE(dev), &error_fatal);

    /* Load firmware kernel */
    armv7m_load_kernel(soc->armv7m.cpu, machine->kernel_filename,
                       KINETIS_FLASH_BASE, flash_size);
}

static void frdm_k64f_init(MachineState *machine)
{
    frdm_k64f_init_common(machine, 1024 * 1024, 192 * 1024, K64F_CPU_FREQ);
}

static void mk65_init(MachineState *machine)
{
    frdm_k64f_init_common(machine, 2048 * 1024, 256 * 1024, K66F_CPU_FREQ);
}

static void mk66fn2m0_init(MachineState *machine)
{
    frdm_k64f_init_common(machine, 2048 * 1024, 256 * 1024, K66F_CPU_FREQ);
}

static void frdm_k64f_machine_init(MachineClass *mc)
{
    mc->desc = "NXP Freedom Development Platform for Kinetis K64F (FRDM-K64F)";
    mc->init = frdm_k64f_init;
    mc->default_cpu_type = ARM_CPU_TYPE_NAME("cortex-m4");
    mc->default_ram_size = 256 * 1024;
}

static void mk64f12_machine_init(MachineClass *mc)
{
    mc->desc = "NXP Kinetis MK64FN1M0VLL12 MCU (Cortex-M4F 120MHz, 1MB Flash)";
    mc->init = frdm_k64f_init;
    mc->default_cpu_type = ARM_CPU_TYPE_NAME("cortex-m4");
    mc->default_ram_size = 256 * 1024;
}

static void mk65_machine_init(MachineClass *mc)
{
    mc->desc = "NXP Kinetis MK65FN2M0VMD18 MCU (Cortex-M4F 180MHz, 2MB Flash)";
    mc->init = mk65_init;
    mc->default_cpu_type = ARM_CPU_TYPE_NAME("cortex-m4");
    mc->default_ram_size = 320 * 1024;
}

static void mk66fn2m0_machine_init(MachineClass *mc)
{
    mc->desc = "NXP Kinetis MK66FN2M0VMD18 MCU (Cortex-M4F 180MHz, 2MB Flash)";
    mc->init = mk66fn2m0_init;
    mc->default_cpu_type = ARM_CPU_TYPE_NAME("cortex-m4");
    mc->default_ram_size = 320 * 1024;
}

DEFINE_MACHINE_ARM("frdm-k64f", frdm_k64f_machine_init)
DEFINE_MACHINE_ARM("mk64f12", mk64f12_machine_init)
DEFINE_MACHINE_ARM("mk65", mk65_machine_init)
DEFINE_MACHINE_ARM("mk66fn2m0", mk66fn2m0_machine_init)
