#include "../tide/guest.c"
extern long read(int,void*,L),write(int,const void*,L);
extern int printf(const char*,...),fflush(void*),pthread_barrier_destroy(void*);
static B file[32*1024*1024];
static L barrier[16],threads[6];
static U workers,stopping;
static void *work(void *arg){
    for(;;){
        pthread_barrier_wait(barrier);
        if(stopping)return 0;
        for(U i=(L)arg;i<6;i+=workers)layer_job(i);
        pthread_barrier_wait(barrier);
    }
}
void pool(U n){
    if(workers>1){
        stopping=1;pthread_barrier_wait(barrier);
        for(U i=0;i<workers;i++)MUST(!pthread_join(threads[i],0));
        MUST(!pthread_barrier_destroy(barrier));
    }
    workers=n;stopping=0;
    if(n>1){
        MUST(n<=6&&!pthread_barrier_init(barrier,0,n+1));
        for(L i=0;i<n;i++)MUST(!pthread_create(threads+i,0,work,(void*)i));
    }
}
static int lab(L *regs){
    if(regs[11]==1&&stage==0){
        if(workers==1)for(U i=0;i<6;i++)layer_job(i);
        else {pthread_barrier_wait(barrier);pthread_barrier_wait(barrier);}
        stage=1;
    }else if(regs[11]==2&&stage==1)stage=2;
    else return -1;
    return 0;
}
#include "key.h"
static int fast;
static void service(L id){
    L regs[32]={0};
    regs[11]=id;
    MUST(!lab(regs));
}
#include "tide_ppe.h"
int enable_cache(int request){
    fast=request && image.start==cached_start && image.count==2 &&
         image.segments[0].address==cached_start && image.segments[0].file_size==sizeof cached_code &&
         (image.segments[0].flags&1) && !memcmp(mainmem+cached_start,cached_code,sizeof cached_code);
    return fast;
}
#include "memory_service.h"
#include "launcher/disc.h"
void select_disc3(void){disc_fd=3;}
#ifdef LIBRARY_APP
static char terminal[256];
static U terminal_len;
static L last_svc;
#endif
#include "threads.h"
static int os(L *g){
#ifdef LIBRARY_APP
    last_svc=g[11];
#endif
    if(disc_fd>=0&&(g[11]==801||g[11]==802||g[11]==804||g[11]==808||
        (g[11]==809&&g[3]>2)||g[11]==818))return disc_call(g[11],g);
#ifdef HOMEBREW_HIGH
    printf("svc %lu args %lx %lx %lx %lx %lx\n",g[11],g[3],g[4],g[5],g[6],g[7]);
    if(g[11]==330)return reserve_address(g);
    if(g[11]==337)return search_map(g);
#endif
    switch(g[11]){
    case 141:{ // cooperative microsecond sleep
        if(g[3]>60000000)return -1;
        wake[active]=monotonic_us()+g[3];g[3]=0;return SWITCH;
    }
    case 41:return active?1:-1;
    case 43:g[3]=0;return started_threads>1?SWITCH:0;
    case 47:case 48:{
        U index=g[3]-THREAD_BASE;
        if(index>=started_threads)return -1;
        if(g[11]==47){
            if(g[4]>3071)return -1;
            prio[index]=g[4];
        }else{
            B *dst=ppe_data(&image,g[4],4);
            if(!dst||!g[4]||(g[4]&3))return -1;
            put(dst,prio[index]);
        }
        g[3]=0;return 0;
    }
    case 809: { // fstat, console character device
        B *st=ppe_data(&image,g[4],52);if(!st||g[3]>2)return -1;
        __builtin_memset(st,0,52);put(st,0020666);put(st+48,4096);g[3]=0;return 0;
    }
    case 801: // no writable guest filesystem
        g[3]=0x80010026u; return 0;
    case 348:case 349:case 352:return memory_call(g);
    case 1:g[3]=0x1000100;break; // synthetic process ID
    case 147:g[3]=80000000;break;
    case 403:{
        L p=g[4],n=g[5],written=g[6];
        B *src=ppe_data(&image,p,n<=1024?n:1);
        if(g[3]>15||n>1024||!src||written>sizeof mainmem-4)return -1;
#ifdef LIBRARY_APP
        for(L i=0;i<n&&terminal_len+1<sizeof terminal;i++){
            B c=src[i];
            terminal[terminal_len++]=(c==10||(c>=32&&c<127))?c:'?';
        }
#else
        if(write(1,src,n)!=(long)n)return -1;
#endif
        put(mainmem+written,n);g[3]=0;break;
    }
    default:printf("unsupported syscall %lu\n",g[11]);return -1;
    }
    return 0;
}
#include "relay/process.h"
int run_process(void){return relay();}
#include "self_loader.h"
int read_guest(int descriptor){
    L n=0;
    while(n<sizeof file){
        long got=read(0,file+n,sizeof file-n);
        if(got<0)return 0;
        if(!got)break;
        n+=got;
    }
    if(n>=sizeof file)return 0;
    if(n>=4&&be32(file)==0x53434500)return load_self(n,descriptor);
    return ppe_load_entry(&image,mainmem,sizeof mainmem,file,n,descriptor);
}
#include "retail.h"
#define initial contexts[0]
static int run_threads(L *fault){
    for(U n=0;n<1024;n++){
        int status=ppe_resume(&image,0,0,startup_call,fault,contexts+active);
        if(status==1&&active)ended[active]=1;
        else if(status!=SWITCH)return status;
        if(!schedule_next())return 0;
    }
    return 0;
}
static L total_ops(void){
    L sum=0;for(U i=0;i<started_threads;i++)sum+=contexts[i].retired;
    return sum;
}
#ifdef LIBRARY_APP
static L last_fault;
#endif
int probe(void){
    heap_init();
    L fault=0;
    initial=(PpeContext){.ip=image.start,.lr=~0UL};
    initial.regs[2]=image.toc;
    if(image.prx_size){
        for(U i=0;i<image.count;i++)
            if(image.segments[i].address+image.segments[i].memory_size>BRIDGE)return 0;
        initial.regs[1]=sizeof mainmem-128;
        if(!init_args(&initial)){printf("PRX startup rejected\n");return 0;}
        printf("startup entry=%lx toc=%lx stack=%lx\n",image.start,image.toc,initial.regs[1]);
    }
    int ok=image.prx_size?run_threads(&fault):ppe_resume(&image,0,0,os,&fault,&initial);
#ifdef LIBRARY_APP
    last_fault=fault;
#endif
#ifdef PAD_SMOKE_TEST
    // Alternate confirmation and release, then hold Up during the rally.
    for(int i=1;ok==2&&i<2600;i++){
        buttons=i==1||i==3?64:i>=6&&i<10?0x100000:0;
        ok=run_threads(&fault);
    }
#endif
#ifdef HOMEBREW_HIGH
    report_fifo();
#endif
    if(image.prx_size)printf("completed interpreter operations=%lu\n",total_ops());
    if(!ok)printf("stopped at pc=%lx word=%08x\n",fault,ppe_can_fetch(&image,fault)?get(mainmem+fault):0);
    return ok;
}
void boot_guest(void){
    for(int i=0;i<6;i++)MUST(load(states+i,guests[0].data,guests[0].size));
}
U guest_frame(U phase,U mode,void *out,L capacity,int verify){
    MUST(workers&&capacity>=BYTES);
    put(mainmem+SOUND+4,mode);stage=0;
    if(fast && !memcmp(mainmem+cached_start,cached_code,sizeof cached_code))
        ppe(phase+mode*120);
    else MUST(ppe_run(&image,(phase+mode*120)*48,0,lab,0));
    MUST(stage==2);
    memcpy(out,mainmem+FIFO,BYTES);
    return get(mainmem+SOUND);
}
#ifdef FRAME_ACTIVITY
#include "frame.h"
#endif
#ifdef LIBRARY_APP
#include "launcher/native.h"
#endif
