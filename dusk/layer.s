.text
.global _start
_start:
 rdch $2,$ch29
 il $3,4096
 il $4,0
 il $5,16384
 il $6,3
 il $7,8
 il $8,2
 il $9,64
 wrch $ch16,$3
 wrch $ch17,$4
 wrch $ch18,$4
 wrch $ch19,$5
 wrch $ch20,$6
 wrch $ch21,$9
 wrch $ch22,$7
 wrch $ch23,$8
 rdch $10,$ch24
 ceq $11,$10,$7
 brz $11,bad
 il $12,504
 lqd $20,0($3)
 ai $3,$3,16
 il $14,91
outer:
 lqd $21,0($3)
 fa $22,$21,$20
 stqd $22,0($3)
 or $15,$2,$2
inner:
 a $22,$22,$14
 roti $22,$22,7
 xor $22,$22,$21
 ai $15,$15,-1
 brnz $15,inner
 ai $3,$3,32
 ai $12,$12,-1
 brnz $12,outer
 stqd $22,0($3)
 il $3,4096
 il $9,32
 wrch $ch16,$3
 wrch $ch17,$4
 wrch $ch18,$5
 wrch $ch19,$5
 wrch $ch20,$6
 wrch $ch21,$9
 wrch $ch23,$8
 rdch $10,$ch24
 wrch $ch28,$10
 stop 0x2000
bad:
 stop 1
