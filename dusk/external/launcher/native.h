// Loaded once per guest process. The library never links the interpreter.
#include <jni.h>
typedef struct {int width,height,stride,format; B *bits; U reserved[6];} Screen;
extern void *ANativeWindow_fromSurface(JNIEnv*,jobject);
extern int ANativeWindow_setBuffersGeometry(void*,int,int,int);
extern int ANativeWindow_lock(void*,Screen*,void*);
extern int ANativeWindow_unlockAndPost(void*);
extern void ANativeWindow_release(void*);
extern int snprintf(char*,L,const char*,...);
static L mono_ms(void){
    L ts[2]={0,0};
    extern int clock_gettime(int,L*);
    clock_gettime(1,ts);
    return ts[0]*1000L+(ts[1]/1000000L);
}
extern int __android_log_print(int,const char*,const char*,...);
#include "profile.h"
JNIEXPORT jint JNICALL Java_org_cellarmlab_player_Player_pcm(JNIEnv *env,jclass cls,jshortArray out){
    U n=pcm_used;
    if(n&&(*env)->GetArrayLength(env,out)>=(int)n){
        (*env)->SetShortArrayRegion(env,out,0,n,pcm_fifo);
        pcm_used=0;return n;
    }
    return 0;
}
static int launched;
static void *window;
static jstring message(JNIEnv *env,const char *s){return (*env)->NewStringUTF(env,s);}
JNIEXPORT jstring JNICALL Java_org_cellarmlab_player_Player_attach(JNIEnv *env,jclass cls,jobject surface){
    if(window)ANativeWindow_release(window);
    window=surface?ANativeWindow_fromSurface(env,surface):0;
    if(surface&&(!window||ANativeWindow_setBuffersGeometry(window,1280,720,1)))
        return message(env,"Android could not set up a 720p display.");
    return 0;
}
static jstring result(JNIEnv *env,int ok,L fault){
    if(ok==2&&flipped)return 0;
    char note[240];
    if(ok==1)snprintf(note,sizeof note,"Program returned after %lu operations.\n\n%s",(L)initial.retired,terminal);
    else if(fault==0)snprintf(note,sizeof note,"Startup rejected. Unsupported segment, import or thread layout.");
    else {
        U word=ppe_can_fetch(&image,fault)?get(mainmem+fault):0;
        if(word==0x44000002&&fault>=BRIDGE&&fault<BRIDGE+32*functions){
            U i=(fault-BRIDGE)/32;
            char name[65]={0};
            for(U j=0;j<64&&imports[i].name[j];j++){
                B symbol=imports[i].name[j];name[j]=(symbol>=32&&symbol<127)?symbol:'?';
            }
            snprintf(note,sizeof note,"Unsupported call or arguments\n%s  -  %08x\nPC %08lx · %lu ops",name,imports[i].nid,fault,(L)initial.retired);
        }else if(word==0x44000002)snprintf(note,sizeof note,"Unsupported system call or arguments: %lu\nPC %08lx",last_svc,fault);
        else snprintf(note,sizeof note,"Execution stopped\nPC %08lx   Instruction %08x\n%lu operations",fault,word,(L)initial.retired);
    }
    return message(env,note);
}
JNIEXPORT jstring JNICALL Java_org_cellarmlab_player_Player_step(JNIEnv *env,jclass cls,jobject data,jint input,jint fd,jint stick){
    left_stick=stick&0x00ff00ff;
    disc_fd=fd;
    buttons=input;
    int ok;L fault=0;
    if(!launched){
        if(!data)return message(env,"Missing executable.");
        jlong n=(*env)->GetDirectBufferCapacity(env,data);
        B *src=(*env)->GetDirectBufferAddress(env,data);
        if(!src||n<64||n>=sizeof file)return message(env,"Invalid size. Use an executable smaller than 32 MiB.");
        memcpy(file,src,n);
        int self=be32(file)==0x53434500;
        int accepted=self?load_self(n,1):ppe_load_entry(&image,mainmem,sizeof mainmem,file,n,1);
        if(!accepted)accepted=self?load_self(n,0):ppe_load_entry(&image,mainmem,sizeof mainmem,file,n,0);
        if(!accepted)return message(env,"Cannot load this executable. Only supported big-endian PowerPC64 ELF and unencrypted developer SELF layouts can run.");
        if(image.prx_size)warm_jit();
        launched=1;
        ok=probe();fault=last_fault;
    }else if(image.prx_size){
        static int seen_3d;
        if(!seen_3d&&rsx_3d_tris>100)seen_3d=1;
        if(seen_3d){
            rsx_skip_draw=0;
            L t0=mono_ms();
            for(int round=0;round<8;round++){
                ok=run_ppu_threads(&initial,&fault);
                if(ok!=3||mono_ms()-t0>=30)break;
            }
        }else{
            L t0=mono_ms();
            static L next_draw_ms;
            static int need_draw;
            for(int round=0;round<32;round++){
                rsx_skip_draw=!need_draw;
                ok=run_ppu_threads(&initial,&fault);
                if(ok==2&&flipped){
                    if(need_draw==1){
                        L d_ms=mono_ms()-t0;
                        next_draw_ms=mono_ms()+(d_ms>30?d_ms*2:60);
                        need_draw=0;
                        break;
                    }
                    flipped=0;ok=3;
                    if(need_draw==2){need_draw=1;continue;}
                    if(mono_ms()>=next_draw_ms){need_draw=2;continue;}
                }else if(ok!=3)break;
                if(mono_ms()-t0>=45)break;
            }
            rsx_skip_draw=0;
        }
    }else ok=ppe_resume(&image,0,0,startup_call,&fault,&initial);
    if(ok==3)return message(env,"");
    if(ok!=2||!flipped)return result(env,ok,fault);
    if(!window)return message(env,"Display disconnected.");
    L begin=mono_ms();
    Screen buf={0};
    if(ANativeWindow_lock(window,&buf,0))return message(env,"Cannot lock the display surface.");
    int valid=buf.width==1280&&buf.height==720&&buf.stride>=1280&&buf.format==1;
    if(valid){
        const U *s=(const U*)(vram+display[flipped-1]);
        extern int gpu_scanout(const U*,U*,int);
        // Use the first frame for Vulkan validation. Later CPU-resident frames
        // can be packed directly into the window without another queue wait.
        static U validated;
        if(validated++||!gpu_scanout(s,(U*)buf.bits,buf.stride))
        for(int y=0;y<720;y++){
            U *dst=(U*)(buf.bits+4*y*buf.stride);
            for(int x=0;x<1280;x++,s++)dst[x]=(*s>>8)|0xff000000u;
        }
    }
    flipped=0;
    if(ANativeWindow_unlockAndPost(window)||!valid)return message(env,"Frame presentation failed.");
    report_frame(begin);
    return 0;
}
