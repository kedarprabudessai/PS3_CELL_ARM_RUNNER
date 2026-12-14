// Bounded high-level imports for the Relay fixture. No guest firmware is loaded.
enum { BRIDGE=sizeof mainmem-4*1024*1024, THREADS=4, STACK=65536 };
enum { UNUSED, READY, WAITING, EXITED, JOINED };
typedef struct {
    PpeContext cpu;
    U state,waiting_for;
    L status,result_ptr;
} Thread;
static Thread task[THREADS];
static U current,bindings,yields,joins;
static const U ids[]={0x2d36462b,0x24a1ea07,0xaff080a4,0x32267a31,0x5a59e258,0x112a5ee9};
static U loaded,transitions;
static int mapped(L addr,L len,U flags){
    for(U i=0;i<image.count;i++){
        PpeSegment *s=image.segments+i;
        if((s->flags&flags)==flags && s->address<=addr && len<=s->file_size &&
           addr-s->address<=s->file_size-len)return 1;
    }
    return 0;
}
static void store64(L addr,L value){
    put(mainmem+addr,value>>32);put(mainmem+addr+4,value);
}
static int link_process(void){
    if(image.prx_size<40||image.count>=PPE_MAX_LOADS||
       !mapped(image.prx,image.prx_size,4))return 0;
    for(U i=0;i<image.count;i++){
        PpeSegment *s=image.segments+i;
        if(s->address+s->memory_size>BRIDGE)return 0;
    }
    B *param=mainmem+image.prx;
    if(get(param)!=40||get(param+4)!=0x1b434cec)return 0;
    L at=get(param+24),end=get(param+28);
    if(at>=end||end-at>44*16||!mapped(at,end-at,4))return 0;
    U slots[32],targets[32];
    bindings=0;
    while(at<end){
        B *lib=mainmem+at;
        if(end-at<44||lib[0]!=44||get(lib+8))return 0;
        U count=half(lib+6),name=get(lib+16),nids=get(lib+20),dest=get(lib+24);
        if(!mapped(name,sizeof "sysPrxForUser",4)||
           !count||count>32-bindings||!mapped(nids,count*4,4)||
           !mapped(dest,count*4,2)||dest%4)return 0;
        U first;
        if(!memcmp(mainmem+name,"sysPrxForUser",14))first=0;
        else if(!memcmp(mainmem+name,"cellSysmodule",14))first=3;
        else return 0;
        for(U i=0;i<count;i++){
            U nid=get(mainmem+nids+4*i),j=first;
            while(j<first+3&&ids[j]!=nid)j++;
            if(j==first+3){printf("unresolved NID %08x\n",nid);return 0;}
            for(U k=0;k<bindings;k++)if(slots[k]==dest+4*i)return 0;
            slots[bindings]=dest+4*i;
            targets[bindings++]=BRIDGE+32*j;
        }
        at+=44;
    }
    for(U j=0;j<6;j++){
        B *stub=mainmem+BRIDGE+j*32;
        put(stub,BRIDGE+j*32+8);put(stub+4,0);
        put(stub+8,0x39607000+j); // li r11, bridge service
        put(stub+12,0x44000002);  // sc
        put(stub+16,0x4e800020);  // blr
    }
    for(U i=0;i<bindings;i++)put(mainmem+slots[i],targets[i]);
    image.segments[image.count++]=(PpeSegment){BRIDGE,0,192,192,5};
    return 1;
}
static void start_thread(U id,L address,L toc,L arg){
    Thread *th=task+id;
    th->state=READY;
    th->cpu.ip=address;th->cpu.lr=~0UL;
    th->cpu.regs[1]=BRIDGE+(id+2)*STACK-128;
    th->cpu.regs[2]=toc;th->cpu.regs[3]=arg;
}
static int thread_call(L *g){
    Thread *self=task+current;
    switch(g[11]){
    case 0x7000:{
        L p=g[3],n=0;
        if(p>=sizeof mainmem)return -1;
        while(n<4096&&p+n<sizeof mainmem&&mainmem[p+n])n++;
        if(n==4096||p+n==sizeof mainmem)return -1;
        g[3]=n;return 0;
    }
    case 0x7001:{
        U id=1;
        while(id<THREADS&&task[id].state!=UNUSED)id++;
        if(id==THREADS||!mapped(g[4],8,4)||g[3]>sizeof mainmem-8||
           g[7]>STACK||g[8]!=1)return -1;
        U address=get(mainmem+g[4]),toc=get(mainmem+g[4]+4);
        if(!ppe_can_fetch(&image,address)||toc>=sizeof mainmem)return -1;
        start_thread(id,address,toc,g[5]);
        store64(g[3],id+1);g[3]=0;return 0;
    }
    case 0x7003:case 0x7004:case 0x7005:
        if(g[3]!=24)return -1;
        if(g[11]==0x7003){
            if(loaded)return -1;
            loaded=1;transitions++;g[3]=0;
        }else if(!loaded)g[3]=0x80012003;
        else{
            if(g[11]==0x7005){loaded=0;transitions++;}
            g[3]=0;
        }
        return 0;
    case 43:yields++;g[3]=0;return 2;
    case 44:{
        if(!g[3]||g[3]>THREADS||g[3]==current+1||g[4]>sizeof mainmem-8)return -1;
        U child=g[3]-1;
        if(task[child].state==UNUSED||task[child].state==JOINED)return -1;
        for(U j=0;j<THREADS;j++)
            if(task[j].state==WAITING&&task[j].waiting_for==child)return -1;
        self->state=WAITING;self->waiting_for=child;self->result_ptr=g[4];
        g[3]=0;joins++;return 2;
    }
    case 41:case 0x7002:self->status=g[3];self->state=EXITED;return 1;
    case 403:return os(g);
    default:return -1;
    }
}
static int relay(void){
    if(!link_process()){printf("import rejection\n");return 0;}
    start_thread(0,image.start,image.toc,0);
    for(U turn=0;turn<256;turn++){
        current=turn%THREADS;
        Thread *th=task+current;
        if(th->state==WAITING){
            Thread *child=task+th->waiting_for;
            if(child->state!=EXITED)continue;
            store64(th->result_ptr,child->status);child->state=JOINED;th->state=READY;
        }
        if(th->state!=READY)continue;
        L fault=0;
        int rc=ppe_resume(&image,0,0,thread_call,&fault,&th->cpu);
        if(!rc||(rc==1&&th->state!=EXITED)){
            printf("thread=%u stopped pc=%lx word=%08x\n",current+1,fault,
                   ppe_can_fetch(&image,fault)?get(mainmem+fault):0);
            return 0;
        }
        if(task[0].state==EXITED){
            printf(" imports=%u yields=%u joins=%u status=%lu transitions=%u\n",bindings,yields,joins,task[0].status,transitions);
            return task[0].status==0;
        }
    }
    printf("scheduler blocked or over budget\n");return 0;
}
