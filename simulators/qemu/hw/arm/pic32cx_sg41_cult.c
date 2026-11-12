/*
 * Microchip PIC32CX-SG41 Curiosity Ultra Board Model
 *
 * Target: PIC32CX1025SG41128T-I/Z2X (DS60001715)
 *
 * Copyright (c) 2026 Francisco Betancourt / Antigravity
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "hw/core/boards.h"
#include "hw/arm/boot.h"
#include "hw/arm/pic32cx_sg_soc.h"
#include "hw/core/qdev-clock.h"
#include "hw/arm/machines-qom.h"
#include "hw/core/qdev-properties-system.h"
#include "chardev/char-serial.h"
#include "system/system.h"

#define PIC32CX_CPU_FREQ 120000000ULL

static void pic32cx_sg41_cult_init(MachineState *machine)
{
    DeviceState *dev;
    Clock *sysclk;
    PIC32CXSGState *soc;

    sysclk = clock_new(OBJECT(machine), "SYSCLK");
    clock_set_hz(sysclk, PIC32CX_CPU_FREQ);

    dev = qdev_new(TYPE_PIC32CX_SG_SOC);
    soc = PIC32CX_SG_SOC(dev);
    qdev_connect_clock_in(dev, "sysclk", sysclk);

    if (serial_hd(0)) {
        qdev_prop_set_chr(DEVICE(&soc->sercom3), "chardev", serial_hd(0));
    }

    sysbus_realize_and_unref(SYS_BUS_DEVICE(dev), &error_fatal);

    armv7m_load_kernel(soc->armv7m.cpu, machine->kernel_filename,
                       PIC32CX_FLASH_BASE, PIC32CX_FLASH_SIZE);
}

static void pic32cx_sg41_cult_machine_init(MachineClass *mc)
{
    mc->desc = "Microchip PIC32CX-SG41 Curiosity Ultra (PIC32CX1025SG41128)";
    mc->init = pic32cx_sg41_cult_init;
    mc->default_cpu_type = ARM_CPU_TYPE_NAME("cortex-m4");
    mc->default_ram_size = PIC32CX_SRAM_SIZE;
}

static void pic32cx1025sg_machine_init(MachineClass *mc)
{
    pic32cx_sg41_cult_machine_init(mc);
}

DEFINE_MACHINE_ARM("pic32cx-sg41-cult", pic32cx_sg41_cult_machine_init)
DEFINE_MACHINE_ARM("pic32cx1025sg", pic32cx1025sg_machine_init)
