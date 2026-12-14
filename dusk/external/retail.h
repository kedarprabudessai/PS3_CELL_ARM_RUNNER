#include "modules.h"
#ifdef HOMEBREW_HIGH
#include "gcm.h"
#endif
// Diagnostic startup for direct observation of the first unresolved import.
// Reserve the top 4 MiB for import descriptors, TLS, arguments and stack.
enum { MAX_IMPORTS=1024, TLS_BASE=BRIDGE+0x10000, ARGS=BRIDGE+0x30000 };
static struct { B name[64]; U nid; } imports[MAX_IMPORTS];
static U functions;
static int retail_imports(void){
    if(image.count>=PPE_MAX_LOADS||image.prx_size<40||!mapped(image.prx,image.prx_size,4))return 0;
    B *param=mainmem+image.prx;
    L begin=get(param+24),end=get(param+28);
    if(get(param+4)!=0x1b434cec||begin>=end||!mapped(begin,end-begin,4))return 0;
    U modules=0;
    for(L at=begin;at<end;at+=44){
        B *lib=mainmem+at;
        if(end-at<44||*lib!=44||get(lib+8))return 0;
        U n=half(lib+6),name=get(lib+16),nids=get(lib+20),slots=get(lib+24);
        if(n>MAX_IMPORTS-functions||!mapped(nids,n*4,4)||!mapped(slots,n*4,2))return 0;
        U len=0;
        while(len<64&&mapped((L)name+len,1,4)&&mainmem[name+len])len++;
        if(!len||len==64||!mapped((L)name+len,1,4))return 0;
        modules++;
        for(U i=0;i<n;i++){
            U k=functions++,target=BRIDGE+32*k;
            memcpy(imports[k].name,mainmem+name,len);imports[k].nid=get(mainmem+nids+4*i);
            put(mainmem+slots+4*i,target);
            put(mainmem+target,target+8);
            put(mainmem+target+4,0);
            put(mainmem+target+8,0x39606000+k);
            put(mainmem+target+12,0x44000002);
            put(mainmem+target+16,0x4e800020);
        }
    }
    printf("import table modules=%u functions=%u\n",modules,functions);
    image.segments[image.count++]=(PpeSegment){BRIDGE,0,functions*32,functions*32,5};
    return 1;
}
static U mutexes[128],created;
static int startup_call(L *g){
    L k=g[11]-0x6000;
    if(k>=functions)return os(g);
    U nid=imports[k].nid;
    B *name=imports[k].name;
    printf("import %.63s %08x\n",name,nid);
#ifdef HOMEBREW_HIGH
    if(!memcmp(name,"cellAudio",10)&&nid==0x0b168f92){g[3]=0x80310704;return 0;} // audio unavailable
    if(!memcmp(name,"sys_io",7)){
        if(nid==0x8b72cda1&&pad_ports&&!g[3]){
            B *p=ppe_data(&image,g[4],132);if(!p)return -1;
            __builtin_memset(p,0,132);put(p,8);put(p+8,buttons);
            put(p+12,0x00800080);put(p+16,0x00800080);g[3]=0;return 0;
        }
        if(nid==0x1cf98800&&g[3]>0&&g[3]<=7){pad_ports=g[3];g[3]=0;return 0;}
        if((nid==0xa703a51d||nid==0x3aaad464)&&pad_ports){
            U len=nid==0xa703a51d?124:647;
            B *info=ppe_data(&image,g[3],len);if(!info)return -1;
            __builtin_memset(info,0,len);put(info,pad_ports);put(info+4,1);
            if(len==647)info[520]=1;else put(info+12,1);
            g[3]=0;return 0;
        }
    }
    if(!memcmp(name,"cellSysutil",12))return video_out(g,nid);
    if(!memcmp(name,"cellGcmSys",11))return gcm(g,nid);
#endif
    if(!memcmp(name,"cellSysmodule",14)){
        printf("module request=0x%lx\n",g[3]);
        return module_call(nid,g+3);
    }
    if(nid==0x744680a2&&!memcmp(name,"sysPrxForUser",14)){
        if(g[4]!=image.tls||g[5]!=image.tls_file||g[6]!=image.tls_mem||
           image.tls_mem>65536||!mapped(image.tls,image.tls_file,4))return -1;
        __builtin_memset(mainmem+TLS_BASE,0,image.tls_mem);
        memcpy(mainmem+TLS_BASE,mainmem+image.tls,image.tls_file);
        g[13]=TLS_BASE+0x7000;g[3]=0;
        printf("main TLS bytes=%lu\n",image.tls_mem);
        return 0;
    }
    if(!memcmp(name,"sysPrxForUser",14)){
        if(nid==0x8c2bb498||nid==0xa285139d||nid==0x5267cb35){ // single thread only
            for(U i=0;i<image.count;i++){
                PpeSegment *s=image.segments+i;
                if((s->flags&2)&&!(g[3]&3)&&s->memory_size>=4&&
                   g[3]>=s->address&&g[3]-s->address<=s->memory_size-4){
                    B *lock=mainmem+g[3];
                    if(nid==0xa285139d&&get(lock))return -1;
                    if(nid==0x5267cb35&&!get(lock))return -1;
                    put(lock,nid==0xa285139d?0xabadcafe:0);return 0;
                }
            }
            printf("invalid spinlock address=%lx\n",g[3]);return -1;
        }
#ifdef HOMEBREW_HIGH
        if(nid==0xb257540b||nid==0xdc578057){
            printf("mapper args %lx %lx %lx\n",g[3],g[4],g[5]);
            return mapper_call(g,nid);
        }
#endif
        if(nid==0x2c847572||nid==0x96328741){
            // Record the first callback per exit type. Process replacement remains unsupported.
            static U callback[2];U which=nid==0x96328741;
            if(!callback[which])callback[which]=g[3];
            return 0;
        }
        if(nid==0x350d454e){
            if(g[3]>sizeof mainmem-8)return -1;
            store64(g[3],0x1000001);g[3]=0;return 0;
        }
        if(nid==0x8461e528){
            extern int clock_gettime(int,L*);L ts[2];
            if(clock_gettime(1,ts))return -1;
            g[3]=ts[0]*1000000+ts[1]/1000;return 0;
        }
        L at=g[3];
        if(at%4)return -1;
        B *m=ppe_data(&image,at,24);if(!m)return -1;
        if(nid==0x2f85c0ef){
            if(created==128)return -1;
            B *attr=ppe_data(&image,g[4],16);if(!attr)return -1;
            U protocol=get(attr),recursive=get(attr+4);
            if((protocol!=1&&protocol!=2&&protocol!=4)||(recursive!=16&&recursive!=32))return -1;
            mutexes[created++]=at;
            put(m,~0u);put(m+4,0);put(m+8,protocol|recursive);
            put(m+12,0);put(m+16,created);put(m+20,0);
            g[3]=0;return 0;
        }
        U id=get(m+16);
        if(!id||id>created||mutexes[id-1]!=at)return -1;
        if(nid==0x1573dc3f||nid==0xaeb78725){
            if(get(m)==~0u)put(m,0x1000001);
            else if(get(m)==0x1000001&&(get(m+8)&16))put(m+12,get(m+12)+1);
            else return -1;
        }else if(nid==0x1bc200f4&&get(m)==0x1000001){
            if(get(m+12))put(m+12,get(m+12)-1);
            else put(m,~0u);
        }else if(nid==0xc3476d0c&&get(m)==~0u){
            mutexes[id-1]=~0u;put(m+16,0);
        }else return -1;
        g[3]=0;return 0;
    }
    if(nid==0x15bae46b&&!memcmp(name,"cellGcmSys",11))
        printf("_cellGcmInitBody context=%lx commands=%lx io_size=%lx io=%lx\n",g[3],g[4],g[5],g[6]);
    printf("unresolved import\n");
    return -1;
}
static int init_args(PpeContext *c){
    if(!retail_imports())return 0;
    static const char path[]="/dev_bdvd/PS3_GAME/USRDIR/EBOOT.BIN";
    memcpy(mainmem+ARGS+32,path,sizeof path);
    store64(ARGS,ARGS+32);store64(ARGS+8,0);store64(ARGS+16,0);
    L *g=c->regs;
#ifdef HOMEBREW_HIGH
    if(image.tls_mem&&!image.tls_file){
        if(image.tls_mem>65536)return 0;
        __builtin_memset(mainmem+TLS_BASE,0,image.tls_mem);
        g[13]=TLS_BASE+0x7000;
    }
#endif
    g[3]=1;g[4]=ARGS;g[5]=ARGS+16;g[6]=0;g[7]=0x1000001;
    g[8]=image.tls;g[9]=image.tls_file;g[10]=image.tls_mem;
    g[11]=image.descriptor;g[12]=65536;
    return 1;
}
