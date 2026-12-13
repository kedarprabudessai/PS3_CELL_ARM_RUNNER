.text
# Skipping this prefix is essential. The first word is not the entry point.
li 5,0
blr
.global _start
_start:
 lis 5,3
 lwz 6,0(5)
 lwz 7,4(5)
 add 6,6,7
 addi 6,6,9
 stw 6,4(5)
 blr
.data
.long 33
.bss
.space 12
