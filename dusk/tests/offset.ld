ENTRY(_start)
PHDRS { code PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
  . = 0x14000; .text : { *(.text) } :code
  . = 0x30000; .data : { *(.data) } :data
  .bss : { *(.bss) } :data
}
