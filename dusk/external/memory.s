.text
.global _start
_start:
 lis 15,1
 mr 3,15
 li 11,352
 sc
 lwz 16,4(15)
 lis 3,1
 li 4,512
 addi 5,15,8
 li 11,348
 sc
 lwz 17,8(15)
 li 18,42
 stw 18,0(17)
 lis 3,16
 li 4,1024
 addi 5,15,12
 li 11,348
 sc
 lwz 19,12(15)
 lis 20,16
 subf 21,20,19
 cmpdi 21,0
 bne fail
 mr 3,15
 li 11,352
 sc
 lwz 22,4(15)
 subf 23,22,16
 lis 24,17
 subf 25,24,23
 cmpdi 25,0
 bne fail
 mr 3,17
 li 11,349
 sc
 mr 3,19
 li 11,349
 sc
 mr 3,15
 li 11,352
 sc
 lwz 22,4(15)
 subf 23,22,16
 cmpdi 23,0
 bne fail
 blr
fail:
 .long 0xffffffff
.data
.space 16
