OUTPUT_FORMAT(elf64-x86-64)
ENTRY(start32)
PHDRS { boot PT_LOAD; text PT_LOAD FLAGS(5); ro PT_LOAD FLAGS(4); data PT_LOAD FLAGS(6); }
SECTIONS {
  . = 1M; .boot : { KEEP(*(.mb2)) *(.boot) } :boot
  . = ALIGN(4096); . += 0xffffffff80000000;
  _text = .;
  .text : AT(ADDR(.text) - 0xffffffff80000000) { *(.text .text.*) } :text
  . = ALIGN(4096); _etext = .;
  .rodata : AT(ADDR(.rodata) - 0xffffffff80000000) { *(.rodata .rodata.*) . = ALIGN(8); smap_at = .; KEEP(*(.smap)) smap_end = .; } :ro
  . = ALIGN(4096); _erodata = .;
  .data : AT(ADDR(.data) - 0xffffffff80000000) { *(.data .data.*) } :data
  .bss : AT(ADDR(.bss) - 0xffffffff80000000) { *(.bss .bss.*) *(COMMON) } :data
  _end = .;
  /DISCARD/ : { *(.note*) *(.comment) *(.eh_frame) }
}
