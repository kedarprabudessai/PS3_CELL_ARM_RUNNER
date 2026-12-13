// Android arm64 NativeActivity ABI prefix. All callbacks use the main looper.
typedef struct Activity Activity;
typedef void (*Callback)(Activity*,void*);
typedef struct {
 void (*start)(Activity*),(*resume)(Activity*);
 void *(*save)(Activity*,L*);
 void (*pause)(Activity*),(*stop)(Activity*),(*destroy)(Activity*);
 void (*focus)(Activity*,int);
 Callback created,resized,redraw,removed,input,detach;
} Callbacks;
struct Activity {Callbacks *callbacks;};
extern void *AChoreographer_getInstance(void),*ALooper_forThread(void);
extern void AChoreographer_postFrameCallback(void*,void(*)(long,void*),void*);
extern void AInputQueue_attachLooper(void*,void*,int,int(*)(int,int,void*),void*);
extern void AInputQueue_detachLooper(void*),AInputQueue_finishEvent(void*,void*,int);
extern int AInputQueue_getEvent(void*,void**),AInputEvent_getType(void*),AMotionEvent_getAction(void*);
static int vertices,queued,frames,direction=1,active;
static long start,last;
static float angle=.54f;
static void frame(long now,void *data);
static void schedule(void){
 if(active&&vertices&&!queued){
 queued=1;AChoreographer_postFrameCallback(AChoreographer_getInstance(),frame,0);}
}
static void frame(long now,void *data){
 queued=0;
 if(!active||!vertices)return;
 if(!frames)start=last=now;
 angle+=direction*(now-last)*.00000000055f;last=now;
#ifdef TIDE
 live_tick(frames,direction,angle);
#else
 draw(vertices,0,angle,1);
#endif
 CHECK(eglSwapBuffers(display,surface));
 frames++;
 if(frames==1||frames%60==0)LOG("swaps=%d ms=%ld direction=%d angle=%.3f",frames,(now-start)/1000000,direction,angle);
 schedule();
}
static int poll_input(int fd,int events,void *q){
 void *event;
 while(AInputQueue_getEvent(q,&event)>=0){
 int motion=AInputEvent_getType(event)==2;
#ifdef TIDE
 if(AInputEvent_getType(event)==1&&AKeyEvent_getKeyCode(event)==96){
   motion=1;
   if(AKeyEvent_getAction(event)==0&&!AKeyEvent_getRepeatCount(event)){
     direction=-direction;LOG("button A frame=%d direction=%d",frames,direction);}
 }else
#endif
 if(motion&&AMotionEvent_getAction(event)==0){
 direction=-direction;LOG("touch frame=%d direction=%d",frames,direction);}
 AInputQueue_finishEvent(q,event,motion);}
 return 1;
}
static void attach(Activity *a,void *q){AInputQueue_attachLooper(q,ALooper_forThread(),-1,poll_input,q);}
static void detach(Activity *a,void *q){AInputQueue_detachLooper(q);}
static void resume(Activity *a){active=1;frames=0;schedule();}
static void pause_render(Activity *a){active=0;}
static void created(Activity *a,void *window){
 init(window);
#ifdef TIDE
 setup();vertices=N;audio_start();
#else
 vertices=city();
#endif
 frames=0;
 int w,h;eglQuerySurface(display,surface,EGL_WIDTH,&w);eglQuerySurface(display,surface,EGL_HEIGHT,&h);
 LOG("window %dx%d vertices=%d",w,h,vertices);schedule();}
static void removed(Activity *a,void *window){
#ifdef TIDE
 audio_stop();
#endif
 vertices=0;eglMakeCurrent(display,0,0,0);eglDestroySurface(display,surface);
 eglDestroyContext(display,context);eglTerminate(display);}
void ANativeActivity_onCreate(Activity *a,void *saved,L size){
 Callbacks *cb=a->callbacks;cb->resume=resume;cb->pause=pause_render;
 cb->created=created;cb->removed=removed;cb->input=attach;cb->detach=detach;}
