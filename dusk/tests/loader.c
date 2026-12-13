#include "ppe_cpu.h"

typedef unsigned long L;
typedef unsigned U;
static uint8_t memory[0x80000];
static PpeImage im;
static long syscall3(L nr,L first,L second,L third) {
    register L a asm("x0")=first,b asm("x1")=second,c asm("x2")=third,id asm("x8")=nr;
    asm volatile("svc 0":"+r"(a):"r"(b),"r"(c),"r"(id):"memory","cc");
    return a;
}
#define CHECK(expr) do { if (!(expr)) syscall3(93,__LINE__,0,0); } while(0)
asm(".global _start\n_start: b run\n.pushsection .data\n.global sample,end_sample\nsample: .incbin \"tests/offset.elf\"\nend_sample:\n.popsection");
extern uint8_t sample[],end_sample[];
static uint8_t *addr(L x,U width_bytes){ CHECK(x<=sizeof memory-width_bytes);return memory+x; }
static void put(uint8_t *p,U x){for(int j=0;j<4;j++)p[j]=x>>(24-8*j);}
#define get be32
#include "offset.h"
static void reject(size_t n) {
    memory[0x14000]=0xaa;
    im.start=77;
    CHECK(!ppe_load(&im,memory,sizeof memory,sample,n));
    CHECK(memory[0x14000]==0xaa && im.start==77);
}
void run(void){
    size_t n=(uintptr_t)end_sample-(uintptr_t)sample;
    reject(0);reject(63);reject(175);reject(0x2003);
    // Mutate one field at a time, restoring the original after rejection.
    unsigned offsets[]={0,4,5,19,24,31,32,55,64+8,64+40,120+16,120+32,120+55};
    for(unsigned i=0;i<sizeof(offsets)/sizeof(*offsets);i++){
        sample[offsets[i]]^=0xff;
        reject(n);
        sample[offsets[i]]^=0xff;
    }
    put(sample+28,0x30000);reject(n); // entry in data
    put(sample+28,0x14008);
    put(sample+120+20,0x14000);reject(n); // overlapping loads
    put(sample+120+20,0x30000);
    for(int i=0;i<2;i++){
        for(U j=0;j<20;j++)memory[0x30000+j]=0xee;
        CHECK(ppe_load(&im,memory,sizeof memory,sample,n));
        CHECK(im.start==0x14008 && be32(memory+0x30000)==33);
        for(U j=4;j<20;j++)CHECK(!memory[0x30000+j]);
        if(i==0)CHECK(ppe_execute(&im,0,0));
        else ppe(0);
        CHECK(be32(memory+0x30004)==42);
    }
    put(memory+im.start,0xffffffff);
    CHECK(!ppe_execute(&im,0,0));
    im.start=0x30000;
    CHECK(!ppe_execute(&im,0,0));
    const char msg[]="PASS: 19 malformed images, two fetch/decode guards, BSS and both ARM paths = 42\n";
    syscall3(64,1,(L)msg,sizeof(msg)-1);
    syscall3(93,0,0,0);
}
// Compiler-generated structure copies in the freestanding Linux test driver.
void *memcpy(void *dst,const void *src,size_t n){
    for(size_t i=0;i<n;i++)((uint8_t*)dst)[i]=((const uint8_t*)src)[i];
    return dst;
}
void *memset(void *dst,int value,size_t n){
    for(size_t i=0;i<n;i++)((uint8_t*)dst)[i]=value;
    return dst;
}
