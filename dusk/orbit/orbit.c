#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include "shaders.h"
typedef unsigned U;
typedef unsigned long L;
typedef unsigned char B;
extern float sinf(float),cosf(float);
extern int __android_log_print(int,const char*,const char*,...);
extern void abort(void);
#define LOG(...) __android_log_print(4,"Orbit16",__VA_ARGS__)
#define CHECK(x) do{if(!(x)){LOG("FAIL line %d: %s",__LINE__,#x);abort();}}while(0)
enum {W=960,H=540,CAP=25000};
static EGLDisplay display;
static EGLSurface surface;
static EGLContext context;
#ifdef TIDE
#define PROGRAMS 4
#else
#define PROGRAMS 2
#endif
static U program[PROGRAMS],vbo,texture;
static U shader(U type,const char *src){
 U s=glCreateShader(type);glShaderSource(s,1,&src,0);glCompileShader(s);
 int ok;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
 if(!ok){char msg[512];glGetShaderInfoLog(s,512,0,msg);LOG("%s",msg);}
 CHECK(ok);return s;
}
static void init(EGLNativeWindowType win){
 display=eglGetDisplay(EGL_DEFAULT_DISPLAY);CHECK(eglInitialize(display,0,0));
 EGLint attr[]={EGL_SURFACE_TYPE,win?EGL_WINDOW_BIT:EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,
 EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_DEPTH_SIZE,16,EGL_SAMPLE_BUFFERS,0,EGL_NONE};
 EGLConfig cfg;int n;CHECK(eglChooseConfig(display,attr,&cfg,1,&n)&&n);
 EGLint dim[]={EGL_WIDTH,W,EGL_HEIGHT,H,EGL_NONE}, ver[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
 surface=win?eglCreateWindowSurface(display,cfg,win,0):eglCreatePbufferSurface(display,cfg,dim);
 context=eglCreateContext(display,cfg,EGL_NO_CONTEXT,ver);
 CHECK(eglMakeCurrent(display,surface,surface,context));
 LOG("%s %s",glGetString(GL_RENDERER),glGetString(GL_VERSION));
 glDisable(GL_DITHER);glDepthFunc(GL_LESS);
 for(int i=0;i<PROGRAMS;i++){
 U p=program[i]=glCreateProgram();
 glAttachShader(p,shader(GL_VERTEX_SHADER,(i&1)?refv:vs));
 const char *fragment=(i&1)?reff:fs;
#ifdef TIDE
 if(i>=2)fragment=i==3?addref:addfs;
#endif
 glAttachShader(p,shader(GL_FRAGMENT_SHADER,fragment));
 glLinkProgram(p);int ok;glGetProgramiv(p,GL_LINK_STATUS,&ok);CHECK(ok);}
 glGenBuffers(1,&vbo);glBindBuffer(GL_ARRAY_BUFFER,vbo);
 for(L i=0;i<3;i++){glEnableVertexAttribArray(i);glVertexAttribPointer(i,4,GL_FLOAT,0,48,(void*)(16*i));}
 glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
 CHECK(!glGetError());
}
typedef struct {float pos[4],rgba[4],uv[4];} Vertex;
static Vertex mesh[CAP];
static U fifo[CAP*15],len;
#ifndef TIDE
static void emit(U x){CHECK(len<CAP*15);fifo[len++]=__builtin_bswap32(x);}
static void state(U addr,U x){emit((1<<18)|addr);emit(x);}
static void vec(U addr,float a,float b,float c,float d){
 emit((4<<18)|addr);union{float f[4];U u[4];} v={{a,b,c,d}};
 for(int i=0;i<4;i++)emit(v.u[i]);
}
static void begin(U depth){len=0;state(0xa74,depth);state(0x1808,5);}
#endif
static int replay(void){
 U count=0,stage=0,depth=0;
 for(U i=0;i<len;){
 U h=__builtin_bswap32(fifo[i++]),m=h&0xffff,n=h>>18;
 if(n>len-i||h&0x30000)return 0;
 if(n==1){
 U x=__builtin_bswap32(fifo[i++]);
 if(stage==0&&m==0xa74&&x<=1){depth=x;stage=1;}
 else if(stage==1&&m==0x1808&&x==5)stage=2;
 else if(stage==2&&m==0x1808&&!x&&i==len&&count&&count%3==0){
 if(depth)glEnable(GL_DEPTH_TEST);else glDisable(GL_DEPTH_TEST);
 glBufferData(GL_ARRAY_BUFFER,count*sizeof(Vertex),mesh,GL_STREAM_DRAW);return count;}
 else return 0;
 }else{
 if(n!=4||stage<2||count>=CAP||m!=(stage==2?0x1c30:stage==3?0x1c80:0x1c00))return 0;
 Vertex *v=mesh+count;float *dst=stage==2?v->rgba:stage==3?v->uv:v->pos;
 for(int j=0;j<4;j++){union{U u;float f;} t={__builtin_bswap32(fifo[i++])};dst[j]=t.f;}
 if(++stage==5){stage=2;count++;}
 }}
 return 0;
}
#ifndef TIDE
static void face(float x,float y,float z,float w,float h,float d,U rgb,float shade){
 for(int i=0;i<6;i++){
 int u=(0x16>>i)&1,v=(0x34>>i)&1;
 vec(0x1c30,(rgb>>16)*shade/255,((rgb>>8)&255)*shade/255,(rgb&255)*shade/255,1);
 vec(0x1c80,u,v,0,1);
 vec(0x1c00,x+w*u,y+h*v,z+d*(w?v:u),1);
 }}
static void box(float x,float y,float z,float r,float h,U c){
 face(x-r,y,z+r,2*r,h,0,c,.76f);face(x-r,y,z-r,2*r,h,0,c,.65f);
 face(x+r,y,z-r,0,h,2*r,c,.52f);face(x-r,y,z-r,0,h,2*r,c,.48f);
 face(x-r,y+h,z-r,2*r,0,2*r,c,1);face(x-r,y,z-r,2*r,0,2*r,c,.3f);}
static int city(void){
 U tex[16*16];for(int i=0;i<256;i++){
 int x=i%16,y=i/16;
 U b=(!x||!y||x==15||y==15)?170:((x/4+y/4)%2?255:228);
 tex[i]=0xff000000|b*0x10101;}
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,16,16,0,GL_RGBA,GL_UNSIGNED_BYTE,tex);
 begin(1);
 for(int x=-6;x<=6;x++)for(int z=-6;z<=6;z++){
 int r=x*x+z*z;if(r>41)continue;
 U t=(x+7)*73+(z+7)*31+x*z*13;
 float h=(t%8)*.09f;
 box(x,-1,z,.49f,1+h,r<28?0x27b6b0:0x336298);
 if(t%3==0&&r>5){
 float a=.6f+(t%9)*.26f;
 box(x,h,z,.37f,a,0x394274);box(x,h+a,z,.39f,.14f,t%2?0xff8859:0xffda79);}
 }
 for(int i=0;i<7;i++)box(0,.6f+i*.56f,0,1.32f-.16f*i,.56f,i%2?0xffb53f:0xff6945);
 box(0,4.8f,0,.32f,.64f,0xffed92);
 state(0x1808,0);int n=replay();CHECK(n);return n;
}
#endif
static void draw(int n,int ref,float a,int scene){
 int w,h;eglQuerySurface(display,surface,EGL_WIDTH,&w);eglQuerySurface(display,surface,EGL_HEIGHT,&h);
 glViewport(0,0,w,h);glClearColor(.045f,.065f,.16f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
 float c=cosf(a),s=sinf(a),k=2.4f*h/w;
 float cam[]={k*c,0,-k*s,0,-1.44f*s,1.92f,-1.44f*c,-1.92f,
 -.816f*s,-.612f,-.816f*c,17.972f,-.8f*s,-.6f,-.8f*c,19.6f};
 float id[]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
 U p=program[ref];glUseProgram(p);glUniform4fv(glGetUniformLocation(p,"rows"),4,scene?cam:id);
 glDrawArrays(GL_TRIANGLES,0,n);CHECK(!glGetError());}
#ifdef TIDE
#include "tide.h"
#elif !defined(APP)
extern long write(int,const void*,L);
extern void _exit(int);
asm(".global _start\n_start: b run");
static U pixels[W*H];
static void save(void *data,L size){
 B *p=data;while(size){long n=write(1,p,size);CHECK(n>0);size-=n;p+=n;}}
static void capture(int n,int ref,float a,int scene){
 draw(n,ref,a,scene);glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,pixels);CHECK(!glGetError());
 save(pixels,sizeof pixels);}
void run(void){
 init(0);
 U tex[]={0xff0000ff,0xff00ff00,0xffff0000,0xffffffff};
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,2,2,0,GL_RGBA,GL_UNSIGNED_BYTE,tex);
 for(int j=0;j<3;j++){
 begin(j!=2);
 for(int i=0;i<2;i++){
 int far=i^(j==1);face(-1,-1,far?.5f:-.5f,2,2,0,far?0:0xffffff,1);}
 state(0x1808,0);
 U keep=fifo[0];fifo[0]=0;CHECK(!replay());fifo[0]=keep;
 len--;CHECK(!replay());len++;
 CHECK(replay()==12);capture(12,0,0,0);}
 int n=city();
 for(int i=0;i<2;i++)for(int j=0;j<2;j++)capture(n,j,.54f+i*.68f,1);
 for(int i=0;i<16;i++)for(int j=0;j<2;j++)capture(n,j,i*.39269908f,1);
 save(fifo,len*4);_exit(0);}
#else
#include "activity.h"
#endif
