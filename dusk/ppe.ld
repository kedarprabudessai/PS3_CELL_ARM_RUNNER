ENTRY(_start)
PHDRS { code PT_LOAD FLAGS(5); asset PT_LOAD FLAGS(6); }
SECTIONS { . = 0x1000; .text : { *(.text) } :code . = 0x10000; .data : { *(.data) } :asset }
