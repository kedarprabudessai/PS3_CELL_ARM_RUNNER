// Dusk guest CPU engines, isolated from EGL and Android callbacks.
#include "../runtime.h"
#include "../ppe_cpu.h"
#ifndef EXTERNAL
asm(".pushsection .rodata\n.global tide_start,tide_end\n.hidden tide_start,tide_end\ntide_start: .incbin \"build/tide.elf\"\ntide_end:\n.popsection");
extern B tide_start[],tide_end[];
#endif
enum { FIFO=0x60000, BYTES=3024*60+24, SOUND=0x90000 };
#ifdef EXTERNAL
#ifdef HOMEBREW_HIGH
static B mainmem[272*1024*1024];
#else
static B mainmem[64*1024*1024];
#endif
#else
static B mainmem[0xa0000],snapshot[sizeof mainmem];
#endif
static PpeImage image;
static int checking,stage;
static inline B *addr(L a,U n){MUST(a<=sizeof mainmem-n);return mainmem+a;}
static inline L get64(B *p){return ((L)get(p)<<32)|get(p+4);}
static inline void put64(B *p,L a){put(p,a>>32);put(p+4,a);}
#ifndef EXTERNAL
#include "../services.h"
#include "tide_ppe.h"

#endif
static void layer_job(U i){
        State *s=checking?&gold:states+i;
        memcpy(ram,mainmem+0x10000+i*16384,16384);
        reset(s,1);
        int result=checking?execute(s):guests[0].fn(s);
        U word;
        MUST(result==8192 && reads==1 && writes==1 && take_output(s,&word)
             && word==8 && !s->io.depth);
        memcpy(mainmem+0x40000+i*16384,ram+16384,16384);
}
#ifndef EXTERNAL
static void run_layers(void){
    MUST(stage==0);
    for(U i=0;i<6;i++)layer_job(i);
    stage=1;
}
static void submit_fifo(void){MUST(stage==1);stage=2;}
void boot_guest(void){
    MUST(ppe_load(&image,mainmem,sizeof mainmem,tide_start,(L)tide_end-(L)tide_start));
    for(int i=0;i<6;i++)MUST(load(states+i,guests[0].data,guests[0].size));
    MUST(load(&gold,guests[0].data,guests[0].size));
}
U guest_frame(U phase,U mode,void *out,L capacity,int verify){
    MUST(phase<120 && mode<2 && capacity>=BYTES);
    put(mainmem+SOUND+4,mode);
    U slot=phase+120*mode;
    stage=checking=0;
    ppe(slot);
    MUST(stage==2);
    if(verify){
        memcpy(snapshot,mainmem,sizeof mainmem);
        __builtin_memset(mainmem,0,sizeof mainmem);
        boot_guest();
        put(mainmem+SOUND+4,mode);
        stage=0;checking=1;
        MUST(ppe_execute(&image,slot*48,service) && stage==2);
        MUST(!memcmp(snapshot,mainmem,sizeof mainmem));
    }
    memcpy(out,mainmem+FIFO,BYTES);
    return get(mainmem+SOUND);
}
#endif
