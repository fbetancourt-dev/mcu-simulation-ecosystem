/*
 * Microchip SAM E70 Xplained Ultra Board Model
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "hw/core/boards.h"
#include "hw/arm/boot.h"
#include "hw/arm/atsame70_soc.h"
#include "hw/core/qdev-clock.h"
#include "hw/arm/machines-qom.h"
#include "hw/core/qdev-properties-system.h"
#include "chardev/char-serial.h"
#include "system/system.h"
#include "system/blockdev.h"

/* Main 300 MHz CPU Clock */
#define ATSAME70_CPU_FREQ 300000000ULL

static void sam_e70_xplained_init(MachineState *machine)
{
    DeviceState *dev;
    Clock *sysclk;
    ATSAME70SoCState *soc;

    sysclk = clock_new(OBJECT(machine), "SYSCLK");
    clock_set_hz(sysclk, ATSAME70_CPU_FREQ);

    dev = qdev_new(TYPE_ATSAME70_SOC);
    soc = ATSAME70_SOC(dev);
    qdev_connect_clock_in(dev, "sysclk", sysclk);

    /* Connect serial_hd(0) to UART0 and serial_hd(1) to USART1 (or vice versa) */
    if (serial_hd(0)) {
        qdev_prop_set_chr(DEVICE(&soc->uart0), "chardev", serial_hd(0));
    }
    if (serial_hd(1)) {
        qdev_prop_set_chr(DEVICE(&soc->usart1), "chardev", serial_hd(1));
    }

    /* Connect SD Card BlockBackend if provided via -drive if=sd,... */
    DriveInfo *dinfo = drive_get(IF_SD, 0, 0);
    if (dinfo) {
        qdev_prop_set_drive(DEVICE(&soc->hsmci), "drive", blk_by_legacy_dinfo(dinfo));
    }

    sysbus_realize_and_unref(SYS_BUS_DEVICE(dev), &error_fatal);

    /* Load firmware kernel */
    armv7m_load_kernel(soc->armv7m.cpu, machine->kernel_filename,
                       ATSAME70_FLASH_BASE, ATSAME70_FLASH_SIZE);
}

static void sam_e70_xplained_machine_init(MachineClass *mc)
{
    mc->desc = "Microchip SAM E70 Xplained Ultra (Cortex-M7 ATSAME70Q21B)";
    mc->init = sam_e70_xplained_init;
    mc->default_cpu_type = ARM_CPU_TYPE_NAME("cortex-m7");
    mc->default_ram_size = ATSAME70_SRAM_SIZE;
}

static void atsame70q21b_machine_init(MachineClass *mc)
{
    sam_e70_xplained_machine_init(mc);
}

DEFINE_MACHINE_ARM("sam-e70-xplained", sam_e70_xplained_machine_init)
DEFINE_MACHINE_ARM("atsame70q21b", atsame70q21b_machine_init)
