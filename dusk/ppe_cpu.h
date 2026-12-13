#ifndef PPE_CPU_H
#define PPE_CPU_H
#include "ppe_loader.h"

// Small, bounded interpreter for the direct-entry test ABI. BLR returns
// to the host. Data accesses use the flat guest RAM, including scratch space.
static int ppe_execute(const PpeImage *im, uint64_t arg, void (*svc)(uint64_t)) {
    uint64_t g[32]={0}, ctr=0, ip=im->start;
    int eq=0;
    g[3]=arg;
    for (unsigned step=0;step<100000;step++) {
        if (!ppe_can_fetch(im,ip)) return 0;
        uint32_t w=be32(im->memory+ip);
        unsigned op=w>>26, t=w>>21&31, a=w>>16&31, b=w>>11&31;
        int d=(int16_t)w;
        uint64_t base=a?g[a]:0;
        ip+=4;
        switch (op) {
        case 14: case 15: g[t]=base+(uint64_t)d*(op==14?1:65536); break;
        case 24: case 25: case 26: case 27: {
            uint64_t value=(uint64_t)(w&65535) << ((op&1)*16);
            g[a]=op<26 ? g[t]|value : g[t]^value;
            break;
        }
        case 31:
            if ((w&0xfc0007ff)==0x7c000214) g[t]=g[a]+g[b];
            else if ((w&0xfc0007ff)==0x7c000038) g[a]=g[t]&g[b];
            else if ((w&0xfc0007ff)==0x7c000378) g[a]=g[t]|g[b];
            else if ((w&0xfc0007ff)==0x7c000278) g[a]=g[t]^g[b];
            else if ((w&0xfc0007ff)==0x7c0000f8) g[a]=~(g[t]|g[b]);
            else if ((w&0xfc0007ff)==0x7c000050) g[t]=g[b]-g[a];
            else if ((w&0xfc1fffff)==0x7c0903a6) ctr=g[t];
            else return 0;
            break;
        case 34: case 38: case 40: case 44:
        case 32: case 36: case 58: case 62: {
            unsigned size=(op==34||op==38)?1:(op==40||op==44)?2:op>=58?8:4;
            uint64_t at=base+d;
            if ((size==8 && (w&3)) || at>im->capacity || size>im->capacity-at) return 0;
            uint8_t *p=im->memory+at;
            if (op==34) g[t]=*p;
            else if (op==40) g[t]=be16(p);
            else if (op==32) g[t]=be32(p);
            else if (op==58) g[t]=be64(p);
            else for (unsigned j=0;j<size;j++) p[j]=g[t]>>(8*(size-1-j));
            break;
        }
        case 11:
            if (t!=1) return 0;
            eq=g[a]==(uint64_t)d;
            break;
        case 16:
            if ((w&3) || !((t==16 && a==0) || ((t==4 || t==12) && a==2))) return 0;
            if (t==16?--ctr:(t==12?eq:!eq)) ip=ip-4+d;
            break;
        case 17:
            if (!svc || w!=0x44000002) return 0;
            svc(g[11]); break;
        case 19: return w==0x4e800020;
        default: return 0;
        }
    }
    return 0;
}
#endif
