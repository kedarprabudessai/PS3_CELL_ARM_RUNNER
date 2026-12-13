#ifndef PPE_CPU_H
#define PPE_CPU_H
#include "ppe_loader.h"

// Small, bounded interpreter for the direct-entry test ABI. BLR returns
// to the host. Data accesses use the flat guest RAM, including scratch space.
typedef struct {
    uint64_t regs[32],ip,lr,ctr;
    int eq;
} PpeContext;
// A positive callback status of 2 suspends at the next instruction.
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
    uint64_t low=0,high=0;
    for (unsigned step=0;step<100000;step++) {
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
        unsigned op=w>>26, t=w>>21&31, a=w>>16&31, b=w>>11&31;
        int d=(int16_t)w;
        uint64_t base=a?g[a]:0;
        ip+=4;
        switch (op) {
        case 7: g[t]=g[a]*(uint64_t)d; break; // mulli
        case 8: g[t]=(uint64_t)d-g[a]; break; // subfic (carry not consumed)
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
        case 21: { // rlwinm, including slwi and srwi
            unsigned mb=w>>6&31,me=w>>1&31;
            uint32_t x=g[t],left=0xffffffffu>>mb,right=0xffffffffu<<(31-me);
            g[a]=((x<<b)|(x>>((-b)&31))) & (mb<=me?left&right:left|right);
            if(w&1)eq=!g[a];
            break;
        }
        case 28:g[a]=g[t]&(uint16_t)w;eq=!g[a];break;
        case 31:
            if((w&0xfc0007ff)==0x7c000379){g[a]=g[t]|g[b];eq=!g[a];break;}
            if ((w&0xfc0007ff)==0x7c000214) g[t]=g[a]+g[b];
            else if ((w&0xfc0007ff)==0x7c000038) g[a]=g[t]&g[b];
            else if ((w&0xfc0007ff)==0x7c000378) g[a]=g[t]|g[b];
            else if ((w&0xfc0007ff)==0x7c000278) g[a]=g[t]^g[b];
            else if ((w&0xfc0007ff)==0x7c0000f8) g[a]=~(g[t]|g[b]);
            else if ((w&0xfc0007ff)==0x7c000050) g[t]=g[b]-g[a];
            else if ((w&0xfc1fffff)==0x7c0802a6) g[t]=lr;
            else if ((w&0xfc1fffff)==0x7c0803a6) lr=g[t];
            else if ((w&0xfc1fffff)==0x7c0903a6) ctr=g[t];
            else return 0;
            break;
        case 34: case 38: case 40: case 44:
        case 32: case 36: case 37: case 58: case 62: {
            unsigned size=(op==34||op==38)?1:(op==40||op==44)?2:op>=58?8:4;
            if(op==37&&!a)return 0;
            uint64_t at=base+d;
            if ((size==8 && (w&3)) || at>im->capacity || size>im->capacity-at) return 0;
            uint8_t *p=im->memory+at;
            if (op==34) g[t]=*p;
            else if (op==40) g[t]=be16(p);
            else if (op==32) g[t]=be32(p);
            else if (op==58) g[t]=be64(p);
            else for (unsigned j=0;j<size;j++) p[j]=g[t]>>(8*(size-1-j));
            if(op==37)g[a]=at;
            break;
        }
        case 10:
            if(t>1)return 0;
            eq=(t?g[a]:(uint32_t)g[a])==(uint16_t)w;
            break;
        case 11:
            if (t>1) return 0;
            eq=t?g[a]==(uint64_t)d:(uint32_t)g[a]==(uint32_t)d;
            break;
        case 16:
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
            if(w==0x4e800420){ip=ctr&~(uint64_t)3;break;}
            if(w!=0x4e800020)return 0;
            if(lr==~(uint64_t)0)return 1;
            ip=lr&~(uint64_t)3;
            break;
        default: return 0;
        }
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
