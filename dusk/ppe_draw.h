// Instruction helpers for guest drawing code. Host IEEE arithmetic, no FPSCR.
static double fp_value(uint64_t bits){
    union { double f; uint64_t u; } v={.u=bits};return v.f;
}
static uint64_t fp_bits(double x){
    union { double f; uint64_t u; } v={.f=x};return v.u;
}
static int single_move(uint8_t *p,uint64_t *reg,int load){
    if(!p)return 0;
    union {float f;uint32_t u;} v;
    if(load){v.u=be32(p);*reg=fp_bits(v.f);}
    else {
        v.f=(float)fp_value(*reg);
        for(unsigned j=0;j<4;j++)p[j]=v.u>>(24-8*j);
    }
    return 1;
}
