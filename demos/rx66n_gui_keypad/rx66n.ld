/* Linker script for Renesas RX66N (2MB Flash, 512KB RAM) */

OUTPUT_ARCH(rx)
ENTRY(_start)

MEMORY {
    RAM (w)   : ORIGIN = 0x00000004, LENGTH = 0x0007FFFC /* 512 KB RAM */
    ROM (rx)  : ORIGIN = 0xFFE00000, LENGTH = 0x001FFFFC /* 2 MB Flash */
}

SECTIONS
{
  .text :
  {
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
    PROVIDE(__romdatastart = .);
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

    KEEP (*crtbegin*.o(.ctors))
    KEEP (*(EXCLUDE_FILE (*crtend*.o ) .ctors))
    KEEP (*(SORT(.ctors.*)))
    KEEP (*(.ctors))

    KEEP (*crtbegin*.o(.dtors))
    KEEP (*(EXCLUDE_FILE (*crtend*.o ) .dtors))
    KEEP (*(SORT(.dtors.*)))
    KEEP (*(.dtors))

    *(.data D D_2 D_1 .data.* .gnu.linkonce.d.*)
    KEEP (*(.gnu.linkonce.d.*personality*))
    *(.data1)
    *(.got.plt) *(.got)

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

  .stack (NOLOAD) : {
    . = ALIGN(4);
    PROVIDE (__stack_size = 0x2000); /* 8 KB default stack */
    PROVIDE (__stack = 0x00080000);  /* Top of 512KB RAM */
  } > RAM

  /* Fixed exception and reset vectors for RX600/RX66N */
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
    LONG (_start);
  }

  /DISCARD/ : {
    *(.note.GNU-stack)
  }
}
