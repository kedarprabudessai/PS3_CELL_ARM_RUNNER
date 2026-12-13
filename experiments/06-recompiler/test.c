typedef unsigned U;
typedef unsigned long L;
typedef unsigned char B;
typedef U V __attribute__((vector_size(16)));
static long call(long id,L a,L b,L c){
 register L x0 asm("x0")=a,x1 asm("x1")=b,x2 asm("x2")=c,x8 asm("x8")=id;
 asm volatile("svc 0":"+r"(x0):"r"(x1),"r"(x2),"r"(x8):"memory","cc");return x0;}
#define quit(n) call(93,n,0,0)
#define send(p,n) call(64,1,(L)(p),n)
#define clock(t) call(113,1,(L)(t),0)
asm(".global _start\n_start: b run");
#define MUST(x) do{if(!(x))quit(1+__LINE__%250);}while(0)
static L now(void){L t[2];MUST(!clock(t));return t[0]*1000000000+t[1];}
static void emit(B *p,L n){while(n){long k=send(p,n);MUST(k>0);p+=k;n-=k;}}
typedef struct {
B ls[262144],ram[32768];
V r[128];
U pc,entry,steps,mbox,inbox,ch[32],pending,ready,reads,writes;
} State;
static State states[6],gold;
#define ls (s->ls)
#define ram (s->ram)
#define r (s->r)
#define pc (s->pc)
#define entry (s->entry)
#define steps (s->steps)
#define mbox (s->mbox)
#define inbox (s->inbox)
#define ch (s->ch)
#define pending (s->pending)
#define ready (s->ready)
#define reads (s->reads)
#define writes (s->writes)
static U get(B *p){U v;__builtin_memcpy(&v,p,4);return __builtin_bswap32(v);}
static void put(B *p,U v){v=__builtin_bswap32(v);__builtin_memcpy(p,&v,4);}
static U half(B *p){return p[0]*256+p[1];}
static int load(State *s,B *p,L n){
 if(n<52||get(p)!=0x7f454c46||p[4]!=1||p[5]!=2||half(p+16)!=2||half(p+18)!=23||half(p+42)!=32)return 0;
 L off=get(p+28),num=half(p+44);entry=get(p+24);
 if(entry>=sizeof ls||entry%4||off+num*32>n)return 0;
 for(U i=0;i<sizeof ls;i++)ls[i]=0;
 int valid=0;
 for(U j=0;j<num;j++){B *h=p+off+j*32;if(get(h)!=1)continue;
 L start=get(h+4),addr=get(h+8),len=get(h+16),mem=get(h+20);
 if(len>mem||start+len>n||addr+mem>sizeof ls)return 0;
 for(U i=0;i<len;i++)ls[addr+i]=p[start+i];
 if((get(h+24)&1)&&entry>=addr&&entry+4<=addr+len)valid=1;}
 return valid;
}
static void reset(State *s,U count){
 pc=entry;steps=mbox=pending=ready=reads=writes=0;inbox=count;
 for(U i=0;i<128;i++)r[i]=(V){0};
 for(U i=0;i<32;i++)ch[i]=0;
}
static int wr(State *s,U a,U v){
 if(a==28){mbox=v;return 1;}
 if(a<16||a>23)return 0;
 if(a>=16&&a<=20&&pending)return 0;
 ch[a]=v;
 if(a==21){
 if(pending||(v!=32&&v!=64)||ch[17]||ch[20]>31||!ch[19]||ch[19]>16384||
 ((ch[16]|ch[18]|ch[19])&15)||ch[16]>sizeof ls-ch[19]||ch[18]>sizeof ram-ch[19])return 0;
 pending=v;}
 if(a==23){
 if(v!=2||!pending||ch[22]!=(1u<<ch[20]))return 0;
 B *l=ls+ch[16],*m=ram+ch[18];
 for(U i=0;i<ch[19];i++)if(pending==64)l[i]=m[i];else m[i]=l[i];
 if(pending==64)reads++;else writes++;pending=0;ready=ch[22];}
 return 1;
}
static V splat(U x){return (V){x,x,x,x};}
static int execute(State *s){
 while(steps<2000000){
 U old=pc,w=get(ls+pc),op=w>>21,t=w&127,a=w>>7&127,b=w>>14&127;
 U s16=(short)(w>>7),s10=((w>>14&1023)^512)-512;
 steps++;pc=(pc+4)&0x3fffc;
 if(w<16384)return w;
 if(op==0x0d){
 U val;if(a==29&&inbox){val=inbox;inbox=0;}
 else if(a==24&&ready){val=ready;ready=0;}else return -2;
 r[t]=(V){val,0,0,0};}
 else if(op==0x10d){if(!wr(s,a,r[t][0]))return -3;}
 else if(op==0x0c0)r[t]=r[a]+r[b];
 else if(op==0x241)r[t]=r[a]^r[b];
 else if(op==0x041)r[t]=r[a]|r[b];
 else if(op==0x3c0)r[t]=(V)(r[a]==r[b]);
 else if(op==0x078){U k=b&31;r[t]=(r[a]<<k)|(r[a]>>((-k)&31));}
 else if((op&~3)==0x204)r[t]=splat(s16);
 else if((op&~7)==0x0e0)r[t]=r[a]+splat(s10);
 else if((op&~7)==0x1a0||(op&~7)==0x120){
 B *p=ls+((r[a][0]+16*s10)&0x3fff0);
 if((op&~7)==0x1a0)r[t]=(V){get(p),get(p+4),get(p+8),get(p+12)};
 else for(U i=0;i<4;i++)put(p+4*i,r[t][i]);}
 else if((op&~3)==0x108||(op&~3)==0x100){
 if((r[t][0]!=0)==((op&~3)==0x108))pc=(old+4*s16)&0x3fffc;}
 else if(op==193)r[t]=r[a]&r[b];
 else if(op==705)r[t]=r[a]&~r[b];
 else if(op==64)r[t]=r[b]-r[a];
 else if(op==704)r[t]=(V)(r[a]>r[b]);
 else if(op==123)r[t]=(b&32)?splat(0):r[a]<<(b&31);
 else if(op==121)r[t]=((-b)&32)?splat(0):r[a]>>((-b)&31);
 else if((op&~7)==160)r[t]=r[a]&splat(s10);
 else if((op&~7)==544)r[t]=r[a]^splat(s10);
 else if((op&~7)==32)r[t]=r[a]|splat(s10);
 else if((op&~3)==400)pc=(old+4*s16)&0x3fffc;
 else return -4;
 }return -1;
}
static inline V receive(State *s,U channel){
 U v;if(channel==29){v=inbox;inbox=0;}else{MUST(channel==24);v=ready;ready=0;}
 MUST(v);return (V){v,0,0,0};}
