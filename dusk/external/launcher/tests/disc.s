.text
.global _start
_start:
 li 8,-1
 li 9,1
 addc 8,8,9
 adde 9,8,8
 cmpdi 9,1
 bne bad
 subfc 8,9,8
 cmpdi 8,-1
 bne bad
 lis 20,1
 mr 3,20
 li 4,0
 addi 5,20,64
 li 11,801
 sc
 cmpdi 3,0
 bne bad
 lwz 21,64(20)
 mr 3,21
 li 4,4
 li 5,0
 addi 6,20,72
 li 11,818
 sc
 cmpdi 3,0
 bne bad
 mr 3,21
 addi 4,20,88
 li 5,20
 addi 6,20,80
 li 11,802
 sc
 ld 5,80(20)
 cmpdi 5,10
 bne bad
 li 3,0
 addi 4,20,88
 addi 6,20,112
 li 11,403
 sc
 mr 3,21
 li 11,804
 sc
 blr
bad:
 .long 0xffffffff
.data
.asciz "/dev_bdvd/PS3_GAME/USRDIR/DATA.TXT"
.space 128
