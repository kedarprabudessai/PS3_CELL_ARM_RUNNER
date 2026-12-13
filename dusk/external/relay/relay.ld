ENTRY(descriptor)
PHDRS {
 code PT_LOAD FLAGS(5);
 data PT_LOAD FLAGS(6);
 prx 0x60000002 FLAGS(4);
}
SECTIONS {
 . = 0x10000; .text : { *(.text*) } :code
 . = 0x20000; .data : { *(.data*) *(.rodata*) } :data
 .params : { *(.params) } :data :prx
}
