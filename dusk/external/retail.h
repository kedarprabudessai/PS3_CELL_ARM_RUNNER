#include "modules.h"
#ifdef HOMEBREW_HIGH
#include "gcm.h"
#endif
// Diagnostic startup for direct observation of the first unresolved import.
// Reserve the top 4 MiB for import descriptors, TLS, arguments and stack.
enum { MAX_IMPORTS=1024, TLS_BASE=BRIDGE+0x10000, ARGS=BRIDGE+0x30000 };
static struct { B name[64]; U nid; } imports[MAX_IMPORTS];
static U functions;
#ifdef LIBRARY_APP
static U sc_hist[2048];
#endif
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
    if(functions<MAX_IMPORTS){
        U k=functions++,target=BRIDGE+32*k;
        memcpy(imports[k].name,"cellGcmCb",10);imports[k].nid=0x63620001u;
        put(mainmem+target,target+8);put(mainmem+target+4,0);
        put(mainmem+target+8,0x39606000+k);put(mainmem+target+12,0x44000002);put(mainmem+target+16,0x4e800020);
        gcm_cb_opd=target;
    }
    printf("import table modules=%u functions=%u\n",modules,functions);
    image.segments[image.count++]=(PpeSegment){BRIDGE,0,functions*32,functions*32,5};
    return 1;
}
static U mutexes[128],created;
enum { MAX_PPU_THREADS=16, PPU_TID_BASE=0x1000001 };
enum { TH_UNUSED=0, TH_READY=1, TH_WAITING_LWMUTEX=2, TH_WAITING_SEM=3, TH_WAITING_LV2SEM=4, TH_WAITING_JOIN=5, TH_EXITED=6 };
typedef struct { PpeContext cpu; U state,wait_target; L status,result_ptr; } PpuThread;
static PpuThread ppu_threads[MAX_PPU_THREADS];
static U ppu_current;
enum { MAX_SEMS=128, SEM_ID_BASE=0x2000001 };
static struct { int val,max; U active; } lv2_sems[MAX_SEMS];
static int lv2_sem_call(L *g){
    B *out;
    if(g[11]==90){
        if(!(out=ppe_data(&image,g[3],4))||!ppe_data(&image,g[4],28)||(int)g[6]<=0||(int)g[5]<0||(int)g[5]>(int)g[6])return -1;
        for(U i=0;i<MAX_SEMS;i++)if(!lv2_sems[i].active){
            lv2_sems[i]=(typeof(lv2_sems[0])){(int)g[5],(int)g[6],1};
            put(out,SEM_ID_BASE+i);g[3]=0;return 0;
        }
        return -1;
    }
    if(g[3]<SEM_ID_BASE||g[3]>=SEM_ID_BASE+MAX_SEMS)return -1;
    U id=g[3]-SEM_ID_BASE;
    if(!lv2_sems[id].active)return -1;
    if(g[11]==91){lv2_sems[id].active=0;g[3]=0;return 0;}
    if(g[11]==92||g[11]==93){
        if(lv2_sems[id].val>0){lv2_sems[id].val--;g[3]=0;return 0;}
        if(g[11]==93){g[3]=0x8001000au;return 0;}
        ppu_threads[ppu_current].state=TH_WAITING_LV2SEM;
        ppu_threads[ppu_current].wait_target=id;
        return 2;
    }
    if(g[11]==94){
        int cnt=(int)g[4];if(cnt<0)return -1;
        for(U i=1;i<=MAX_PPU_THREADS&&cnt>0;i++){
            U w=(ppu_current+i)%MAX_PPU_THREADS;
            if(ppu_threads[w].state==TH_WAITING_LV2SEM&&ppu_threads[w].wait_target==id){
                ppu_threads[w].state=TH_READY;ppu_threads[w].cpu.regs[3]=0;cnt--;
            }
        }
        if(lv2_sems[id].val+cnt>lv2_sems[id].max)return -1;
        lv2_sems[id].val+=cnt;g[3]=0;return 0;
    }
    if(g[11]==114){
        if(!(out=ppe_data(&image,g[4],4)))return -1;
        put(out,lv2_sems[id].val);g[3]=0;return 0;
    }
    return -1;
}
static U audio_buf,audio_ch,audio_blk;
#ifdef LIBRARY_APP
#include "launcher/pcm.h"
static L ppu_ns,rsx_ns;
static L perf_ns(void){
    extern int clock_gettime(int,L*);
    L ts[2]={0,0};clock_gettime(1,ts);return ts[0]*1000000000UL+ts[1];
}
#endif
static int audio_call(L *g,U nid){
    B *p;
    if(nid==0x0b168f92||nid==0xca5ac370||nid==0x89be28f2||nid==0x5b1e2c73||
       nid==0x4129fe2d||nid==0x56dfe179||nid==0xdab029aa||nid==0x31211f6b){g[3]=0;return 0;}
    if(nid==0xcd7bc431){
        B *param=ppe_data(&image,g[3],32),*out=ppe_data(&image,g[4],4);
        if(!param||!out)return -1;
        if(!audio_buf)audio_buf=(U)alloc_pages(PAGE,1);
        if(!audio_buf)return -1;
        audio_ch=(U)get64(param);if(!audio_ch)audio_ch=2;
        audio_blk=(U)get64(param+8);if(!audio_blk)audio_blk=8;
        put(out,0);g[3]=0;return 0;
    }
    if(nid==0x74a66af0){
        if(!audio_buf||!(p=ppe_data(&image,g[4],32)))return -1;
        put(p,audio_buf);put(p+4,2);
        put64(p+8,audio_ch);put64(p+16,audio_blk);
        put(p+24,audio_blk*256*audio_ch*4);put(p+28,audio_buf+4096);
        g[3]=0;return 0;
    }
    return -1;
}
static int startup_call(L *g){
#ifdef LIBRARY_APP
    {L k0=g[11];U si=(k0<0x6000)?((U)k0&1023u):(1024u+(((U)(k0-0x6000))&1023u));sc_hist[si]++;}
#endif
    L k=g[11]-0x6000;
    if(k>=functions){
        if(g[11]==44){
            if(g[3]<PPU_TID_BASE||g[3]>=PPU_TID_BASE+MAX_PPU_THREADS)return -1;
            U child=g[3]-PPU_TID_BASE;
            if(child==ppu_current||ppu_threads[child].state==TH_UNUSED)return -1;
            if(g[4]&&!ppe_data(&image,g[4],8))return -1;
            if(ppu_threads[child].state==TH_EXITED){
                if(g[4])put64(ppe_data(&image,g[4],8),ppu_threads[child].status);
                ppu_threads[child].state=TH_UNUSED;
                g[3]=0;return 0;
            }
            ppu_threads[ppu_current].state=TH_WAITING_JOIN;
            ppu_threads[ppu_current].wait_target=child;
            ppu_threads[ppu_current].result_ptr=g[4];
            return 2;
        }
        if(g[11]==90||g[11]==91||g[11]==92||g[11]==93||g[11]==94||g[11]==114)return lv2_sem_call(g);
        int rc=os(g);
        if(rc==1){ppu_threads[ppu_current].status=g[3];ppu_threads[ppu_current].state=TH_EXITED;}
        return rc;
    }
    U nid=imports[k].nid;
    B *name=imports[k].name;
    printf("import %.63s %08x\n",name,nid);
#ifdef HOMEBREW_HIGH
    if(!memcmp(name,"cellAudio",10))return audio_call(g,nid);
    if(!memcmp(name,"cellGcmCb",10)){
        B *ctxp=ppe_data(&image,g[3],16);if(!ctxp)return -1;
        U beg=get(ctxp),cur=get(ctxp+8),boff=0,coff=0;
        if(beg>=io&&beg<io+io_len)boff=beg-io;
        else for(U i=0;i<ea_maps;i++)if(beg>=ea_map[i].ea&&beg-ea_map[i].ea<ea_map[i].size)boff=ea_map[i].off+(beg-ea_map[i].ea);
        if(cur>=io&&cur<io+io_len)coff=cur-io;
        else for(U i=0;i<ea_maps;i++)if(cur>=ea_map[i].ea&&cur-ea_map[i].ea<ea_map[i].size)coff=ea_map[i].off+(cur-ea_map[i].ea);
        if(coff)put(mainmem+CTRL,coff);
        labels();
        B *cp=ppe_data(&image,cur,4);
        if(cp&&boff)put(cp,0x20000000u|boff);
        if(boff){put(mainmem+CTRL,boff);put(mainmem+CTRL+4,boff);}
        put(ctxp+8,beg);g[3]=0;return 0;
    }
    if(!memcmp(name,"sys_io",7)){
        if(nid==0x8b72cda1&&pad_ports&&!g[3]){
            B *p=ppe_data(&image,g[4],132);if(!p)return -1;
            __builtin_memset(p,0,132);put(p,8);put(p+8,buttons);
            put(p+12,0x00800080);put(p+16,left_stick);g[3]=0;return 0;
        }
        if(nid==0x1cf98800&&g[3]>0&&g[3]<=7){pad_ports=g[3];g[3]=0;return 0;}
        if((nid==0xa703a51d||nid==0x3aaad464)&&pad_ports){
            U len=nid==0xa703a51d?124:647;
            B *info=ppe_data(&image,g[3],len);if(!info)return -1;
            __builtin_memset(info,0,len);put(info,pad_ports);put(info+4,1);
            if(len==647)info[520]=1;else put(info+12,1);
            g[3]=0;return 0;
        }
        if(nid==0x578e3c98&&pad_ports&&g[3]<pad_ports){g[3]=0;return 0;}
        if(nid==0xf65544ee&&pad_ports&&g[3]<pad_ports&&ppe_data(&image,g[4],8)){g[3]=0;return 0;}
    }
    if(!memcmp(name,"cellSysutil",12))return video_out(g,nid);
    if(!memcmp(name,"cellSysutilAvconfExt",21)&&nid==0xc7020f62){
        if(g[3])return -1;
        g[3]=0;return 0;
    }
    if(!memcmp(name,"cellGame",9)){
        B *out;
        if(nid==0xf52639ea){ // cellGameBootCheck
            if(g[3]){if(!(out=ppe_data(&image,g[3],4)))return -1;put(out,1);}
            if(g[4]){if(!(out=ppe_data(&image,g[4],4)))return -1;put(out,0);}
            if(g[5]){if(!(out=ppe_data(&image,g[5],16)))return -1;__builtin_memset(out,0,16);put(out,4*1024*1024);}
            if(g[6]){if(!(out=ppe_data(&image,g[6],1)))return -1;*out=0;}
            g[3]=0;return 0;
        }
        if(nid==0xdb9819f3){ // cellGameDataCheck
            if(g[5]){if(!(out=ppe_data(&image,g[5],16)))return -1;__builtin_memset(out,0,16);put(out,4*1024*1024);}
            g[3]=2;return 0; // CELL_GAME_RET_NONE (not installed)
        }
        if(nid==0x70acec67){ // cellGameContentPermit
            static const char ci[]="/dev_bdvd/PS3_GAME",ud[]="/dev_bdvd/PS3_GAME/USRDIR";
            if(g[3]){if(!(out=ppe_data(&image,g[3],sizeof ci)))return -1;memcpy(out,ci,sizeof ci);}
            if(g[4]){if(!(out=ppe_data(&image,g[4],sizeof ud)))return -1;memcpy(out,ud,sizeof ud);}
            g[3]=0;return 0;
        }
        if(nid==0x3a5d726a||nid==0xb7a45caf){ // cellGameGetParamString / cellGameGetParamInt
            const char *key=0;U klen=0;
            if(g[3]==0||g[3]==1){key="TITLE";klen=6;}
            else if(g[3]==100){key="TITLE_ID";klen=9;}
            else if(g[3]==101){key="VERSION";klen=8;}
            else if(g[3]==102&&nid==0x3a5d726a){key="APP_VER";klen=8;}
            else if(g[3]==102){key="PARENTAL_LEVEL";klen=15;}
            else if(g[3]==103){key="RESOLUTION";klen=11;}
            else if(g[3]==104&&nid==0xb7a45caf){key="SOUND_FORMAT";klen=13;}
            else if(g[3]==104){key="PS3_SYSTEM_VER";klen=15;}
            else if(g[3]==105){key="PARENTAL_LEVEL";klen=15;}
            if(!key)return -1;
            if(nid==0x3a5d726a&&(!g[5]||!(out=ppe_data(&image,g[4],g[5]))))return -1;
            if(nid==0xb7a45caf&&!(out=ppe_data(&image,g[4],4)))return -1;
            if(nid==0x3a5d726a)__builtin_memset(out,0,g[5]);
#if defined(LIBRARY_APP) || defined(EXTERNAL)
            DiscFile sfo;
            static const B sfo_path[]="/dev_bdvd/PS3_GAME/PARAM.SFO";
            if(disc_lookup_path(sfo_path,sizeof sfo_path-1,&sfo)&&sfo.size>=20&&sfo.size<=16384){
                B buf[16384];
                if(sector_read(buf,sfo.start,sfo.size)&&!memcmp(buf,"\0PSF",4)){
                    U ko=little(buf+8),doff=little(buf+12),cnt=little(buf+16);
                    for(U i=0;i<cnt&&20+16*(i+1)<=sfo.size;i++){
                        B *e=buf+20+16*i;
                        U k=ko+(little(e)&0xffff),dlen=little(e+4),v=doff+little(e+12);
                        if(k+klen<=doff&&v+dlen<=sfo.size&&!memcmp(buf+k,key,klen)){
                            if(nid==0xb7a45caf){
                                if(dlen<4)return -1;
                                put(out,little(buf+v));
                                printf("PARAM.SFO %s=%u\n",key,little(buf+v));
                            }else{
                                U copy=dlen<g[5]?dlen:g[5]-1;
                                memcpy(out,buf+v,copy);out[copy]=0;
                                printf("PARAM.SFO %s=%s\n",key,out);
                            }
                            g[3]=0;return 0;
                        }
                    }
                }
            }
#endif
            return -1;
        }
        printf("unresolved cellGame %08x\n",nid);return -1;
    }
    if(!memcmp(name,"sys_fs",7)){
        if(nid==0xdb869f20){ // cellFsAioInit
            if(!g[3]||!ppe_data(&image,g[3],1))return -1;
            g[3]=0;return 0;
        }
        if(nid==0x9f951810){g[3]=0;return 0;} // cellFsAioFinish
#if defined(LIBRARY_APP) || defined(EXTERNAL)
        U op=nid==0x718bf5f8?801:nid==0x4d5ff8e2?802:nid==0x2cb51f0d?804:
             nid==0x7de6dced?808:nid==0xef3efa34?809:nid==0xa397d042?818:0;
        if(op)return disc_call(op,g);
#endif
        printf("unresolved sys_fs %08x\n",nid);return -1;
    }
    if(!memcmp(name,"cellSync2",10)){
        B *p;U me=PPU_TID_BASE+ppu_current;
        if(nid==0x55836e73||nid==0xdf3c532a||nid==0x2d77fe17){
            if(!(p=ppe_data(&image,g[3],32)))return -1;
            __builtin_memset(p,0,32);g[3]=0;return 0;
        }
        if(nid==0xd51bfae7||nid==0x5b1e4d7a||nid==0x74c2780f){
            if(!(p=ppe_data(&image,g[4],4)))return -1;
            put(p,128);g[3]=0;return 0;
        }
        if(nid==0xeb81a467||nid==0x27f2d61c){
            if(!(p=ppe_data(&image,g[3],8)))return -1;
            put(p,~0u);g[3]=0;return 0;
        }
        if(nid==0xa400d82e||nid==0xa69c749c){
            if(!g[3]){g[3]=0x80410b02u;return 0;}
            if(!(p=ppe_data(&image,g[3],8)))return -1;
            if(get(p)==~0u){put(p,me);g[3]=0;return 0;}
            if(nid==0xa69c749c){g[3]=0x80410b01u;return 0;}
            ppu_threads[ppu_current].state=TH_WAITING_LWMUTEX;
            ppu_threads[ppu_current].wait_target=g[3];
            return 2;
        }
        if(nid==0x0080fe88){
            if(!(p=ppe_data(&image,g[3],8))||get(p)!=me)return -1;
            U woken=0;
            for(U i=1;i<=MAX_PPU_THREADS;i++){
                U w=(ppu_current+i)%MAX_PPU_THREADS;
                if(ppu_threads[w].state==TH_WAITING_LWMUTEX&&ppu_threads[w].wait_target==g[3]){
                    put(p,PPU_TID_BASE+w);ppu_threads[w].state=TH_READY;ppu_threads[w].cpu.regs[3]=0;woken=1;break;
                }
            }
            if(!woken)put(p,~0u);
            g[3]=0;return 0;
        }
        if(nid==0xc5dee254||nid==0x164843a7){
            if(!(p=ppe_data(&image,g[3],8)))return -1;
            put(p,nid==0xc5dee254?(U)g[5]:0);g[3]=0;return 0;
        }
        if(nid==0xd1b0d146||nid==0x5e4b0f87){
            if(!(p=ppe_data(&image,g[3],8)))return -1;
            U v=get(p);
            if(v){put(p,v-1);g[3]=0;return 0;}
            if(nid==0x5e4b0f87){g[3]=0x80410b01u;return 0;}
            ppu_threads[ppu_current].state=TH_WAITING_SEM;
            ppu_threads[ppu_current].wait_target=g[3];
            return 2;
        }
        if(nid==0x0c2983ac){
            if(!(p=ppe_data(&image,g[3],8)))return -1;
            U rem=g[4]?(U)g[4]:1;
            for(U i=1;i<=MAX_PPU_THREADS&&rem;i++){
                U w=(ppu_current+i)%MAX_PPU_THREADS;
                if(ppu_threads[w].state==TH_WAITING_SEM&&ppu_threads[w].wait_target==g[3]){
                    ppu_threads[w].state=TH_READY;ppu_threads[w].cpu.regs[3]=0;rem--;
                }
            }
            put(p,get(p)+rem);g[3]=0;return 0;
        }
        if(nid==0x4e2ee031){
            B *out=ppe_data(&image,g[4],4);
            if(!out||!(p=ppe_data(&image,g[3],8)))return -1;
            put(out,get(p));g[3]=0;return 0;
        }
        printf("unresolved cellSync2 %08x\n",nid);return -1;
    }
    if(!memcmp(name,"sceNpTrophy",12)){
        B *p;
        if(nid==0x1c25470d||nid==0xe3bf9a28){
            if(!(p=ppe_data(&image,g[3],4)))return -1;
            put(p,1);g[3]=0;return 0;
        }
        if(nid==0x370136fe){
            if(!(p=ppe_data(&image,g[5],8)))return -1;
            put64(p,0);g[3]=0;return 0;
        }
        if(nid==0x49d18217){
            if(g[5]){if(!(p=ppe_data(&image,g[5],1040)))return -1;__builtin_memset(p,0,1040);}
            if(g[6]){if(!(p=ppe_data(&image,g[6],16)))return -1;__builtin_memset(p,0,16);}
            g[3]=0;return 0;
        }
        if(nid==0x39567781||nid==0xa7fabf4d||nid==0x623cd2dc||nid==0x3741ecc7||
           nid==0x1197b52c||nid==0x8ceedd21||nid==0x27deda93||nid==0x48bd97c7){
            g[3]=0;return 0;
        }
        printf("unresolved sceNpTrophy %08x\n",nid);return -1;
    }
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
        if(nid==0x24a1ea07){
            U id=1;
            while(id<MAX_PPU_THREADS&&ppu_threads[id].state!=TH_UNUSED)id++;
            B *tid_out=ppe_data(&image,g[3],8),*opd=ppe_data(&image,g[4],8);
            if(id==MAX_PPU_THREADS||!tid_out||!opd||g[6]>3071)return -1;
            U ip=get(opd),toc=get(opd+4);
            if(!ppe_can_fetch(&image,ip)||toc>=sizeof mainmem)return -1;
            L stack_sz=g[7]?((g[7]+PAGE-1)&~(L)(PAGE-1)):PAGE;
            L stack=alloc_pages(stack_sz,1);
            if(!stack)return -1;
            PpuThread *th=ppu_threads+id;
            __builtin_memset(th,0,sizeof *th);
            th->state=TH_READY;
            th->cpu.ip=ip;th->cpu.lr=~0UL;
            th->cpu.regs[1]=stack+stack_sz-128;
            th->cpu.regs[2]=toc;th->cpu.regs[3]=g[5];
            if(image.tls_mem){
                if(image.tls_mem>4096||TLS_BASE+(id+1)*4096>ARGS)return -1;
                L tls=TLS_BASE+id*4096;
                __builtin_memset(mainmem+tls,0,image.tls_mem);
                if(image.tls_file)memcpy(mainmem+tls,mainmem+image.tls,image.tls_file);
                th->cpu.regs[13]=tls+0x7000;
            }
            put64(tid_out,PPU_TID_BASE+id);
            printf("created thread %u ip=%x arg=%lx\n",id,ip,g[5]);
            g[3]=0;return 2; // yield so new thread can run
        }
        if(nid==0xaff080a4){
            ppu_threads[ppu_current].status=g[3];
            ppu_threads[ppu_current].state=TH_EXITED;
            return 1;
        }
        if(nid==0x350d454e){
            if(g[3]>sizeof mainmem-8)return -1;
            store64(g[3],PPU_TID_BASE+ppu_current);g[3]=0;return 0;
        }
        if(nid==0x8461e528){
            extern int clock_gettime(int,L*);L ts[2];
            if(clock_gettime(1,ts))return -1;
            g[3]=ts[0]*1000000+ts[1]/1000;return 0;
        }
        if(nid==0xe6f2c1e7){ // sys_process_exit
            printf("sys_process_exit(%ld)\n",g[3]);
            return 1;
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
        U id=get(m+16),me=PPU_TID_BASE+ppu_current;
        if(!id||id>created||mutexes[id-1]!=at)return -1;
        if(nid==0x1573dc3f){
            if(get(m)==~0u)put(m,me);
            else if(get(m)==me&&(get(m+8)&16))put(m+12,get(m+12)+1);
            else{ppu_threads[ppu_current].state=TH_WAITING_LWMUTEX;ppu_threads[ppu_current].wait_target=at;return 2;}
        }else if(nid==0xaeb78725){
            if(get(m)==~0u)put(m,me);
            else if(get(m)==me&&(get(m+8)&16))put(m+12,get(m+12)+1);
            else{g[3]=0x8001000au;return 0;}
        }else if(nid==0x1bc200f4&&get(m)==me){
            if(get(m+12))put(m+12,get(m+12)-1);
            else{
                U woken=0;
                for(U i=1;i<=MAX_PPU_THREADS;i++){
                    U w=(ppu_current+i)%MAX_PPU_THREADS;
                    if(ppu_threads[w].state==TH_WAITING_LWMUTEX&&ppu_threads[w].wait_target==at){
                        put(m,PPU_TID_BASE+w);
                        ppu_threads[w].state=TH_READY;
                        ppu_threads[w].cpu.regs[3]=0;
                        woken=1;break;
                    }
                }
                if(!woken)put(m,~0u);
            }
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
static void run_gcm_callback(U opd){
    if(!opd)return;
    B *p=ppe_data(&image,opd,8);if(!p)return;
    U ip=get(p),toc=get(p+4);
    if(!ppe_can_fetch(&image,ip)||toc>=sizeof mainmem)return;
    PpeContext cb={0};
    cb.ip=ip;cb.lr=~0UL;cb.regs[1]=ARGS+65536-128;cb.regs[2]=toc;cb.regs[3]=0;
    cb.regs[13]=ppu_threads[0].cpu.regs[13];
    L fault=0;
    ppe_resume_slice(&image,0,0,startup_call,&fault,&cb,50000u);
}
static int run_ppu_threads(PpeContext *main_ctx,L *fault){
    if(ppu_threads[0].state==TH_UNUSED){
        ppu_threads[0]=(PpuThread){.cpu=*main_ctx,.state=TH_READY};
        ppu_current=0;
    }
    for(U budget=0;budget<500;budget++){
        U found=0;
        for(U i=0;i<MAX_PPU_THREADS;i++){
            U idx=(ppu_current+i)%MAX_PPU_THREADS;
            if(ppu_threads[idx].state==TH_WAITING_JOIN){
                U child=ppu_threads[idx].wait_target;
                if(ppu_threads[child].state==TH_EXITED){
                    if(ppu_threads[idx].result_ptr)
                        put64(ppe_data(&image,ppu_threads[idx].result_ptr,8),ppu_threads[child].status);
                    ppu_threads[child].state=TH_UNUSED;
                    ppu_threads[idx].cpu.regs[3]=0;
                    ppu_threads[idx].state=TH_READY;
                }
            }
            if(ppu_threads[idx].state==TH_READY){ppu_current=idx;found=1;break;}
        }
        if(!found)return 0;
#ifdef LIBRARY_APP
        L cpu_start=perf_ns();
#endif
        int rc=ppe_resume_slice(&image,0,0,startup_call,fault,&ppu_threads[ppu_current].cpu,200000u);
#ifdef LIBRARY_APP
        ppu_ns+=perf_ns()-cpu_start;
#endif
        L total=0;
        for(U i=0;i<MAX_PPU_THREADS;i++)total+=ppu_threads[i].cpu.retired;
        main_ctx->retired=total;
        if(!rc)return 0;
        if(rc==1){
            if(ppu_threads[ppu_current].state==TH_READY){
                ppu_threads[ppu_current].status=ppu_threads[ppu_current].cpu.regs[3];
                ppu_threads[ppu_current].state=TH_EXITED;
            }
            if(ppu_current==0)return 1;
        }
        if(io&&get(mainmem+CTRL)!=get(mainmem+CTRL+4)){
#ifdef LIBRARY_APP
            L rsx_start=perf_ns();
#endif
            labels();
#ifdef LIBRARY_APP
            rsx_ns+=perf_ns()-rsx_start;
#endif
        }
        if(vblank_handler&&(budget%64)==63){
#ifdef LIBRARY_APP
            if(audio_buf&&audio_blk)queue_audio(get(mainmem+audio_buf));
#endif
            if(audio_buf&&audio_blk)put(mainmem+audio_buf,(get(mainmem+audio_buf)+1)%audio_blk);
            run_gcm_callback(vblank_handler);
        }
        if(flipped)return 2;
        ppu_current=(ppu_current+1)%MAX_PPU_THREADS;
    }
    return 3;
}
