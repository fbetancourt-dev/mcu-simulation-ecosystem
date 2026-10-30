/*
 * Renesas Target Board for RX66N (RTK5RX66N0C00000BJ) Machine Model
 *
 * Copyright (c) 2026 Francisco Betancourt & Sam
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/units.h"
#include "qapi/error.h"
#include "qemu/error-report.h"
#include "hw/core/boards.h"
#include "hw/core/loader.h"
#include "hw/rx/rx66n.h"
#include "elf.h"
#include "qom/object.h"

struct TargetBoardRX66NState {
    MachineState parent_obj;
    RX66NState mcu;
};
typedef struct TargetBoardRX66NState TargetBoardRX66NState;

#define TYPE_TARGET_BOARD_RX66N_MACHINE MACHINE_TYPE_NAME("target-board-rx66n")
OBJECT_DECLARE_SIMPLE_TYPE(TargetBoardRX66NState, TARGET_BOARD_RX66N_MACHINE)

#define FLASH_BASE 0xffe00000
#define FLASH_SIZE (2 * MiB)

static void target_board_rx66n_init(MachineState *machine)
{
    TargetBoardRX66NState *s = TARGET_BOARD_RX66N_MACHINE(machine);
    MemoryRegion *sysmem = get_system_memory();
    const char *kernel_filename = machine->kernel_filename;
    const char *firmware = machine->firmware;

    /* Initialize RX66N MCU */
    object_initialize_child(OBJECT(machine), "mcu", &s->mcu, TYPE_R5F566ND_MCU);
    object_property_set_link(OBJECT(&s->mcu), "main-bus", OBJECT(sysmem), &error_abort);
    object_property_set_uint(OBJECT(&s->mcu), "xtal-frequency-hz", 12 * 1000 * 1000, &error_abort);

    /* Load firmware via -bios before CPU reset/realize */
    if (firmware) {
        if (rom_add_file_fixed(firmware, FLASH_BASE, 0) < 0) {
            error_report("Could not load firmware '%s'", firmware);
            exit(1);
        }
    }

    qdev_realize(DEVICE(&s->mcu), NULL, &error_abort);

    /* If -kernel ELF is specified, load symbols and set PC */
    if (kernel_filename) {
        uint64_t entry;
        ssize_t kernel_size;

        kernel_size = load_elf(kernel_filename, NULL, NULL, NULL, &entry,
                               NULL, NULL, NULL, ELFDATA2LSB, EM_RX, 0, 0);
        if (kernel_size > 0) {
            s->mcu.cpu.env.pc = entry;
        } else {
            /* Fallback to raw binary image */
            kernel_size = load_image_targphys(kernel_filename, FLASH_BASE, FLASH_SIZE, NULL);
            if (kernel_size < 0) {
                error_report("Could not load kernel/image '%s'", kernel_filename);
                exit(1);
            }
            s->mcu.cpu.env.pc = FLASH_BASE;
        }
    }
}

static void target_board_rx66n_class_init(ObjectClass *oc, const void *data)
{
    MachineClass *mc = MACHINE_CLASS(oc);

    mc->desc = "Renesas Target Board for RX66N (R5F566ND, 2MB Flash, 1MB RAM)";
    mc->init = target_board_rx66n_init;
    mc->default_cpu_type = TYPE_RX62N_CPU;
    mc->default_ram_size = 1 * MiB;
    mc->is_default = false;
}

static const TypeInfo target_board_rx66n_info = {
    .name = TYPE_TARGET_BOARD_RX66N_MACHINE,
    .parent = TYPE_MACHINE,
    .instance_size = sizeof(TargetBoardRX66NState),
    .class_init = target_board_rx66n_class_init,
};

static void target_board_rx66n_register_types(void)
{
    type_register_static(&target_board_rx66n_info);
}

type_init(target_board_rx66n_register_types)
