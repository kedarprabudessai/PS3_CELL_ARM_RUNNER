// AArch64 differential driver. Run only with our trusted assembled fixtures.
#include "ppe_cpu.h"
#define SPU_STANDALONE
#include "runtime.h"

asm(".pushsection .rodata\n.global scalar,scalar_end,inputs\n"
    "scalar: .incbin \"tests/scalar.elf\"\nscalar_end:\n"
    "inputs: .incbin \"build/input.bin\"\n.popsection");
extern B scalar[],scalar_end[],inputs[];
static B memory[0x80000];
static PpeImage program;
static B *addr(L x,U bytes){MUST(x<=sizeof memory-bytes);return memory+x;}
static L get64(B *p){return be64(p);}
static void put64(B *p,L x){put(p,x>>32);put(p+4,x);}
#include "scalar.h"

void *memcpy(void *dst,const void *src,L n){
    for(L j=0;j<n;j++)((B*)dst)[j]=((const B*)src)[j];
    return dst;
}
void *memset(void *dst,int value,L n){
    for(L j=0;j<n;j++)((B*)dst)[j]=value;
    return dst;
}
int memcmp(const void *a,const void *b,L n){
    for(L j=0;j<n;j++)if(((const B*)a)[j]!=((const B*)b)[j])return 1;
    return 0;
}
static void scalar_test(B *input){
    B saved[96];
    for(U mode=0;mode<2;mode++){
        memcpy(memory+0x30000,input,16);
        memset(memory+0x30010,0xa5,80);
        memset(memory+sizeof memory-8,0xa5,8);
        if(!mode)MUST(ppe_execute(&program,0,0));
        else ppe(0);
        MUST(!memcmp(input,memory+sizeof memory-8,8));
        if(!mode)memcpy(saved,memory+0x30000,96);
        else MUST(!memcmp(saved,memory+0x30000,96));
    }
    emit(saved,96);
}
static void vector_test(B *input){
    State *s=states;
    reset(s,0);
    memcpy(ls+sizeof ls-16,input,16);
    memcpy(ls+4096,input+16,16);
    memset(ls+4112,0xa5,112);
    memset(ls,0xa5,16);
    memcpy(&gold,s,sizeof gold);
    MUST(execute(&gold)==8192);
    MUST(guests[0].fn(s)==8192);
    MUST(!memcmp(&gold,s,sizeof gold));
    MUST(!memcmp(ls,ls+4208,16));
    emit(ls+4112,112);
}
void run(void){
    State *s=states;
    MUST(ppe_load(&program,memory,sizeof memory,scalar,(uintptr_t)scalar_end-(uintptr_t)scalar));
    MUST(load(s,guests[0].data,guests[0].size));
    for(U i=0;i<256;i++){
        scalar_test(inputs+i*32);
        vector_test(inputs+i*32);
    }
    // Unknown instructions and a word crossing the end of PPE memory.
    reset(s,0);put(ls+entry,0xffffffff);MUST(execute(s)==-4);
    put(memory+program.start,0xffffffff);MUST(!ppe_execute(&program,0,0));
    put(memory+program.start,0x3ca00008); // lis 5,8
    put(memory+program.start+4,0x80c5ffff); // lwz 6,-1(5)
    MUST(!ppe_execute(&program,0,0));
    emit((B*)"PASS",4);
    quit(0);
}
