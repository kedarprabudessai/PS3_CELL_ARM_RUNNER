extern void boot_guest(void);
extern U guest_frame(U,U,void*,L,int);
enum { N=3024, WORDS=15*N+6, SAMPLES=4800 };
static short pcm[SAMPLES];
static U pitch;
static void synth(U hz){
    CHECK(hz==440||hz==660);
    for(int i=0;i<SAMPLES;i++){
        float envelope=sinf(3.14159265f*i/SAMPLES);
        pcm[i]=(short)(1100*envelope*envelope*sinf(6.28318531f*i*hz/48000));
    }
}
static void setup(void){
    boot_guest();
    U tex[64];
    for(int i=0;i<64;i++)tex[i]=(i%8==0||i/8==0)?0xff181818:0xff999999;
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,8,8,0,GL_RGBA,GL_UNSIGNED_BYTE,tex);
}
static void tick(U phase,U mode,int verify){
    pitch=guest_frame(phase,mode,fifo,sizeof fifo,verify);
    CHECK(pitch==(mode?660:440));
    len=WORDS;
    CHECK(replay()==N);
}
#ifdef EXTERNAL
#include "runner.h"
#elif !defined(APP)
asm(".global _start\n_start: b run");
extern long write(int,const void*,L);
extern void _exit(int);
static U pixels[W*H];
static void save(void *p,L size){
    while(size){long n=write(1,p,size);CHECK(n>0);p=(B*)p+n;size-=n;}
}
void run(void){
    init(0);setup();
    for(U mode=0;mode<2;mode++){
        for(U phase=0;phase<120;phase++){
            tick(phase,mode,1);
            save(fifo,WORDS*4);
            draw(N,mode*2,.54f+phase*.02f,1);
            if(phase%30==0){
                glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
                CHECK(!glGetError());save(pixels,sizeof pixels);
                static U refpixels[W*H];
                draw(N,mode*2+1,.54f+phase*.02f,1);
                glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,refpixels);
                CHECK(!glGetError());
                for(U k=0;k<W*H;k++)CHECK(pixels[k]==refpixels[k]);
            }
        }
        synth(pitch);save(pcm,sizeof pcm);
    }
    _exit(0);
}
#else
#include "live.h"
#endif
