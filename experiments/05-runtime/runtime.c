typedef unsigned U;
typedef unsigned long L;
typedef unsigned char B;
typedef U V __attribute__((vector_size(16)));
#ifdef __aarch64__
static long call(long id,L a,L b,L c){
 register L x0 asm("x0")=a,x1 asm("x1")=b,x2 asm("x2")=c,x8 asm("x8")=id;
 asm volatile("svc 0":"+r"(x0):"r"(x1),"r"(x2),"r"(x8):"memory","cc");return x0;}
#define quit(n) call(93,n,0,0)
#define send(p,n) call(64,1,(L)(p),n)
#define clock(t) call(113,1,(L)(t),0)
asm(".global _start\n_start: b run");
#else
#include <unistd.h>
#include <time.h>
#define quit(n) _exit(n)
#define send(p,n) write(1,p,n)
#define clock(t) clock_gettime(CLOCK_MONOTONIC,(struct timespec*)(t))
void run(void);
int main(){run();}
#endif
#define MUST(x) do{if(!(x))quit(1+__LINE__%250);}while(0)
static L now(void){L t[2];MUST(!clock(t));return t[0]*1000000000+t[1];}
static void emit(B *p,L n){while(n){long k=send(p,n);MUST(k>0);p+=k;n-=k;}}
asm(".global elf1,e1,elf2,e2\n.pushsection .rodata\n.balign 16\nelf1: .incbin \"transform.elf\"\ne1:\n.balign 16\nelf2: .incbin \"registers.elf\"\ne2:\n.popsection");
extern B elf1[],elf2[],e1[],e2[];
static B ls[262144],ram[32768];
static V r[128];
static U fused,pc,entry,steps,mbox,inbox,ch[32],pending,ready,reads,writes;
static U get(B *p){U v;__builtin_memcpy(&v,p,4);return __builtin_bswap32(v);}
static void put(B *p,U v){v=__builtin_bswap32(v);__builtin_memcpy(p,&v,4);}
static U half(B *p){return p[0]*256+p[1];}
static int load(B *p,L n){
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
static void reset(U count){
 pc=entry;fused=0;steps=mbox=pending=ready=reads=writes=0;inbox=count;
 for(U i=0;i<128;i++)r[i]=(V){0};
 for(U i=0;i<32;i++)ch[i]=0;
}
static int wr(U a,U v){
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
static int execute(U fast){
 while(steps<2000000){
 U old=pc,w=get(ls+pc),op=w>>21,t=w&127,a=w>>7&127,b=w>>14&127;
 U s16=(short)(w>>7),s10=((w>>14&1023)^512)-512;
 if(fast&&w==0x18037fff&&pc<=sizeof ls-20&&get(ls+pc+4)==0x0f01ffff&&
 get(ls+pc+8)==0x4823bfff&&get(ls+pc+12)==0x1cffc78f&&get(ls+pc+16)==0x217ffe0f){
 fused++;U n=r[15][0];if(!n||n>(2000000-steps)/5)return -1;
 V x=r[127];for(U i=0;i<n;i++){x+=r[13];x=((x<<7)|(x>>25))^r[14];}
 r[127]=x;r[15]-=splat(n);pc=(pc+20)&0x3fffc;steps+=5*n;continue;}
 steps++;pc=(pc+4)&0x3fffc;
 if(w<16384)return w;
 if(op==0x0d){
 U val;if(a==29&&inbox){val=inbox;inbox=0;}
 else if(a==24&&ready){val=ready;ready=0;}else return -2;
 r[t]=(V){val,0,0,0};}
 else if(op==0x10d){if(!wr(a,r[t][0]))return -3;}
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
 else return -4;
 }return -1;
}
static B expected[16384];
static void tests(void){
 MUST(!load(elf1,50));MUST(!load(elf1,319));
 MUST(load(elf2,e2-elf2));
 reset(1);MUST(execute(0)==8192&&steps==129);
 for(U i=0;i<128;i++)for(U j=0;j<4;j++)MUST(r[i][j]==i-64);
 reset(1);put(ls+pc,~0u);MUST(execute(0)==-4);
 reset(1);MUST(wr(16,262144)&&wr(19,16)&&!wr(21,64));
 reset(1);MUST(wr(19,16)&&wr(21,64)&&wr(22,2)&&!wr(23,2));
 MUST(load(elf1,e1-elf1));reset(0);MUST(execute(0)==-2);
}
void run(void){
 tests();
 for(U rounds=1;rounds<=256;rounds*=16){
 U seed=7530;
 for(U i=0;i<4096;i++){
 U x=seed=seed*1664525+1013904223;put(ram+4*i,x);
 for(U j=0;j<rounds;j++){x+=91;x=((x<<7)|(x>>25))^0xfffffcfd;}
 put(expected+4*i,x);}
 for(U rep=0;rep<=9;rep++)for(U z=0;z<2;z++){
 U fast=(rep+z)&1;
 reset(rounds);
 for(U i=0;i<16384;i++){ls[4096+i]=0;ram[16384+i]=expected[i]^255;}
 L a=now();int rc=execute(fast);L elapsed=now()-a;
 MUST(fused==fast*1024);MUST(rc==8192&&mbox==8&&reads==1&&writes==1&&!ready&&!pending&&!inbox);
 for(U i=0;i<16384;i++)MUST(ram[16384+i]==expected[i]);
 L record[]={rounds,rep,fast,steps,elapsed,mbox,reads,writes};
 emit((B*)record,sizeof record);
 if(rep==9)emit(ram+16384,16384);
 }}
 quit(0);
}
