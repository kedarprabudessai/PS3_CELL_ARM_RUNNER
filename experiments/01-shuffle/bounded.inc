ldr q0,[x3,#80]
ldr q1,[x3,#144]
ldr q2,[x3,#2032]
tbl v7.16b,{v0.16b,v1.16b},v2.16b
str q7,[x3,#80]
