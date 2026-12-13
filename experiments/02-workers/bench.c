typedef unsigned long U;
typedef unsigned V __attribute__((vector_size(16)));
typedef float F __attribute__((vector_size(16)));
static V buf[16384] __attribute__((aligned(4096)));
static U out[512][5],n;
static inline long sys(long id,U a,U b,U c){
 register U x0 asm("x0")=a,x1 asm("x1")=b,x2 asm("x2")=c,x8 asm("x8")=id;
 asm volatile("svc 0":"+r"(x0):"r"(x1),"r"(x2),"r"(x8):"memory","cc");return x0;
}
static U now(void){U t[2]; if(sys(113,1,(U)t,0))sys(93,2,0,0);return t[0]*1000000000+t[1];}
static void rec(U k,U s,U e,U count){
 unsigned cpu=999;sys(168,(U)&cpu,0,0);
 U *r=out[n++];r[0]=k;r[1]=s;r[2]=e;r[3]=count;r[4]=cpu;
}
#define CHECK(x) if(!(x))sys(93,3,0,0)
#define N (1u<<22)
#define LOOP(op) for(unsigned i=0;i<N;i+=8)asm volatile(".rept 8\n " op " \n.endr":"+w"(a):"w"(b))
static void arithmetic(void){
 V a={1,2,3,4},b={3,5,7,9}; U s=now();
 LOOP("add %0.4s,%0.4s,%1.4s");rec(0,s,now(),N);
 for(unsigned i=0;i<4;i++)CHECK(a[i]==i+1+N*b[i]);
 a=(V){1,2,3,4};s=now();
 LOOP("mul %0.4s,%0.4s,%1.4s");rec(1,s,now(),N);
 for(unsigned i=0;i<4;i++){unsigned x=b[i];for(int j=0;j<22;j++)x*=x;CHECK(a[i]==(i+1)*x);}
 {F a={0,0,0,0},b={1,1,1,1};s=now();
 LOOP("fmla %0.4s,%1.4s,%1.4s");rec(2,s,now(),N);
 for(int i=0;i<4;i++)CHECK(a[i]==N);}
}
static const V step={1,2,3,4};
__attribute__((noinline)) static void sweep(unsigned size,unsigned passes,int mixed){
 for(unsigned j=0;j<passes;j++){
 for(unsigned i=0;i<size;i++){
 V a=buf[i]+step;
 if(mixed) a=(a<<1)|(a>>31);
 buf[i]=a;
 }
 asm volatile("":::"memory");
 }
}
static void memory(unsigned size,unsigned kind){
 for(unsigned i=0;i<size;i++)buf[i]=(V){i,i,i,i};
 U s=now();sweep(size,N/size,0); rec(kind,s,now(),N);
 for(unsigned i=0;i<size;i++)for(unsigned j=0;j<4;j++)CHECK(buf[i][j]==i+(j+1)*(N/size));
}
void run(U argc){
 int longrun=argc>1;
 for(int i=0;i<3;i++){arithmetic();memory(128,3);memory(16384,4);}
 U start=now(),s=start,t;
 do{
 U cnt=0;
 do{sweep(16384,64,1);cnt+=1048576;t=now();}while(t-s<500000000);
 rec(5,s,t,cnt);s=t;
 }while(t-start<(longrun?30000000000UL:3000000000UL));
 for(unsigned j=0;j<4;j++){
 unsigned x=(j+1)*256;
 for(U i=15;i<n;i++)for(U k=0;k<out[i][3]/16384;k++){x+=j+1;x=(x<<1)|(x>>31);}
 CHECK(buf[0][j]==x);
 }
 U len=n*40;long r=sys(64,1,(U)out,len);sys(93,r==len?0:4,0,0);
}
asm(".global _start\n_start: ldr x0,[sp]\nb run");
