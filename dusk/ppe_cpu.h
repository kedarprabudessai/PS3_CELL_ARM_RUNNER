#ifndef PPE_CPU_H
#define PPE_CPU_H
#include "ppe_loader.h"
#include "ppe_draw.h"
#ifdef HOMEBREW_HIGH
#include "ppe_blit.h"
#endif

#if (defined(LIBRARY_APP) || defined(CELL_PPE_JIT)) && defined(__aarch64__)
#include "ppe_jit.h"
#ifdef LIBRARY_APP
static uint32_t jit_miss_w[8], jit_miss_c[8];
static void jit_miss_record(uint32_t w) {
    uint32_t key = (w >> 26) == 31 || (w >> 26) == 4 || (w >> 26) == 63 || (w >> 26) == 59 ? (w & 0xfc0007ffu) : (w & 0xfc000000u);
    for (int i = 0; i < 8; i++) {
        if (jit_miss_w[i] == key || !jit_miss_w[i]) { jit_miss_w[i] = key; jit_miss_c[i]++; break; }
    }
}
#endif
#endif
// Small, bounded interpreter for the direct-entry test ABI. BLR returns
// to the host. Data accesses use the flat guest RAM, including scratch space.
typedef struct {
    uint64_t regs[32],ip,lr,ctr;
    uint64_t fpr[32];
    uint8_t vr[32][16];
    unsigned carry,cr[8];
    uint64_t retired;
    int eq;
} PpeContext;
// A positive callback status of 2 suspends at the next instruction.
static uint8_t *ppe_data(const PpeImage *im,uint64_t at,unsigned n){
    if(at<=im->capacity&&n<=im->capacity-at)return im->memory+at;
    return im->extra?im->extra(at,n):0;
}
static int ppe_resume_slice(const PpeImage *im, uint64_t arg, void (*svc)(uint64_t),
                   int (*syscall_fn)(uint64_t *), uint64_t *fault,PpeContext *ctx, unsigned limit) {
    uint64_t g[32]={0}, ctr=0, ip=im->start;
    int eq=0;
    uint64_t lr=~(uint64_t)0;
    g[2]=im->toc;
    g[3]=arg;
    if(ctx){
        __builtin_memcpy(g,ctx->regs,sizeof g);
        ip=ctx->ip;lr=ctx->lr;ctr=ctx->ctr;eq=ctx->eq;
    }
    uint64_t local_fp[32]={0},*fp=ctx?ctx->fpr:local_fp;
    uint32_t local_ca=0;
    unsigned local_cr[8]={0},*ca=ctx?&ctx->carry:&local_ca,*cr=ctx?ctx->cr:local_cr;
    uint64_t low=0,high=0,reserve_addr=0;
    int reserve_valid=0;
    for (unsigned step=0;step<limit;step++) {
        if (fault) *fault=ip;
        if (ip<low || ip>=high || ip%4) {
            if (!ppe_can_fetch(im,ip)) return 0;
            for (unsigned i=0;i<im->count;i++) {
                const PpeSegment *s=im->segments+i;
                if (ip>=s->address && ip-s->address<s->file_size) {
                    low=s->address;high=low+s->file_size-3;break;
                }
            }
        }
        uint32_t w=be32(im->memory+ip);
#ifdef CELL_PPE_JIT
        if(ctx&&ip<=0xffffffffu){
            JitEnv env={
                g,fp,ctx->vr,cr,*ca,eq,lr,ctr,
                (uint32_t)reserve_valid,0,
                im->memory,im->capacity,jit_fast.vm_back,jit_fast.vm_occ,jit_fast.vram,
                im->extra,low,high,ip,(uint64_t)(limit-step),0,0,0,0,reserve_addr
            };
            int jrc=jit_exec(im->memory+ip,(uint32_t)ip,(high-ip+3)/4,&env);
            if(jrc){
                uint64_t done=(uint64_t)(limit-step)-env.remaining;
                ip=env.jit_pc;*ca=env.ca;eq=env.eq;lr=env.lr;ctr=env.ctr;
                reserve_valid=(int)env.reserve_valid;reserve_addr=env.reserve_addr;
                ctx->retired+=done;
                if(jrc==2){
                    __builtin_memcpy(ctx->regs,g,sizeof g);
                    ctx->ip=ip;ctx->lr=lr;ctx->ctr=ctr;ctx->eq=eq;
                    return 1;
                }
                if(done){
                    step+=(unsigned)done-1;
                    if(fault)*fault=ip>=4?ip-4:0;
                    continue;
                }
            }
#ifdef LIBRARY_APP
            if(!jit_can_translate(w))jit_miss_record(w);
#endif
        }
#endif
#ifdef HOMEBREW_HIGH
        if(w==0x7d2b1bd6&&ip>=low+8&&high-ip>=49){
            unsigned ops=blit_row(im,ip,g,cr,100000000u-step);
            if(ops){ip+=52;step+=ops-1;if(ctx)ctx->retired+=ops;continue;}
        }
        // Fold a bounded two-store fill loop only when all six operations match.
        if(w==0x94690004 && high-ip>=21 && g[9]>=0xc0000000UL &&
           g[10]>g[9] && g[10]<0xc4000000UL && !(g[9]&3) &&
           !((g[10]-g[9])&7) && g[10]-g[9]<=4194304 && im->extra &&
           be32(im->memory+ip+4)==0x7fa95040 && be32(im->memory+ip+8)==0x4d9e0020 &&
           be32(im->memory+ip+12)==w && be32(im->memory+ip+16)==0x7fa95040 &&
           be32(im->memory+ip+20)==0x409effec){
            unsigned count=(g[10]-g[9])/4;
            uint8_t *dst=im->extra(g[9]+4,count*4);
            if(dst&&step+count*3<=100000000u){
                uint32_t color=__builtin_bswap32((uint32_t)g[3]);
                for(unsigned j=0;j<count;j++)__builtin_memcpy(dst+4*j,&color,4);
                g[9]=g[10];cr[7]=2;ip+=24;
                step+=3*count-1;
                if(ctx)ctx->retired+=3*count;
                continue;
            }
        }
#endif
        unsigned op=w>>26, t=w>>21&31, a=w>>16&31, b=w>>11&31;
        int d=(int16_t)w;
        uint64_t base=a?g[a]:0;
        ip+=4;
        switch (op) {
        case 4:{
            if(!ctx)return 0;
            unsigned xo=w&2047;
            if((w&63)==43){ // vperm
                unsigned c=(w>>6)&31;
                uint8_t res[16];
                for(unsigned j=0;j<16;j++){
                    unsigned idx=ctx->vr[c][j]&31;
                    res[j]=idx<16?ctx->vr[a][idx]:ctx->vr[b][idx-16];
                }
                __builtin_memcpy(ctx->vr[t],res,16);
            }else if((w&63)==46||(w&63)==47){ // vmaddfp / vnmsubfp
                unsigned c=(w>>6)&31;
                for(unsigned j=0;j<4;j++){
                    uint32_t ba=be32(ctx->vr[a]+4*j),bb=be32(ctx->vr[b]+4*j),bc=be32(ctx->vr[c]+4*j),br;
                    float fa,fb,fc,fr;
                    __builtin_memcpy(&fa,&ba,4);__builtin_memcpy(&fb,&bb,4);__builtin_memcpy(&fc,&bc,4);
                    fr=(w&63)==46?(fa*fc+fb):(fb-fa*fc);__builtin_memcpy(&br,&fr,4);
                    ctx->vr[t][4*j]=br>>24;ctx->vr[t][4*j+1]=br>>16;ctx->vr[t][4*j+2]=br>>8;ctx->vr[t][4*j+3]=br;
                }
            }else if(xo==0x00a||xo==0x04a||xo==0x40a||xo==0x44a){ // vaddfp / vsubfp / vmaxfp / vminfp
                for(unsigned j=0;j<4;j++){
                    uint32_t ba=be32(ctx->vr[a]+4*j),bb=be32(ctx->vr[b]+4*j),br;
                    float fa,fb,fr;
                    __builtin_memcpy(&fa,&ba,4);__builtin_memcpy(&fb,&bb,4);
                    fr=xo==0x00a?(fa+fb):xo==0x04a?(fa-fb):xo==0x40a?(fa>fb?fa:fb):(fa<fb?fa:fb);
                    __builtin_memcpy(&br,&fr,4);
                    ctx->vr[t][4*j]=br>>24;ctx->vr[t][4*j+1]=br>>16;ctx->vr[t][4*j+2]=br>>8;ctx->vr[t][4*j+3]=br;
                }
            }else if(xo==0x404||xo==0x444||xo==0x484||xo==0x504){ // vand / vor / vandc / vnor
                for(unsigned j=0;j<16;j++){
                    uint8_t va=ctx->vr[a][j],vb=ctx->vr[b][j];
                    ctx->vr[t][j]=xo==0x404?(va&vb):xo==0x444?(va|vb):xo==0x484?(va&~vb):~(va|vb);
                }
            }else if((xo&0x3ff)==0x0c6||(xo&0x3ff)==0x1c6||(xo&0x3ff)==0x2c6){ // vcmpeqfp / vcmpgefp / vcmpgtfp
                unsigned all=1,none=1,op2=xo&0x3ff;
                for(unsigned j=0;j<4;j++){
                    uint32_t ba=be32(ctx->vr[a]+4*j),bb=be32(ctx->vr[b]+4*j);
                    float fa,fb;__builtin_memcpy(&fa,&ba,4);__builtin_memcpy(&fb,&bb,4);
                    int cond=op2==0x0c6?(fa==fb):op2==0x1c6?(fa>=fb):(fa>fb);
                    uint8_t m=cond?0xff:0;
                    __builtin_memset(ctx->vr[t]+4*j,m,4);
                    if(cond)none=0;else all=0;
                }
                if(xo&0x400)cr[6]=all?8:none?2:0;
            }else if(xo==0x4c4){
                for(unsigned j=0;j<16;j++)ctx->vr[t][j]=ctx->vr[a][j]^ctx->vr[b][j];
            }else if(xo==0x38c||xo==0x34c||xo==0x30c){ // vspltisw / vspltish / vspltisb
                int32_t v=(int32_t)(a<<27)>>27;
                unsigned mask=xo==0x38c?3:xo==0x34c?1:0;
                for(unsigned j=0;j<16;j++)ctx->vr[t][j]=v>>(((mask-(j&mask)))*8);
            }else if(xo==0x28c){ // vspltw
                uint8_t w0[4];__builtin_memcpy(w0,ctx->vr[b]+4*(a&3),4);
                for(unsigned j=0;j<4;j++)__builtin_memcpy(ctx->vr[t]+4*j,w0,4);
            }else if(xo==0x34a||xo==0x30a){ // vcfsx / vcfux
                float scale=1.0f/(float)(1u<<a);
                for(unsigned j=0;j<4;j++){
                    uint32_t raw=be32(ctx->vr[b]+4*j);
                    float fv=(xo==0x34a?(float)(int32_t)raw:(float)raw)*scale;
                    uint32_t bits;__builtin_memcpy(&bits,&fv,4);
                    ctx->vr[t][4*j]=bits>>24;ctx->vr[t][4*j+1]=bits>>16;
                    ctx->vr[t][4*j+2]=bits>>8;ctx->vr[t][4*j+3]=bits;
                }
            }else if(xo==0x3ca||xo==0x38a){ // vctsxs / vctuxs
                float scale=(float)(1u<<a);
                for(unsigned j=0;j<4;j++){
                    uint32_t raw=be32(ctx->vr[b]+4*j);float fv;__builtin_memcpy(&fv,&raw,4);
                    fv*=scale;
                    uint32_t iv=xo==0x3ca?(uint32_t)(fv>=2147483648.0f?0x7fffffff:fv<-2147483648.0f?(int32_t)0x80000000:(int32_t)fv)
                                         :(fv>=4294967296.0f?0xffffffffu:fv<=0.0f?0u:(uint32_t)fv);
                    ctx->vr[t][4*j]=iv>>24;ctx->vr[t][4*j+1]=iv>>16;ctx->vr[t][4*j+2]=iv>>8;ctx->vr[t][4*j+3]=iv;
                }
            }else if(xo==0x1ce){ // vpkswss
                int32_t tmp[8];
                for(unsigned j=0;j<4;j++){tmp[j]=(int32_t)be32(ctx->vr[a]+4*j);tmp[j+4]=(int32_t)be32(ctx->vr[b]+4*j);}
                for(unsigned j=0;j<8;j++){
                    int32_t s=tmp[j]>32767?32767:tmp[j]<-32768?-32768:tmp[j];
                    ctx->vr[t][2*j]=s>>8;ctx->vr[t][2*j+1]=s;
                }
            }else if(xo==0x24e||xo==0x2ce){ // vupkhsh / vupklsh
                unsigned off=xo==0x24e?0:8;
                int32_t tmp[4];
                for(unsigned j=0;j<4;j++)tmp[j]=(int16_t)be16(ctx->vr[b]+off+2*j);
                for(unsigned j=0;j<4;j++){
                    ctx->vr[t][4*j]=tmp[j]>>24;ctx->vr[t][4*j+1]=tmp[j]>>16;
                    ctx->vr[t][4*j+2]=tmp[j]>>8;ctx->vr[t][4*j+3]=tmp[j];
                }
            }else if(xo==0x040||xo==0x440){ // vadduhm / vsubuhm
                for(unsigned j=0;j<8;j++){
                    uint16_t va=be16(ctx->vr[a]+2*j),vb=be16(ctx->vr[b]+2*j);
                    uint16_t rv=xo==0x040?va+vb:va-vb;
                    ctx->vr[t][2*j]=rv>>8;ctx->vr[t][2*j+1]=rv;
                }
            }else if(xo==0x080||xo==0x480){ // vadduwm / vsubuwm
                for(unsigned j=0;j<4;j++){
                    uint32_t va=be32(ctx->vr[a]+4*j),vb=be32(ctx->vr[b]+4*j);
                    uint32_t rv=xo==0x080?va+vb:va-vb;
                    ctx->vr[t][4*j]=rv>>24;ctx->vr[t][4*j+1]=rv>>16;ctx->vr[t][4*j+2]=rv>>8;ctx->vr[t][4*j+3]=rv;
                }
            }else if(xo==0x148||xo==0x348){ // vmulosh / vmulesh
                unsigned off=xo==0x348?0:2;
                for(unsigned j=0;j<4;j++){
                    int32_t sa=(int16_t)be16(ctx->vr[a]+4*j+off),sb=(int16_t)be16(ctx->vr[b]+4*j+off);
                    int32_t rv=sa*sb;
                    ctx->vr[t][4*j]=rv>>24;ctx->vr[t][4*j+1]=rv>>16;ctx->vr[t][4*j+2]=rv>>8;ctx->vr[t][4*j+3]=rv;
                }
            }else if(xo==0x384||xo==0x284||xo==0x184){ // vsraw / vsrw / vslw
                for(unsigned j=0;j<4;j++){
                    uint32_t ua=be32(ctx->vr[a]+4*j);unsigned sh=be32(ctx->vr[b]+4*j)&31;
                    uint32_t rv=xo==0x184?(ua<<sh):xo==0x284?(ua>>sh):(uint32_t)((int32_t)ua>>sh);
                    ctx->vr[t][4*j]=rv>>24;ctx->vr[t][4*j+1]=rv>>16;ctx->vr[t][4*j+2]=rv>>8;ctx->vr[t][4*j+3]=rv;
                }
            }else if(xo==0x08c||xo==0x18c){ // vmrghw / vmrglw
                unsigned off=xo==0x08c?0:8;
                uint8_t res[16];
                for(unsigned j=0;j<2;j++){
                    __builtin_memcpy(res+8*j,ctx->vr[a]+off+4*j,4);
                    __builtin_memcpy(res+8*j+4,ctx->vr[b]+off+4*j,4);
                }
                __builtin_memcpy(ctx->vr[t],res,16);
            }else return 0;
            break;
        }
        case 33:case 41:case 45:{
            if(!a||(op!=45&&a==t))return 0;
            uint8_t *p=ppe_data(im,base+d,op==33?4:2);if(!p)return 0;
            if(op==45){p[0]=g[t]>>8;p[1]=g[t];}else g[t]=op==33?be32(p):be16(p);
            g[a]=base+d;break;
        }
        case 48: case 52:
            if(!single_move(ppe_data(im,base+d,4),fp+t,op==48))return 0;
            break;
        case 49: case 53:
            if(!a||!single_move(ppe_data(im,base+d,4),fp+t,op==49))return 0;
            g[a]=base+d;break;
        case 59: case 63:{
            double x=fp_value(fp[a]),y=fp_value(fp[b]),z=fp_value(fp[w>>6&31]),v;
            if(w&1)return 0;
            if(op==59){
                switch(w>>1&31){
                case 18:v=x/y;break;
                case 20:v=x-y;break;
                case 21:v=x+y;break;
                case 25:v=x*z;break;
                case 28:v=x*z-y;break;
                case 30:v=y-x*z;break;
                case 31:v=-(x*z+y);break;
                case 22:{float s=y;
#ifdef __aarch64__
                asm("fsqrt %s0,%s1":"=w"(s):"w"(s));
#else
                s=__builtin_sqrtf(s);
#endif
                v=s;break;}
                case 29:v=x*z+y;break;
                default:return 0;
                }
                fp[t]=fp_bits((float)v);
            }else switch(((w>>1&31)==23||(w>>1&31)==25||(w>>1&31)>=28)?(w>>1&31):(w>>1&1023)){
            case 23:fp[t]=x>=0.0?fp[w>>6&31]:fp[b];break; // fsel
            case 0:cr[t>>2]=x<y?8:x>y?4:x==y?2:1;if(!t)eq=x==y;break;
            case 21:fp[t]=fp_bits(x+y);break;
            case 20:fp[t]=fp_bits(x-y);break;
            case 25:fp[t]=fp_bits(x*z);break;
            case 18:fp[t]=fp_bits(x/y);break;
            case 29:fp[t]=fp_bits(x*z+y);break;
            case 28:fp[t]=fp_bits(x*z-y);break;
            case 26:case 22:{ // approximate frsqrte with ARM64 double precision
                double root;
#ifdef __aarch64__
                asm("fsqrt %d0,%d1":"=w"(root):"w"(y));
#else
                root=__builtin_sqrt(y);
#endif
                fp[t]=fp_bits((w>>1&1023)==26?1.0/root:root);break;
            }
            case 30:fp[t]=fp_bits(y-x*z);break;
            case 31:fp[t]=fp_bits(-(x*z+y));break;
            case 264:fp[t]=fp[b]&0x7fffffffffffffffULL;break;
            case 12:fp[t]=fp_bits((float)y);break;
            case 15:fp[t]=(uint32_t)(y>=2147483648.?0x7fffffff:y<-2147483648.||!(y==y)?(int32_t)0x80000000:(int32_t)y);break;
            case 583:fp[t]=0;break; // mffs
            case 711:break; // mtfsf
            case 815:fp[t]=y>=9223372036854775808.?0x7fffffffffffffffULL:y<-9223372036854775808.||!(y==y)?0x8000000000000000ULL:(uint64_t)(int64_t)y;break;
            case 40:fp[t]=fp_bits(-y);break;
            case 72:fp[t]=fp[b];break;
            case 846:fp[t]=fp_bits((double)(int64_t)fp[b]);break;
            default:return 0;
            }
            break;
        }
        case 12: case 13: {
            uint64_t x=g[a];g[t]=x+(uint64_t)d;
            *ca=g[t]<x;
            if(op==13)eq=g[t]==0;
            break;
        }
        case 7: g[t]=g[a]*(uint64_t)d; break; // mulli
        case 8: *ca=(uint64_t)d>=g[a]; g[t]=(uint64_t)d-g[a]; break;
        case 18: {
            int64_t offset=(int64_t)(w&0x03fffffc);
            if(offset&0x02000000)offset-=0x04000000;
            if(w&1)lr=ip;
            ip=((w&2)?0:ip-4)+offset;
            break;
        }
        case 14: case 15: g[t]=base+(uint64_t)d*(op==14?1:65536); break;
        case 24: case 25: case 26: case 27: {
            uint64_t value=(uint64_t)(w&65535) << ((op&1)*16);
            g[a]=op<26 ? g[t]|value : g[t]^value;
            break;
        }
        case 30: {
            if(w&0x10)return 0;
            unsigned sh=b|((w&2)<<4),mb=((w>>6)&31)|(w&32);
            uint64_t x=g[t];
            uint64_t rot=(x<<sh)|(x>>((-sh)&63));
            uint64_t mask=~(uint64_t)0>>mb;
            if(w&8){
                uint64_t right=~(uint64_t)0<<sh;
                mask=mb+sh>63?mask|right:mask&right;
                g[a]=(rot&mask)|((w&4)?g[a]&~mask:0);
            }else g[a]=rot&((w&4)?(~(uint64_t)0<<(63-mb)):mask);
            if(w&1)eq=!g[a];
            break;
        }
        case 20:{ // rlwimi
            unsigned mb=w>>6&31,me=w>>1&31;
            if(mb>me||w&1)return 0;
            uint32_t x=g[t],mask=(0xffffffffu>>mb)&(0xffffffffu<<(31-me));
            g[a]=(g[a]&~(uint64_t)mask)|(((x<<b)|(x>>((-b)&31)))&mask);break;
        }
        case 21: case 23: { // rlwinm and rlwnm
            unsigned mb=w>>6&31,me=w>>1&31,sh=op==23?(g[b]&31):b;
            uint32_t x=g[t],left=0xffffffffu>>mb,right=0xffffffffu<<(31-me);
            g[a]=((x<<sh)|(x>>((-sh)&31))) & (mb<=me?left&right:left|right);
            if(w&1)eq=!g[a];
            break;
        }
        case 28:g[a]=g[t]&(uint16_t)w;eq=!g[a];break;
        case 31:
            if(w==0x7c0004ac){__atomic_thread_fence(__ATOMIC_SEQ_CST);break;}
            if((w&0xfc0007ff)==0x7c000110){ // subfe
                uint64_t x=g[a],y=g[b];unsigned cin=*ca;
                g[t]=y-x-!cin;*ca=y>x||(cin&&y==x);break;
            }
            switch(w&2047){
            case 556:case 492:case 108:case 172:case 1964:break; // cache hints and barriers
            case 16:case 17: // subfc
            case 20:case 21: // addc
            case 276:case 277:{ // adde
                uint64_t x=g[a],y=g[b];
                unsigned code=w&2046;
                if(code==16){g[t]=y-x;*ca=y>=x;}
                else{
                    uint64_t sum=x+y;
                    g[t]=sum+(code==276&&*ca);
                    *ca=sum<x||g[t]<sum;
                }
                if(w&1){eq=!g[t];cr[0]=eq?2:(g[t]>>63)?8:4;}
                break;
            }
            case 116:g[a]=g[t]?__builtin_clzll(g[t]):64;break;
            case 48:case 1072:{
                unsigned sh=g[b]&63;uint32_t x=g[t];
                g[a]=sh>=32?0:((w&1024)?x>>sh:x<<sh);break;
            }
            case 558:case 814:{
                uint8_t *p=ppe_data(im,base+g[b],2);if(!p)return 0;
                if((w&2047)==558)g[t]=be16(p);
                else {p[0]=g[t]>>8;p[1]=g[t];}
                break;
            }
            case 1068:case 1324:{ // lwbrx / stwbrx
                uint8_t *p=ppe_data(im,base+g[b],4);if(!p)return 0;
                if((w&2047)==1068)g[t]=(uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
                else{p[0]=g[t];p[1]=g[t]>>8;p[2]=g[t]>>16;p[3]=g[t]>>24;}
                break;
            }
            case 206:case 462:{
                uint8_t *p=ppe_data(im,(base+g[b])&~15UL,16);
                if(!p||!ctx)return 0;
                if((w&2047)==206)__builtin_memcpy(ctx->vr[t],p,16);
                else __builtin_memcpy(p,ctx->vr[t],16);
                break;
            }
            case 270:{ // stvebx, VMX lanes are stored in guest byte order
                uint64_t at=base+g[b];
                uint8_t *p=ppe_data(im,at,1);if(!ctx||!p)return 0;
                *p=ctx->vr[t][at&15];
                break;
            }
            case 142:case 398:{ // lvewx / stvewx
                uint64_t at=(base+g[b])&~3UL;
                uint8_t *p=ppe_data(im,at,4);if(!p||!ctx)return 0;
                if((w&2047)==142)__builtin_memcpy(ctx->vr[t]+(at&12),p,4);
                else __builtin_memcpy(p,ctx->vr[t]+(at&12),4);
                break;
            }
            case 1038:case 1102:{ // lvlx / lvrx
                uint64_t at=base+g[b];unsigned sh=at&15;
                if(!ctx)return 0;
                __builtin_memset(ctx->vr[t],0,16);
                if((w&2047)==1038){
                    uint8_t *p=ppe_data(im,at,16-sh);if(!p)return 0;
                    __builtin_memcpy(ctx->vr[t],p,16-sh);
                }else if(sh){
                    uint8_t *p=ppe_data(im,at-sh,sh);if(!p)return 0;
                    __builtin_memcpy(ctx->vr[t]+16-sh,p,sh);
                }
                break;
            }
            case 1198:{uint8_t *p=ppe_data(im,base+g[b],8);if(!p)return 0;fp[t]=be64(p);break;}
            case 110:{if(!a||a==t)return 0;uint64_t at=base+g[b];
                uint8_t *p=ppe_data(im,at,4);if(!p)return 0;g[t]=be32(p);g[a]=at;break;}
            case 430:case 46:case 302:case 174:case 1966:{
                unsigned xo=w&2047;
                uint8_t *p=ppe_data(im,base+g[b],(xo==174||xo==430)?1:4);if(!p)return 0;
                if(xo==430)*p=g[t];else if(xo==174)g[t]=*p;
                else if(xo==46)g[t]=be32(p);
                else for(unsigned j=0;j<4;j++)p[j]=(xo==1966?fp[t]:g[t])>>(24-j*8);
                break;
            }
            case 1070:case 1326:
                if(!single_move(ppe_data(im,base+g[b],4),fp+t,(w&2047)==1070))return 0;
                break;
            case 1584:{ // sraw
                unsigned sh=g[b]&63;int32_t x=g[t];
                *ca=x<0&&!!((uint32_t)x&(((uint64_t)1<<sh)-1));
                g[a]=(int64_t)x>>sh;break;
            }
            case 52:g[a]=(uint32_t)g[t]?__builtin_clz((uint32_t)g[t]):32;break;
            case 1908:g[a]=(int8_t)g[t];break;
            case 18:g[t]=((__uint128_t)g[a]*g[b])>>64;break; // mulhdu
            case 146:g[t]=((__int128_t)(int64_t)g[a]*(int64_t)g[b])>>64;break; // mulhd
            case 150:g[t]=(int64_t)(int32_t)g[a]*(int32_t)g[b]>>32;break;
            case 22:g[t]=(uint64_t)(uint32_t)g[a]*(uint32_t)g[b]>>32;break;
            case 918:if(!(uint32_t)g[b])return 0;
                g[t]=(uint32_t)g[a]/(uint32_t)g[b];break; // divwu
            case 982:if(!(uint32_t)g[b])return 0;
                g[t]=(int32_t)((int64_t)(int32_t)g[a]/(int32_t)g[b]);break;
            case 40:case 168:{ // lwarx / ldarx
                uint64_t at=base+g[b];
                unsigned sz=(w&2047)==168?8:4;
                if(at%sz)return 0;
                uint8_t *p=ppe_data(im,at,sz);if(!p)return 0;
                g[t]=sz==8?be64(p):be32(p);
                reserve_addr=at;reserve_valid=1;
                break;
            }
            case 301:case 429:{ // stwcx. / stdcx.
                uint64_t at=base+g[b];
                unsigned sz=(w&2047)==429?8:4;
                if(at%sz)return 0;
                uint8_t *p=ppe_data(im,at,sz);if(!p)return 0;
                int ok=reserve_valid&&reserve_addr==at;
                if(ok)for(unsigned j=0;j<sz;j++)p[j]=g[t]>>(8*(sz-1-j));
                reserve_valid=0;
                cr[0]=ok?2:0;eq=ok;
                break;
            }
            default:goto other_xo;
            }
            break;
        other_xo:
            if((w&0xfc0007ff)==0x7c0001d6){g[t]=(int32_t)(g[a]*g[b]);break;}
            if((w&0xfc100fff)==0x7c100026){g[t]=0;for(unsigned j=0;j<8;j++)if(w&(0x80000>>j))g[t]|=(uint64_t)cr[j]<<(28-j*4);break;}
            if((w&0xfc1fffff)==0x7c000026){ // mfcr
                g[t]=0;for(unsigned j=0;j<8;j++)g[t]=(g[t]<<4)|cr[j];
                break;
            }
            if((w&0xfc000fff)==0x7c000120){ // mtcrf
                for(unsigned j=0;j<8;j++)if(w&(0x80000>>j))cr[j]=(g[t]>>(28-4*j))&15;
                if(w&0x80000)eq=!!(cr[0]&2);
                break;
            }
            if((w&0xfc0007ff)==0x7c00002a){ // ldx
                uint8_t *src=ppe_data(im,base+g[b],8);if(!src)return 0;
                g[t]=be64(src);break;
            }
            if((w&0xfc0007ff)==0x7c000670){ // srawi
                int32_t x=(int32_t)g[t];
                *ca=x<0&&!!((uint32_t)x&((1u<<b)-1));
                g[a]=x>>b;break;
            }
            if((w&0xfc0007ff)==0x7c000036||(w&0xfc0007ff)==0x7c000436){ // sld / srd
                unsigned sh=g[b]&127;
                g[a]=sh>=64?0:((w&1024)?g[t]>>sh:g[t]<<sh);break;
            }
            if((w&0xfc0007ff)==0x7c000392){ // divdu
                if(!g[b])return 0;
                g[t]=g[a]/g[b];break;
            }
            if((w&0xfc0007ff)==0x7c0003d2){ // divd
                if(!g[b]||(g[a]==((uint64_t)1<<63)&&(int64_t)g[b]==-1))return 0;
                g[t]=(uint64_t)((int64_t)g[a]/(int64_t)g[b]);break;
            }
            if((w&0xfc0007ff)==0x7c0001d2){g[t]=g[a]*g[b];break;} // mulld
            if((w&0xfc0007ff)==0x7c000051){ // subf.
                g[t]=g[b]-g[a];eq=!g[t];
                cr[0]=eq?2:(g[t]>>63)?8:4;break;
            }
            if((w&0xfc00ffff)==0x7c0000d0){g[t]=0-g[a];break;} // neg
            if((w&0xfc0007bf)==0x7c00012a){ // stdx / stdux
                if((w&64)&&!a)return 0;
                uint64_t at=base+g[b];
                uint8_t *dst=ppe_data(im,at,8);if(!dst)return 0;
                for(unsigned j=0;j<8;j++)dst[j]=g[t]>>(56-8*j);
                if(w&64)g[a]=at;
                break;
            }
            if((w&0xfc0007fc)==0x7c000674){ // sradi
                unsigned sh=b|((w&2)<<4);
                uint64_t x=g[t];
                *ca=(x>>63)&&!!(x&(((uint64_t)1<<sh)-1));
                g[a]=(int64_t)x>>sh;
                if(w&1)eq=!g[a];
                break;
            }
            if((w&0xfc00fffe)==0x7c000194){ // addze
                uint64_t x=g[a];
                g[t]=x+*ca;
                *ca=g[t]<x;
                if(w&1)eq=!g[t];
                break;
            }
            if((w&0xfc0007ff)==0x7c0007b4){g[a]=(int32_t)g[t];break;}
            if((w&0xfc0007ff)==0x7c000734){g[a]=(int16_t)g[t];break;}
            if((w&0xfc0007bf)==0x7c000000 && !(t&2)){
                uint64_t x=(t&1)?g[a]:(uint32_t)g[a], y=(t&1)?g[b]:(uint32_t)g[b];
                if(!(w&64)){
                    uint64_t sign=(uint64_t)1<<((t&1)?63:31);
                    x^=sign;y^=sign;
                }
                cr[t>>2]=x<y?8:x>y?4:2;
                if(t<4)eq=x==y;
                break;
            }
            if((w&0xfc0007ff)==0x7c000379){g[a]=g[t]|g[b];eq=!g[a];break;}
            if ((w&0xfc0007ff)==0x7c000214) g[t]=g[a]+g[b];
            else if ((w&0xfc0007ff)==0x7c000038) g[a]=g[t]&g[b];
            else if ((w&0xfc0007ff)==0x7c000078) g[a]=g[t]&~g[b];
            else if ((w&0xfc0007ff)==0x7c000378) g[a]=g[t]|g[b];
            else if ((w&0xfc0007ff)==0x7c000278) g[a]=g[t]^g[b];
            else if ((w&0xfc0007ff)==0x7c0000f8) g[a]=~(g[t]|g[b]);
            else if ((w&0xfc0007ff)==0x7c000050) g[t]=g[b]-g[a];
            else if ((w&0xfc1fffff)==0x7c0802a6) g[t]=lr;
            else if ((w&0xfc1fffff)==0x7c0902a6) g[t]=ctr;
            else if ((w&0xfc1fffff)==0x7c0803a6) lr=g[t];
            else if ((w&0xfc1fffff)==0x7c0903a6) ctr=g[t];
            else return 0;
            break;
        case 50: case 54: { // lfd, stfd: preserve the raw IEEE bits
            uint8_t *p=ppe_data(im,base+d,8);
            if(!p)return 0;
            if(op==50)fp[t]=be64(p);
            else for(unsigned j=0;j<8;j++)p[j]=fp[t]>>(56-8*j);
            break;
        }
        case 34: case 35: case 38: case 39: case 40: case 44:
        case 32: case 36: case 37: case 58: case 62: {
            if(op==58&&(w&3)==2){
                uint8_t *p=ppe_data(im,base+(int16_t)(w&0xfffc),4);if(!p)return 0;
                g[t]=(int32_t)be32(p);break;
            }
            unsigned size=(op==34||op==35||op==38||op==39)?1:(op==40||op==44)?2:op>=58?8:4;
            if(op==35&&(!a||a==t))return 0;
            if((op==37||op==39)&&!a)return 0;
            uint64_t at=base+d;
            int update64=(op==62||op==58) && (w&3)==1;
            if(update64){
                if(!a||(op==58&&a==t))return 0;
                at=base+(int16_t)(w&0xfffc);
            }
            if(size==8 && (w&3) && !update64)return 0;
            uint8_t *p=ppe_data(im,at,size);if(!p)return 0;
            if (op==34||op==35) g[t]=*p;
            else if (op==40) g[t]=be16(p);
            else if (op==32) g[t]=be32(p);
            else if (op==58) g[t]=be64(p);
            else for (unsigned j=0;j<size;j++) p[j]=g[t]>>(8*(size-1-j));
            if(op==35||op==37||op==39||update64)g[a]=at;
            break;
        }
        case 10: case 11: {
            if(t&2)return 0;
            uint64_t x=(t&1)?g[a]:(uint32_t)g[a],y=(uint16_t)w;
            if(op==11){
                uint64_t sign=(uint64_t)1<<((t&1)?63:31);
                x^=sign;
                y=((t&1)?(uint64_t)d:(uint32_t)d)^sign;
            }
            cr[t>>2]=x<y?8:x>y?4:2;
            if(t<4)eq=x==y;
            break;
        }
        case 16:
            t&=~1u;
            if(t==6||t==14)t-=2;
            if(t==24)t=16;
            if(t==26)t=18;
            if(t==18&&a==0&&!(w&3)){if(!--ctr)ip=ip-4+d;break;}
            if(!(w&3)&&a!=2&&(t==4||t==12)&&(a&3)!=3){
                if(!!(cr[a>>2]&(8>>(a&3)))==(t==12))ip=ip-4+d;
                break;
            }
            if ((w&3) || !((t==16 && a==0) || ((t==4 || t==12) && a==2))) return 0;
            if (t==16?--ctr:(t==12?eq:!eq)) ip=ip-4+d;
            break;
        case 17:
            if (w!=0x44000002) return 0;
            if (syscall_fn) {
                int status=syscall_fn(g);
                if(status==2&&ctx){
                    __builtin_memcpy(ctx->regs,g,sizeof g);
                    ctx->ip=ip;ctx->lr=lr;ctx->ctr=ctr;ctx->eq=eq;
                    return 2;
                }
                if(status!=0)return status>0;
            } else if(svc)svc(g[11]);
            else return 0;
            break;
        case 19:
            if(w==0x4c00012c)break; // isync
            if(!(w&0x1fffff&~0x1c0000)&&!(t&3)){cr[t/4]=cr[a/4];if(!t)eq=!!(cr[0]&2);break;}
            {
                unsigned xo=w&2047;
                if(xo==0x382||xo==0x342||xo==0x202||xo==0x102||xo==0x182||xo==0x242||xo==0x1c2||xo==0x042){
                    int ba=!!(cr[a/4]&(8>>(a%4))),bb=!!(cr[b/4]&(8>>(b%4))),res=0;
                    if(xo==0x382)res=ba|bb;
                    else if(xo==0x342)res=ba|!bb;
                    else if(xo==0x202)res=ba&bb;
                    else if(xo==0x102)res=ba&!bb;
                    else if(xo==0x182)res=ba^bb;
                    else if(xo==0x242)res=!(ba^bb);
                    else if(xo==0x1c2)res=!(ba&bb);
                    else res=!(ba|bb);
                    unsigned bit=8>>(t%4);
                    if(res)cr[t/4]|=bit;else cr[t/4]&=~bit;
                    if(t==2)eq=!!(cr[0]&2);
                    break;
                }
            }
            if((w&0xffe0fffeu)==0x4e800420){if(!(ctr&~(uint64_t)3)){if(ctx){__builtin_memcpy(ctx->regs,g,sizeof g);ctx->ip=ip;ctx->lr=lr;ctx->ctr=ctr;ctx->eq=eq;}return 0;}if(w&1)lr=ip;ip=ctr&~(uint64_t)3;break;}
            if(w!=0x4e800020){
                if((w&0xffff)!=32||(t!=4&&t!=12)||(a&3)==3)return 0;
                int bit=a==2?eq:!!(cr[a>>2]&(8>>(a&3)));
                if(bit!=(t==12))break;
            }
            if(lr==~(uint64_t)0){
                if(ctx){__builtin_memcpy(ctx->regs,g,sizeof g);ctx->ip=ip;ctx->lr=lr;ctx->ctr=ctr;ctx->eq=eq;}
                return 1;
            }
            ip=lr&~(uint64_t)3;
            break;
        default: return 0;
        }
        if(ctx)ctx->retired++;
    }
    if(ctx){
        __builtin_memcpy(ctx->regs,g,sizeof g);
        ctx->ip=ip;ctx->lr=lr;ctx->ctr=ctr;ctx->eq=eq;
        return 3;
    }
    return 0;
}
static int ppe_resume(const PpeImage *im, uint64_t arg, void (*svc)(uint64_t),
                   int (*syscall_fn)(uint64_t *), uint64_t *fault,PpeContext *ctx) {
    int rc=ppe_resume_slice(im,arg,svc,syscall_fn,fault,ctx,(im->extra||im->prx_size)?100000000u:100000u);
    return rc==3?0:rc;
}
static int ppe_run(const PpeImage *im,uint64_t arg,void (*svc)(uint64_t),
                   int (*syscall_fn)(uint64_t *),uint64_t *fault){
    return ppe_resume(im,arg,svc,syscall_fn,fault,0);
}
static int ppe_execute(const PpeImage *im,uint64_t arg,void (*svc)(uint64_t)){
    return ppe_run(im,arg,svc,0,0);
}
#endif
