    // Only reached after both correctness checks pass.
    mov x19,sp
    bl stamp
    mov x10,#0x1000000
    adr x11,data
    ldp q0,q1,[x11]
    ldr q2,[x11,#64]
1:  tbl v0.16b,{v0.16b,v1.16b},v2.16b
    subs x10,x10,#1
    b.ne 1b
    bl stamp
    mov x10,#0x1000000
    ldp q0,q1,[x11]
2:  and v6.16b,v2.16b,v4.16b
    tbl v7.16b,{v0.16b,v1.16b},v6.16b
    ushr v8.16b,v2.16b,#5
    tbl v9.16b,{v5.16b},v8.16b
    orr v0.16b,v7.16b,v9.16b
    subs x10,x10,#1
    b.ne 2b
    bl stamp
    mov x0,#1
    mov x1,sp
    mov x2,#48
    mov x8,#64
    svc #0
    b finish
stamp:
    mov x0,#1
    mov x1,x19
    mov x8,#113
    svc #0
    cbnz x0,failed
    add x19,x19,#16
    ret
finish:
