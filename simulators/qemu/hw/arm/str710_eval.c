/*
 * STMicroelectronics STR710-EVAL / STR710RZ Board Model for QEMU
 *
 * Copyright (c) 2026 Francisco Betancourt
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "hw/core/boards.h"
#include "hw/arm/boot.h"
#include "hw/arm/str71x_soc.h"
#include "hw/arm/machines-qom.h"
#include "hw/core/qdev-properties-system.h"
#include "chardev/char-serial.h"
#include "system/system.h"

static struct arm_boot_info str710_boot_info = {
    .loader_start = STR71X_FLASH_BOOT_BASE,
    .ram_size     = STR71X_SRAM_SIZE,
};

static void str710_eval_common_init(MachineState *machine, bool has_internal_flash)
{
    DeviceState *dev;
    STR71xSoCState *soc;

    dev = qdev_new(TYPE_STR71X_SOC);
    soc = STR71X_SOC(dev);
    qdev_prop_set_bit(dev, "has-internal-flash", has_internal_flash);

    /* Connect serial consoles to UART0..3 */
    if (serial_hd(0)) {
        qdev_prop_set_chr(dev, "chardev-uart0", serial_hd(0));
    }
    if (serial_hd(1)) {
        qdev_prop_set_chr(dev, "chardev-uart1", serial_hd(1));
    }
    if (serial_hd(2)) {
        qdev_prop_set_chr(dev, "chardev-uart2", serial_hd(2));
    }
    if (serial_hd(3)) {
        qdev_prop_set_chr(dev, "chardev-uart3", serial_hd(3));
    }

    sysbus_realize_and_unref(SYS_BUS_DEVICE(dev), &error_fatal);

    /* Load kernel / firmware ELF */
    arm_load_kernel(ARM_CPU(&soc->cpu), machine, &str710_boot_info);
}

static void str710_eval_init(MachineState *machine)
{
    str710_eval_common_init(machine, true);
}

static void str710rz_eval_init(MachineState *machine)
{
    str710_eval_common_init(machine, false);
}

static void str710_eval_machine_init(MachineClass *mc)
{
    mc->desc = "STMicroelectronics STR710FZ2 / STR710-EVAL (ARM7TDMI, 256+16KB Flash, 64KB SRAM)";
    mc->init = str710_eval_init;
    mc->default_cpu_type = ARM_CPU_TYPE_NAME("arm7tdmi");
    mc->default_ram_size = STR71X_SRAM_SIZE;
}

static void str710rz_eval_machine_init(MachineClass *mc)
{
    mc->desc = "STMicroelectronics STR710RZ ROMless (ARM7TDMI, 0KB Internal Flash, 64KB SRAM, EMI Boot)";
    mc->init = str710rz_eval_init;
    mc->default_cpu_type = ARM_CPU_TYPE_NAME("arm7tdmi");
    mc->default_ram_size = STR71X_SRAM_SIZE;
}

DEFINE_MACHINE_ARM("str710-eval", str710_eval_machine_init)
DEFINE_MACHINE_ARM("str710rz-eval", str710rz_eval_machine_init)

