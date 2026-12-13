.text
before:
 lqd $10,-16($1)
 lqd $11,0($2)
 nand $12,$10,$11
 nor $13,$10,$11
 eqv $14,$10,$11
 orc $15,$10,$11
 cgt $16,$10,$11
 sfi $17,$10,-512
 stqd $12,16($2)
 stqd $13,32($2)
 stqd $14,48($2)
 stqd $15,64($2)
 stqd $16,80($2)
 stqd $17,96($2)
 brz $16,low
 roti $18,$10,31
 br store
low:
 roti $18,$11,0
store:
 stqd $18,112($2)
 stqd $18,0($1)
 stop 0x2000
.global _start
_start:
 il $1,0
 il $2,4096
 br before
