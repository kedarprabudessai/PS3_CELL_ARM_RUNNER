#ifndef PPE_CPU_H
#define PPE_CPU_H
#include "ppe_loader.h"
#include "ppe_draw.h"
#ifdef HOMEBREW_HIGH
#include "ppe_blit.h"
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
static int ppe_resume(const PpeImage *im, uint64_t arg, void (*svc)(uint64_t),
                   int (*syscall_fn)(uint64_t *), uint64_t *fault,PpeContext *ctx) {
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
    unsigned local_ca=0,*ca=ctx?&ctx->carry:&local_ca;
    unsigned local_cr[8]={0},*cr=ctx?ctx->cr:local_cr;
    // Guest execution is serial. Drop reservations at every scheduler boundary.
    uint64_t reservation=0,observed=0;
    unsigned reserved_size=0;
    uint64_t low=0,high=0;
    for (unsigned step=0;step<((im->extra||im->prx_size)?100000000u:100000u);step++) {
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
        case 4:
            if(!ctx)return 0;
            if((w&2047)==0x38c||(w&2047)==0x34c||(w&2047)==0x30c){
                unsigned width=1u<<((w>>6)&3);
                uint32_t val=(a^16)-16;
                for(unsigned j=0;j<16;j++)ctx->vr[t][j]=val>>(8*(width-1-j%width));
                break;
            }
            if((w&2047)!=0x4c4)return 0;
            for(unsigned j=0;j<16;j++)ctx->vr[t][j]=ctx->vr[a][j]^ctx->vr[b][j];
            break;
        case 33:case 41:case 45:{
            if(!a||(op!=45&&a==t))return 0;
            uint8_t *p=ppe_data(im,base+d,op==33?4:2);if(!p)return 0;
            if(op==45){p[0]=g[t]>>8;p[1]=g[t];}else g[t]=op==33?be32(p):be16(p);
            g[a]=base+d;break;
        }
        case 48: case 52:
            if(!single_move(ppe_data(im,base+d,4),fp+t,op==48))return 0;
            break;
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
                case 22:{float s=y;asm("fsqrt %s0,%s1":"=w"(s):"w"(s));v=s;break;}
                case 29:v=x*z+y;break;
                default:return 0;
                }
                fp[t]=fp_bits((float)v);
            }else switch(((w>>1&31)==25||(w>>1&31)>=28)?(w>>1&31):(w>>1&1023)){
            case 0:cr[t>>2]=x<y?8:x>y?4:x==y?2:1;if(!t)eq=x==y;break;
            case 21:fp[t]=fp_bits(x+y);break;
            case 20:fp[t]=fp_bits(x-y);break;
            case 25:fp[t]=fp_bits(x*z);break;
            case 18:fp[t]=fp_bits(x/y);break;
            case 29:fp[t]=fp_bits(x*z+y);break;
            case 28:fp[t]=fp_bits(x*z-y);break;
            case 26:case 22:{ // approximate frsqrte with ARM64 double precision
                double root;asm("fsqrt %d0,%d1":"=w"(root):"w"(y));
                fp[t]=fp_bits((w>>1&1023)==26?1.0/root:root);break;
            }
            case 30:fp[t]=fp_bits(y-x*z);break;
            case 31:fp[t]=fp_bits(-(x*z+y));break;
            case 264:fp[t]=fp[b]&0x7fffffffffffffffULL;break;
            case 12:fp[t]=fp_bits((float)y);break;
            case 15:if(!(y>=-2147483648.&&y<2147483648.))return 0;
                fp[t]=(uint32_t)(int32_t)y;break;
            case 40:fp[t]=fp_bits(-y);break;
            case 72:fp[t]=fp[b];break;
            case 815: // fctidz
                if(!(y>=-0x1p63&&y<0x1p63))return 0;
                fp[t]=(uint64_t)(int64_t)y;break;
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
        case 23: case 21: { // rlwnm, rlwinm, including slwi and srwi
            unsigned mb=w>>6&31,me=w>>1&31;
            if(op==23)b=g[b]&31;
            uint32_t x=g[t],left=0xffffffffu>>mb,right=0xffffffffu<<(31-me);
            g[a]=((x<<b)|(x>>((-b)&31))) & (mb<=me?left&right:left|right);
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
            case 40:case 168:case 301:case 429:{
                unsigned xo=w&2047,n=(xo==40||xo==301)?4:8;
                uint64_t at=base+g[b];
                uint8_t *p=ppe_data(im,at,n);if(!p||at%n)return 0;
                uint64_t current=n==4?be32(p):be64(p);
                if(xo==40||xo==168){
                    reservation=at;reserved_size=n;observed=g[t]=current;
                }else{
                    eq=reserved_size==n&&at==reservation&&current==observed;
                    reserved_size=0;cr[0]=eq?2:0;
                    if(eq)for(unsigned i=0;i<n;i++)p[i]=g[t]>>(8*(n-1-i));
                }
                break;
            }
            case 556:case 492:break; // dcbt and dcbtst prefetch hints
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
            case 54:case 1078:{
                unsigned sh=g[b]&127;
                g[a]=sh>=64?0:((w&1024)?g[t]>>sh:g[t]<<sh);break;
            }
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
            case 206:case 462:{
                uint8_t *p=ppe_data(im,(base+g[b])&~15UL,16);
                if(!p||!ctx)return 0;
                if((w&2047)==206)__builtin_memcpy(ctx->vr[t],p,16);
                else __builtin_memcpy(p,ctx->vr[t],16);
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
            case 150:g[t]=(int64_t)(int32_t)g[a]*(int32_t)g[b]>>32;break;
            case 22:g[t]=(uint64_t)(uint32_t)g[a]*(uint32_t)g[b]>>32;break;
            case 978:if(!g[b]||(g[a]==(1ULL<<63)&&g[b]==~0ULL))return 0;
                g[t]=(int64_t)g[a]/(int64_t)g[b];break;
            case 914:if(!g[b])return 0;
                g[t]=g[a]/g[b];break;
            case 918:if(!(uint32_t)g[b])return 0;
                g[t]=(uint32_t)g[a]/(uint32_t)g[b];break;
            case 982:if(!(uint32_t)g[b])return 0;
                g[t]=(int32_t)((int64_t)(int32_t)g[a]/(int32_t)g[b]);break;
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
            if((w&0xfc0007ff)==0x7c000036){ // sld
                unsigned sh=g[b]&127;
                g[a]=sh<64?g[t]<<sh:0;break;
            }
            if((w&0xfc0007ff)==0x7c000392){ // divdu
                if(!g[b])return 0;
                g[t]=g[a]/g[b];break;
            }
            if((w&0xfc0007ff)==0x7c0001d2){g[t]=g[a]*g[b];break;} // mulld
            if((w&0xfc0007ff)==0x7c000051){ // subf.
                g[t]=g[b]-g[a];eq=!g[t];
                cr[0]=eq?2:(g[t]>>63)?8:4;break;
            }
            if((w&0xfc00ffff)==0x7c0000d0){g[t]=0-g[a];break;} // neg
            if((w&0xfc0007ff)==0x7c00012a){ // stdx
                uint64_t at=base+g[b];
                uint8_t *dst=ppe_data(im,at,8);if(!dst)return 0;
                for(unsigned j=0;j<8;j++)dst[j]=g[t]>>(56-8*j);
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
            if(t==5||t==6||t==13||t==14)t&=~3u; // branch prediction hints
            t&=~1u;
            if(t==6||t==14)t-=2;
            if(t==24)t=16;
            if(t==18&&a==0&&!(w&3)){if(!--ctr)ip=ip-4+d;break;}
            if(!(w&3)&&a!=2&&(t==4||t==12)&&cr[a>>2]&&(a&3)!=3){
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
                if(status==4&&ctx){ip-=4;status=3;} // retry blocked service on wake
                if((status==2||status==3)&&ctx){
                    __builtin_memcpy(ctx->regs,g,sizeof g);
                    ctx->ip=ip;ctx->lr=lr;ctx->ctr=ctr;ctx->eq=eq;
                    return status;
                }
                if(status!=0)return status>0;
            } else if(svc)svc(g[11]);
            else return 0;
            break;
        case 19:
            if(w==0x4c00012c)break; // isync
            if(!(w&0x1fffff&~0x1c0000)&&!(t&3)){cr[t/4]=cr[a/4];if(!t)eq=!!(cr[0]&2);break;}
            if((w&63)==2){
                unsigned bit=8>>(t%4);
                int x=a==2?eq:!!(cr[a/4]&(8>>(a%4)));
                int y=b==2?eq:!!(cr[b/4]&(8>>(b%4)));
                int z;
                switch(w&2047){
                case 66:z=!(x|y);break;
                case 258:z=x&!y;break;
                case 386:z=x^y;break;
                case 450:z=!(x&y);break;
                case 514:z=x&y;break;
                case 578:z=x==y;break;
                case 834:z=x|!y;break;
                case 898:z=x|y;break;
                default:return 0;
                }
                if(z)cr[t/4]|=bit;else cr[t/4]&=~bit;
                if(t==2)eq=z;
                break;
            }
            if((w&0xffe0fffeu)==0x4e800420){if(w&1)lr=ip;ip=ctr&~(uint64_t)3;break;}
            if(w!=0x4e800020){
                if((w&0xffff)!=32||(t!=4&&t!=12)||(a&3)==3)return 0;
                if(a!=2&&!cr[a>>2])return 0;
                int bit=a==2?eq:!!(cr[a>>2]&(8>>(a&3)));
                if(bit!=(t==12))break;
            }
            if(lr==~(uint64_t)0)return 1;
            ip=lr&~(uint64_t)3;
            break;
        default: return 0;
        }
        if(ctx)ctx->retired++;
    }
    return 0;
}
static int ppe_run(const PpeImage *im,uint64_t arg,void (*svc)(uint64_t),
                   int (*syscall_fn)(uint64_t *),uint64_t *fault){
    return ppe_resume(im,arg,svc,syscall_fn,fault,0);
}
static int ppe_execute(const PpeImage *im,uint64_t arg,void (*svc)(uint64_t)){
    return ppe_run(im,arg,svc,0,0);
}
#endif
