// Android API 26+, PCM16 mono. Nonblocking writes on the render loop.
extern int AKeyEvent_getKeyCode(void*),AKeyEvent_getAction(void*),AKeyEvent_getRepeatCount(void*);
extern int AAudio_createStreamBuilder(void**),AAudioStreamBuilder_delete(void*);
extern void AAudioStreamBuilder_setFormat(void*,int),AAudioStreamBuilder_setChannelCount(void*,int);
extern void AAudioStreamBuilder_setSampleRate(void*,int);
extern int AAudioStreamBuilder_openStream(void*,void**),AAudioStream_requestStart(void*);
extern int AAudioStream_close(void*),AAudioStream_write(void*,const void*,int,long);
extern long AAudioStream_getFramesRead(void*);
static void *audio;
static int cursor=SAMPLES,previous=-1;
static void audio_start(void){
    void *builder=0;
    CHECK(!AAudio_createStreamBuilder(&builder));
    AAudioStreamBuilder_setFormat(builder,1);
    AAudioStreamBuilder_setChannelCount(builder,1);
    AAudioStreamBuilder_setSampleRate(builder,48000);
    CHECK(!AAudioStreamBuilder_openStream(builder,&audio));
    AAudioStreamBuilder_delete(builder);
    CHECK(!AAudioStream_requestStart(audio));
    previous=-1;cursor=SAMPLES;
}
static void audio_stop(void){
    if(audio)AAudioStream_close(audio);
    audio=0;
}
static void live_tick(int frame_index,int dir,float angle){
    int mode=dir<0;
    tick(frame_index%120,mode,0);
    if(mode!=previous){
        if(previous!=-1){synth(pitch);cursor=0;}
        previous=mode;
        LOG("guest mode=%d pitch=%u vertices=%d",mode,pitch,N);
    }
    if(cursor<SAMPLES){
        int sent=AAudioStream_write(audio,pcm+cursor,SAMPLES-cursor,0);
        CHECK(sent>=0);cursor+=sent;
        if(cursor==SAMPLES)LOG("PCM submitted=%d",cursor);
    }
    if(frame_index%60==0)LOG("audio frames read=%ld",AAudioStream_getFramesRead(audio));
    draw(N,mode*2,angle,1);
}
#include "../orbit/activity.h"
