.text
.global _start
_start:
 lis 5,3
 ld 6,0(5)
 ld 7,8(5)
 and 8,6,7
 or 9,6,7
 xor 10,6,7
 nor 11,6,7
 subf 12,6,7
 xori 13,6,0x8001
 xoris 14,7,0xbeef
 oris 15,6,0x4021
 std 8,16(5)
 std 9,24(5)
 std 10,32(5)
 std 11,40(5)
 std 12,48(5)
 std 13,56(5)
 std 14,64(5)
 std 15,72(5)
 lis 16,8
 std 6,-8(16)
 lbz 17,-1(16)
 lhz 18,-2(16)
 lwz 19,-4(16)
 stb 17,80(5)
 sth 18,82(5)
 stw 19,84(5)
 cmpdi 17,0
 beq zero
 li 20,1
 bne done
zero:
 li 20,-1
done:
 std 20,88(5)
 blr
.data
.space 96
