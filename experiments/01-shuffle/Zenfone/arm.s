.text
.global _start
.type _start,%function
_start:
    sub sp,sp,#2048
    mov x3,sp
    adr x0, data
    mov x1, #4096
    movi v4.16b, #159
    adr x2, constants
    ldr q5, [x2]
loop:
    ldp q0,q1,[x0]
    ldp q2,q3,[x0,#32]
    str q0,[x3,#80]
    str q1,[x3,#144]
    str q2,[x3,#2032]
    .include "general.inc"
    ldr q7,[x3,#2032]
    eor v11.16b,v7.16b,v3.16b
    ldp q2,q3,[x0,#64]
    str q2,[x3,#2032]
    .include "bounded.inc"
    ldr q10,[x3,#80]
    eor v10.16b,v10.16b,v3.16b
    orr v7.16b,v11.16b,v10.16b
    umaxv b7,v7.16b
    umov w2,v7.b[0]
    cbnz w2,failed
    add x0,x0,#96
    subs x1,x1,#1
    b.ne loop
    .include "timing.s"
    mov x0,#0
    b done
failed:
    mov x0,#1
done:
    mov x8,#93
    svc #0
.size _start,.-_start
.balign 16
constants: .byte 0,0,0,0,0,0,255,128,0,0,0,0,0,0,0,0
data: .incbin "vectors.bin"
