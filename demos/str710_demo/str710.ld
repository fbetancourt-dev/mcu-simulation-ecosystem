/*
 * Linker script for STMicroelectronics STR710RZ (ARM7TDMI / ARMv4T)
 *
 * Memory Configuration:
 *   - FLASH: 256 KB @ 0x00000000 (Boot Alias) / 0x40000000 (Physical Flash)
 *   - SRAM:   64 KB @ 0x20000000
 *
 * Copyright (c) 2026 Francisco Betancourt
 */

ENTRY(_start)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x00000000, LENGTH = 256K
    SRAM  (rwx) : ORIGIN = 0x20000000, LENGTH = 64K
}

SECTIONS
{
    /* ARM7TDMI Exception Vector Table at 0x00000000 */
    .vectors :
    {
        KEEP(*(.vectors))
        . = ALIGN(4);
    } > FLASH

    /* Program code, constants and read-only data */
    .text :
    {
        *(.text)
        *(.text*)
        *(.rodata)
        *(.rodata*)
        *(.glue_7)
        *(.glue_7t)
        . = ALIGN(4);
        _etext = .;
    } > FLASH

    /* Initialized data placed in FLASH, copied to SRAM at boot */
    _sidata = LOADADDR(.data);

    .data :
    {
        . = ALIGN(4);
        _sdata = .;
        *(.data)
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > SRAM AT> FLASH

    /* Uninitialized BSS section */
    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        _sbss = .;
        *(.bss)
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > SRAM

    /* Banked Stacks for ARM Modes in high SRAM */
    .stack (NOLOAD) :
    {
        . = ALIGN(8);
        . += 0x1000; /* 4KB System / User Stack */
        _stack_sys_top = .;
        . += 0x1000; /* 4KB Supervisor (SVC) Stack */
        _stack_svc_top = .;
        . += 0x800;  /* 2KB IRQ Stack */
        _stack_irq_top = .;
        . += 0x400;  /* 1KB FIQ Stack */
        _stack_fiq_top = .;
        . += 0x400;  /* 1KB Abort Stack */
        _stack_abt_top = .;
        . += 0x400;  /* 1KB Undefined Stack */
        _stack_und_top = .;
        _stack_top = .;
    } > SRAM
}
