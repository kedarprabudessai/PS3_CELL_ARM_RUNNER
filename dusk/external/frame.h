// Android arm64 NativeActivity ABI prefix. All callbacks use the main looper.
typedef struct Activity Activity;
typedef void (*Callback)(Activity*,void*);
typedef struct {
 void (*start)(Activity*),(*resume)(Activity*);
 void *(*save)(Activity*,L*);
 void (*pause)(Activity*),(*stop)(Activity*),(*destroy)(Activity*);
 void (*focus)(Activity*,int);
 Callback created,resized,redraw,removed,input,detach;
 Callback contentRectChanged;
} Callbacks;
struct Activity {Callbacks *callbacks;};
typedef struct {int width,height,stride,format; B *bits; U reserved[6];} Buffer;
extern int ANativeWindow_setBuffersGeometry(void*,int,int,int);
extern int ANativeWindow_lock(void*,Buffer*,void*);
extern int ANativeWindow_unlockAndPost(void*);
asm(".pushsection .rodata\n.global input_begin,input_end\n.hidden input_begin,input_end\ninput_begin: .incbin \"build/frame.self\"\ninput_end:\n.popsection");
extern B input_begin[],input_end[];
extern void *AChoreographer_getInstance(void),*ALooper_forThread(void);
extern void AChoreographer_postFrameCallback(void*,void(*)(long,void*),void*);
extern void AInputQueue_attachLooper(void*,void*,int,int(*)(int,int,void*),void*);
extern void AInputQueue_detachLooper(void*),AInputQueue_finishEvent(void*,void*,int);
extern int AInputQueue_getEvent(void*,void**),AInputEvent_getType(void*),AMotionEvent_getAction(void*);
extern float AMotionEvent_getX(void*,L),AMotionEvent_getY(void*,L);
extern int ANativeWindow_getWidth(void*),ANativeWindow_getHeight(void*);
static int started,active,queued,failed,width,height;
static U held,pending,frames;
static long stamp;
static void *surface;
#define TRACE(...) __android_log_print(4,"CellFrame",__VA_ARGS__)
static void tick(long now,void *unused);
static void schedule(void){
    if(!queued&&active&&surface&&!failed){
        queued=1;
        AChoreographer_postFrameCallback(AChoreographer_getInstance(),tick,0);
    }
}
static void tick(long now,void *unused){
    queued=0;
    if(!active||!surface||failed)return;
    buttons=pending?pending:held;
    pending=0;
    int ok;
    L fault=0;
    if(!started){
        started=1;
        L n=(L)input_end-(L)input_begin;
        if(n>=sizeof file){failed=1;return;}
        memcpy(file,input_begin,n);
        ok=load_self(n,1)?probe():0;
    }else ok=ppe_resume(&image,0,0,startup_call,&fault,&initial);
    if(ok!=2||!flipped){
        failed=1;
        TRACE("stop frame=%u pc=%lx word=%08x",frames,fault,ppe_can_fetch(&image,fault)?get(mainmem+fault):0);
        return;
    }
    Buffer buf={0};
    if(ANativeWindow_lock(surface,&buf,0)){schedule();return;}
    if(buf.width==1280&&buf.height==720&&buf.format==1){
        B *src=vram+display[flipped-1];
        for(int y=0;y<720;y++){
            B *dst=buf.bits+4*y*buf.stride;
            for(int x=0;x<1280;x++,src+=4,dst+=4){
                dst[0]=src[1];dst[1]=src[2];dst[2]=src[3];dst[3]=255;
            }
        }
    }
    ANativeWindow_unlockAndPost(surface);
    if(!frames)stamp=now;
    frames++;
    if(frames%10==1){
        TRACE("frames=%u elapsed_ms=%ld buffer=%u",frames,(now-stamp)/1000000,flipped-1);
        stamp=now;
    }
    schedule();
}
static int input(int fd,int events,void *q){
    void *e;
    while(AInputQueue_getEvent(q,&e)>=0){
        int motion=AInputEvent_getType(e)==2;
        if(motion&&width&&height){
            int action=AMotionEvent_getAction(e)&255;
            float x=AMotionEvent_getX(e,0)/width,y=AMotionEvent_getY(e,0)/height;
            if(action==0||action==2){
#ifdef FLIGHT_APP
                if(x>.72f)held=y<.5f?8:4; // R1/L1
                else if(x<.16f)held=0x800000;
                else if(x>.56f)held=0x200000;
                else held=y<.5f?0x100000:0x400000;
#else
                held=x<.45f?(y<.5f?0x100000:0x400000):x>.85f&&y<.25f?32:64;
#endif
                if(!action){pending=held;TRACE("press %x frame=%u x=%d y=%d width=%d height=%d",held,frames,(int)(x*width),(int)(y*height),width,height);}
            }else if(action==1||action==3)held=0;
        }
        AInputQueue_finishEvent(q,e,motion);
    }
    return 1;
}
static void attach(Activity *a,void *q){AInputQueue_attachLooper(q,ALooper_forThread(),-1,input,q);}
static void detach(Activity *a,void *q){AInputQueue_detachLooper(q);held=pending=0;}
static void content_rect(Activity *a,void *data){
    const int *rect=data;
    if(rect[2]>1&&rect[3]>1){width=rect[2];height=rect[3];}
}
static void create(Activity *a,void *w){
    width=ANativeWindow_getWidth(w);height=ANativeWindow_getHeight(w);
    if(width<=1||height<=1){width=2160;height=1080;} // Zenfone before layout
    if(!ANativeWindow_setBuffersGeometry(w,1280,720,1)){surface=w;schedule();}
}
static void remove_window(Activity *a,void *w){surface=0;}
static void resume(Activity *a){active=1;schedule();}
static void pause_game(Activity *a){active=0;held=pending=0;}
void ANativeActivity_onCreate(Activity *a,void *saved,L size){
    Callbacks *cb=a->callbacks;
    cb->created=create;cb->removed=remove_window;
    cb->contentRectChanged=content_rect;
    cb->resume=resume;cb->pause=pause_game;
    cb->input=attach;cb->detach=detach;
}