static inline void transfer(State *s,V *reg,U address,int store){
 B *p=ls+(address&0x3fff0);
 for(U j=0;j<4;j++)if(store)put(p+j*4,(*reg)[j]);else (*reg)[j]=get(p+j*4);
}
#include "blocks.h"
extern int pthread_create(L*,void*,void*(*)(void*),void*),pthread_join(L,void**);
extern int pthread_barrier_init(void*,void*,U),pthread_barrier_wait(void*);
extern void *memcpy(void*,const void*,L);
extern int memcmp(const void*,const void*,L);
static U which,count,loops,exchange;
static L startbar[16],ringbar[16],threads[6];
static void setup(State *s,U id){
 MUST(load(s,guests[which].data,guests[which].size));
 U seed=7530+id;
 for(U i=0;i<4096;i++){seed=seed*1664525+1013904223;put(ram+4*i,seed);put(ram+16384+4*i,0);}
}
static void callguest(State *s,U mode){
 reset(s,count);
 int rc=mode?guests[which].fn(s):execute(s);
 MUST(rc==8192&&mbox==8&&reads==1&&writes==1&&!inbox&&!pending&&!ready);
}
static B *data(State *s){return ram;}
static void *worker(void *arg){
 L id=(L)arg;State *s=states+id;
 for(;;){
 pthread_barrier_wait(startbar);if(!loops)return 0;
 for(U i=0;i<loops;i++){
 callguest(s,1);
 if(exchange){
 pthread_barrier_wait(ringbar);
 memcpy(ram,data(states+(id+1)%6)+16384,16384);
 pthread_barrier_wait(ringbar);
 }}
 pthread_barrier_wait(startbar);
 }}
static void report(U mode,U rep,U n,L ns,U instructions){
 L a[]={which,count,mode,rep,n,ns,instructions};emit((B*)a,sizeof a);}
void run(){
 State *s=states;
 MUST(!pthread_barrier_init(startbar,0,7));MUST(!pthread_barrier_init(ringbar,0,6));
 for(L i=0;i<6;i++)MUST(!pthread_create(threads+i,0,worker,(void*)i));
 for(which=0;which<5;which++){
 for(count=4;count<=128;count*=32){
 for(U rep=0;rep<=7;rep++){
 setup(&gold,rep);callguest(&gold,0);
 for(U k=0;k<2;k++){
 U mode=(rep+k)&1;setup(s,rep);
 L a=now();callguest(s,mode);L b=now();
 MUST(!memcmp(s,&gold,sizeof gold));report(mode,rep,1,b-a,steps);
 if(rep==7&&mode)emit(ram+16384,16384);
 }}}
 count=128;loops=12;
 for(U rep=0;rep<=5;rep++)for(U k=0;k<3;k++){
 U mode=2+(k+rep)%3;exchange=mode==4;
 for(U i=0;i<6;i++)setup(states+i,i);
 L a=now();
 if(mode==2){for(U i=0;i<loops;i++)callguest(s,1);}
 else{pthread_barrier_wait(startbar);pthread_barrier_wait(startbar);}
 L b=now();
 report(mode,rep,loops,b-a,steps);
 for(U i=0;i<(mode==2?1:6);i++){
 if(exchange)MUST(!memcmp(data(states+i),data(states+(i+1)%6)+16384,16384));
 if(rep==5)emit(data(states+i)+16384,16384);
 }
 }}
 loops=0;pthread_barrier_wait(startbar);for(U i=0;i<6;i++)MUST(!pthread_join(threads[i],0));quit(0);
}
