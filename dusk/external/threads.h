// Cooperative PPU workers. Each gets a private TLS page and guest stack.
static L blocked_on[16];
static void unblock(L addr){for(U i=0;i<16;i++)if(blocked_on[i]==addr)blocked_on[i]=0;}
enum { THREAD_LIMIT=16, THREAD_BASE=0x1000001, SWITCH=3 };
static PpeContext contexts[THREAD_LIMIT];
static U active,started_threads=1,prio[THREAD_LIMIT]={1000},ended[THREAD_LIMIT];
static U thread_id(void){return THREAD_BASE+active;}
static int spawn_thread(L *g){
    B *out=ppe_data(&image,g[3],8),*opd=ppe_data(&image,g[4],8);
    if(!out||!opd||!g[3]||!g[4]||!ppe_can_fetch(&image,get(opd))||
       g[6]>3071||g[7]<4096||g[7]>8388608||g[8]>1||
       started_threads>=THREAD_LIMIT||image.tls_mem>PAGE||image.tls_file>image.tls_mem||
       image.tls>sizeof mainmem-image.tls_file)return -1;
    U code=get(opd),toc=get(opd+4);
    U size=((g[7]+PAGE-1)/PAGE+1)*PAGE;
    // Avoid allocating over the import bridge and main stack.
    U start=heap_start,count=size/PAGE;
    for(;start+count<=PAGES-64;start++){
        U j=0;while(j<count&&!pages[start+j])j++;
        if(j==count)break;
        start+=j;
    }
    if(start+count>PAGES-64)return -1;
    for(U i=0;i<count;i++)pages[start+i]=0xffff;
    U mem=start*PAGE;
    __builtin_memset(mainmem+mem,0,size);
    if(image.tls_file)memcpy(mainmem+mem,mainmem+image.tls,image.tls_file);
    U id=started_threads++;
    PpeContext *c=contexts+id;
    c->ip=code;c->lr=~0UL;c->regs[1]=mem+size-128;c->regs[2]=toc;
    c->regs[3]=g[5];c->regs[13]=mem+0x7000;
    prio[id]=g[6];put64(out,THREAD_BASE+id);g[3]=0;
    printf("created worker %u pc=%x stack=%x priority=%u\n",id,code,mem+size,prio[id]);
    return SWITCH;
}
static L wake[THREAD_LIMIT];
static L monotonic_us(void){
    extern int clock_gettime(int,L*);
    L ts[2]={0};clock_gettime(1,ts);
    return ts[0]*1000000+ts[1]/1000;
}
static int schedule_next(void){
    extern int usleep(U);
    for(U pass=0;pass<2;pass++){
        L now=monotonic_us(),soon=~0UL;
        for(U i=1;i<=started_threads;i++){
            U id=(active+i)%started_threads;
            if(ended[id]||blocked_on[id])continue;
            if(wake[id]<=now){active=id;return 1;}
            if(wake[id]<soon)soon=wake[id];
        }
        if(soon==~0UL||soon-now>1000000||pass)return 0;
        usleep(soon-now);
    }
    return 0;
}
