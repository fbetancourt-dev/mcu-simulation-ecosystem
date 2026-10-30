/* Linker script for QEMU RX Simulator (gdbsim-r5f562n8: 512KB Flash, 96KB RAM) */

OUTPUT_ARCH(rx)
ENTRY(_start)

MEMORY {
    RAM (w)   : ORIGIN = 0x00000004, LENGTH = 0x00017FFC /* 96 KB RAM */
    ROM (rx)  : ORIGIN = 0xFFF80000, LENGTH = 0x0007FFD0 /* 512 KB Flash minus vectors */
}

SECTIONS
{
  .text : {
    PROVIDE (_start = .);
    *(.text P .stub .text.* .gnu.linkonce.t.*)
    KEEP (*(.text.*personality*))
    *(.gnu.warning)
    *(.interp .hash .dynsym .dynstr .gnu.version*)
    PROVIDE (__etext = .);
    PROVIDE (_etext = .);
    PROVIDE (etext = .);
    . = ALIGN(4);
    KEEP (*(.init))
    KEEP (*(.fini))
  } > ROM

  .rodata : {
    . = ALIGN(4);
    *(.plt)
    *(.rodata C C_2 C_1 W W_2 W_1 .rodata.* .gnu.linkonce.r.*)
    *(.rodata1)
    *(.eh_frame_hdr)
    KEEP (*(.eh_frame))
    KEEP (*(.gcc_except_table)) *(.gcc_except_table.*)
    . = ALIGN(4);
    PROVIDE (__romdatastart = .);
  } > ROM

  .data : AT (__romdatastart) {
    . = ALIGN(4);
    PROVIDE (__datastart = .);
    PROVIDE (__preinit_array_start = .);
    KEEP (*(.preinit_array))
    PROVIDE (__preinit_array_end = .);
    PROVIDE (__init_array_start = .);
    KEEP (*(SORT(.init_array.*)))
    KEEP (*(.init_array))
    PROVIDE (__init_array_end = .);
    PROVIDE (__fini_array_start = .);
    KEEP (*(.fini_array))
    KEEP (*(SORT(.fini_array.*)))
    PROVIDE (__fini_array_end = .);
    LONG(0);

    *(.data D D_2 D_1 .data.* .gnu.linkonce.d.*)
    . = ALIGN(4);
    PROVIDE (__romdataend = .);
    PROVIDE (_edata = .);
    PROVIDE (edata = .);
  } > RAM

  PROVIDE (__romdatacopysize = __romdataend - __datastart);

  .bss : {
    . = ALIGN(4);
    PROVIDE (__bssstart = .);
    *(.bss B B_2 B_1 .bss.* .gnu.linkonce.b.*)
    *(COMMON)
    . = ALIGN(4);
    PROVIDE (__bssend = .);
    PROVIDE (_end = .);
    PROVIDE (end = .);
  } > RAM

  PROVIDE (__bsssize = (__bssend - __bssstart) >> 2);

  PROVIDE (__stack = 0x00018000); /* Top of 96KB RAM */

  PROVIDE (__rx_priviledged_exception_handler = 0x00000000);
  PROVIDE (__rx_access_exception_handler = 0x00000000);
  PROVIDE (__rx_undefined_exception_handler = 0x00000000);
  PROVIDE (__rx_floating_exception_handler = 0x00000000);
  PROVIDE (__rx_nonmaskable_exception_handler = 0x00000000);

  .vectors 0xFFFFFFD0 : {
    PROVIDE (__vectors = .);
    LONG (__rx_priviledged_exception_handler);
    LONG (__rx_access_exception_handler);
    LONG (0);
    LONG (__rx_undefined_exception_handler);
    LONG (0);
    LONG (__rx_floating_exception_handler);
    LONG (0);
    LONG (0);
    LONG (0);
    LONG (0);
    LONG (__rx_nonmaskable_exception_handler);
    LONG (_start); /* 0xFFFFFFFC Reset Vector */
  }

  /DISCARD/ : {
    *(.note.GNU-stack)
  }
}
