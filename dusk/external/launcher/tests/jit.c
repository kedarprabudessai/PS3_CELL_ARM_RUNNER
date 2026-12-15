// Differential test against the actual interpreter on an ARM64 Android device.
#include "../../../ppe_cpu.h"
#include "../../../ppe_jit.h"
extern int __android_log_print(int,const char*,const char*,...);
#define SAY(...) __android_log_print(4,"CellTest",__VA_ARGS__)
static uint32_t seed=721;
static uint32_t next(void){return seed=1664525*seed+1013904223;}
static int run(void){
    uint32_t code[24];
    PpeImage im={.memory=(uint8_t*)code,.capacity=sizeof(code),.count=1};
    im.segments[0].file_size=sizeof(code);im.segments[0].flags=1;
    static const uint32_t ops[]={7u<<26,14u<<26,15u<<26,24u<<26,25u<<26,26u<<26,27u<<26,
        0x7c000214,0x7c000050,0x7c000038,0x7c000378,0x7c000278,0x7c0001d2,
        0x10000404,0x10000444,0x10000484,0x100004c4,0x10000504,0x1000000a,0x1000004a,0x10000404,0x10000484,
        0x7c0007b4,0x7c000734,21u<<26,30u<<26};
    for(unsigned trial=0;trial<4096;trial++){
        PpeContext ref={0};
        for(unsigned i=0;i<32;i++){
            ref.regs[i]=((uint64_t)next()<<32)|next();
            for(unsigned k=0;k<16;k++)ref.vr[i][k]=next()>>24;
        }
        PpeContext out=ref;
        for(unsigned j=0;j<24;j++){
            unsigned kind=(next()>>8)%26;
            uint32_t w=ops[kind]|(next()&(kind<7?0x03ffffff:kind==24?0x03fffffe:kind==25?0x03ffffe6:0x03fff800));
            code[j]=__builtin_bswap32(w);
        }
        JitSlot slot={0};
        unsigned n=jit_compile(&slot,im.memory,24);
        if(!n){SAY("compile failed %u",trial);return 2;}
        uint64_t fault=0;
        if(ppe_resume_slice(&im,0,0,0,&fault,&ref,n)!=3)return 3;
        slot.fn(out.regs,out.vr);
        if(__builtin_memcmp(ref.regs,out.regs,sizeof(ref.regs))||__builtin_memcmp(ref.vr,out.vr,sizeof(ref.vr))){
            SAY("Differential mismatch trial %u",trial);return 4;
        }
    }
    PpeContext ctx={0};
    for(unsigned i=0;i<24;i++)code[i]=__builtin_bswap32(0x38630001u);
    code[5]=0;
    for(int i=0;i<31;i++)if(jit_try(im.memory,0,24,24,ctx.regs,ctx.vr))return 5;
    if(jit_try(im.memory,0,24,24,ctx.regs,ctx.vr)!=5||ctx.regs[3]!=5)return 6;
    if(jit_try(im.memory,0,24,4,ctx.regs,ctx.vr))return 7;
    code[1]=0;
    if(jit_try(im.memory,0,24,24,ctx.regs,ctx.vr)||jit_invalid!=1)return 8;
    SAY("PASS 4096 blocks, %u vector operations, fallback, budget, invalidation",jit_vectors);
    return 0;
}
void _start(void){
    register long status __asm__("x0")=run();
    register long call __asm__("x8")=94;
    __asm__ volatile("svc 0"::"r"(status),"r"(call):"memory");
}
