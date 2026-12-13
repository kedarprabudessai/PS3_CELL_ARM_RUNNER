.text
.global _start
_start:
 # Check the optional module lifecycle. No decoder functions are invoked.
 li 3,24
 bl module_load
 cmpdi 3,0
 bne fail
 li 3,24
 bl module_query
 cmpdi 3,0
 bne fail
 # Create a joinable thread, with the C worker's argument in r5.
 lis 31,2
 addi 3,31,16
 addi 4,31,8
 addi 5,31,48
 li 6,1000
 lis 7,1
 li 8,1
 li 9,0
 bl create
 cmpdi 3,0
 bne fail
 ld 3,16(31)
 addi 4,31,24
 li 11,44
 sc
 cmpdi 3,0
 bne fail
 li 3,24
 bl module_unload
 cmpdi 3,0
 bne fail
 li 3,24
 bl module_query
 cmpdi 3,0
 beq fail
 li 3,0
 addi 4,31,24
 li 5,8
 addi 6,31,32
 li 11,403
 sc
 li 3,0
 bl finish
fail:
 .long 0xffffffff
child:
 mr 14,3
 li 11,43
 sc
 mr 3,14
 bl worker
 rlwinm 3,3,0,0,31
 bl finish
 b fail
# Function pointers are 32-bit code/TOC descriptors resolved by the loader.
.global sys_strlen
sys_strlen:
 lis 12,slots@ha
 lwz 12,slots@l(12)
 b dispatch
create:
 lis 12,slots@ha
 lwz 12,slots+4@l(12)
 b dispatch
module_load:
 lis 12,mod_slots@ha
 lwz 12,mod_slots@l(12)
 b dispatch
module_query:
 lis 12,mod_slots@ha
 lwz 12,mod_slots+4@l(12)
 b dispatch
module_unload:
 lis 12,mod_slots@ha
 lwz 12,mod_slots+8@l(12)
 b dispatch
finish:
 lis 12,slots@ha
 lwz 12,slots+8@l(12)
dispatch:
 lwz 0,0(12)
 lwz 2,4(12)
 mtctr 0
 bctr
.data
.global descriptor
descriptor: .long _start,0x20000,child,0x20000
.space 32
.asciz "Relay on ARM64"
.space 48
.balign 4
module: .asciz "sysPrxForUser"
.balign 4
nids: .long 0x2d36462b,0x24a1ea07,0xaff080a4
slots: .long 0,0,0
mod_name: .asciz "cellSysmodule"
.balign 4
mod_nids: .long 0x32267a31,0x5a59e258,0x112a5ee9
mod_slots: .long 0,0,0
imports:
.byte 44,0
.short 1,1,3,0,0
.long 0,module,nids,slots,0,0,0,0
.byte 44,0
.short 1,9,3,0,0
.long 0,mod_name,mod_nids,mod_slots,0,0,0,0
imports_end:
.section .params,"a"
.long 40,0x1b434cec,1,0,0,0,imports,imports_end,0,0
