/*
 * Linker script for NXP Kinetis MK64FN1M0VLL12 (FRDM-K64F)
 * Flash: 1024 KB @ 0x00000000
 * SRAM_L:  64 KB @ 0x1FFF0000
 * SRAM_U: 192 KB @ 0x20000000 (Top of RAM: 0x20030000)
 */

MEMORY
{
    FLASH (rx)    : ORIGIN = 0x00000000, LENGTH = 1024K
    SRAM_L (rwx)  : ORIGIN = 0x1FFF0000, LENGTH = 64K
    SRAM_U (rwx)  : ORIGIN = 0x20000000, LENGTH = 192K
}

ENTRY(Reset_Handler)

SECTIONS
{
    /* Interrupt vector table at 0x00000000 */
    .vectors :
    {
        . = ALIGN(4);
        KEEP(*(.vectors))
        . = ALIGN(4);
    } > FLASH

    /* Flash Configuration Field (FCF) strictly located at 0x00000400 */
    .flash_config 0x00000400 :
    {
        . = ALIGN(4);
        KEEP(*(.FlashConfig))
        . = ALIGN(4);
    } > FLASH

    /* Program code and read-only data */
    .text :
    {
        . = ALIGN(4);
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
        _etext = .;
    } > FLASH

    /* Initialized data in SRAM_U, loaded from FLASH */
    .data : AT(_etext)
    {
        . = ALIGN(4);
        _sdata = .;
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > SRAM_U

    /* Uninitialized data in SRAM_U */
    .bss :
    {
        . = ALIGN(4);
        _sbss = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > SRAM_U

    /* Stack located at the top of SRAM_U */
    _estack = ORIGIN(SRAM_U) + LENGTH(SRAM_U);
}
