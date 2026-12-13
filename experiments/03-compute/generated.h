static volatile unsigned code[]={0x1800400b,0xf01c58c,0x48208600};
static inline V block(V r0,V r1,V r2){V r11,r12;
r11=r0+r1;
r12=(r11<<7)|(r11>>25);
r0=r12^r2;
return r0;}
