.text
.globl _start
_start:
 # r3 is the byte offset into the motion table
 lis 5,1
 lis 6,2
 ori 6,6,0x8000
 add 6,6,3
 li 7,6
 mtctr 7
motion:
 lwz 8,0(6)
 stw 8,0(5)
 lwz 9,4(6)
 stw 9,4(5)
 addi 5,5,16384
 addi 6,6,8
 bdnz motion
 li 11,1
 sc
 lis 5,3
 lis 6,5
 lis 8,4
 ori 8,8,0x1d90
 stw 8,0(6)
 li 8,-1
 stw 8,4(6)
 lis 8,4
 ori 8,8,0x1d94
 stw 8,8(6)
 li 8,240
 stw 8,12(6)
 lis 8,4
 ori 8,8,0x1808
 stw 8,16(6)
 li 8,5
 stw 8,20(6)
 addi 6,6,24
 lis 12,16
 ori 12,12,0x1c30
 lis 13,16
 ori 13,13,0x1c00
 li 10,6
layer:
 addi 5,5,16
 li 7,504
 mtctr 7
vertex:
 stw 12,0(6)
 lwz 14,16(5)
 stw 14,4(6)
 lwz 14,20(5)
 stw 14,8(6)
 lwz 15,24(5)
 stw 15,12(6)
 lwz 15,28(5)
 stw 15,16(6)
 stw 13,20(6)
 ld 14,0(5)
 std 14,24(6)
 ld 15,8(5)
 std 15,32(6)
 addi 6,6,40
 addi 5,5,32
 bdnz vertex
 addi 5,5,240
 addi 10,10,-1
 cmpdi 10,0
 bne layer
 lis 8,4
 ori 8,8,0x1808
 stw 8,0(6)
 li 8,0
 stw 8,4(6)
 li 11,2
 sc
 blr
.data
.incbin "world.bin"
