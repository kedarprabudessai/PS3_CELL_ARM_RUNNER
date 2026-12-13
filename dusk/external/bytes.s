.text
.global _start
_start:
 il $1,4096
 lqd $2,0($1)
 lqd $3,16($1)
 absdb $4,$2,$3
 avgb $5,$2,$3
 stqd $4,32($1)
 stqd $5,48($1)
 stop 0x2000
