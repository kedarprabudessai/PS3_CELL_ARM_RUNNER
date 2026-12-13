ENTRY(_start)
PHDRS { code PT_LOAD FLAGS(5); }
SECTIONS { . = 0x200; .text : { *(.text) } :code }
