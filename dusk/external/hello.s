# Direct-entry program. Only LV2-style syscall IDs, no Dusk services.
.text
.global _start
_start:
 mflr 30
 bl query
 mtlr 30
 li 3,0
 lis 4,1
 li 5,9
 addi 6,4,16
 li 11,403
 sc
 cmpdi 3,0
 bne bad
 lwz 7,0(6)
 cmpldi 7,9
 bne bad
 blr
query:
 li 11,1
 sc
 cmpdi 3,0
 beq bad
 li 11,147
 sc
 lis 8,0x04c4
 ori 8,8,0xb400
 subf 9,8,3
 cmpdi 9,0
 bne bad
 li 10,-3
 mulli 10,10,7
 subfic 10,10,1
 cmpdi 10,22
 bne bad
 blr
bad:
 .long 0xffffffff
.data
.ascii "ARM PASS\n"
.space 12
