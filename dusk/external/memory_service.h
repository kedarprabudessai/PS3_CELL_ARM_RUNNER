// Single-process page allocator. Keep loaded segments outside the heap.
enum { PAGE=65536, PAGES=sizeof mainmem/PAGE };
static unsigned short pages[PAGES];
static U heap_start;
static void heap_init(void){
    L end=PAGE;
    for(U i=0;i<image.count;i++){
        PpeSegment *s=image.segments+i;
        if(end<s->address+s->memory_size)end=s->address+s->memory_size;
    }
    heap_start=(end+PAGE-1)/PAGE;
    __builtin_memset(pages,0,sizeof pages);
}
static L alloc_pages(L p,U alignment){
    if(!alignment||!p||p>sizeof mainmem||p%(alignment*PAGE))return 0;
    U count=p/PAGE,i=(heap_start+alignment-1)/alignment*alignment;
    for(;i+count<=PAGES;i+=alignment){
        U j=0;
        while(j<count&&!pages[i+j])j++;
        if(j==count)break;
    }
    if(i+count>PAGES)return 0;
    for(U j=0;j<count;j++)pages[i+j]=j?0xffff:count;
    __builtin_memset(mainmem+i*PAGE,0,p);
    return (L)i*PAGE;
}
static int memory_call(L *g){
    L p=g[3];
    if(g[11]==352){
        if(p>sizeof mainmem-8)return -1;
        U free_pages=0;
        for(U i=heap_start;i<PAGES;i++)free_pages+=!pages[i];
        put(mainmem+p,(PAGES-heap_start)*PAGE);
        put(mainmem+p+4,free_pages*PAGE);
    }else if(g[11]==348){
        U alignment=g[4]==0x200?1:g[4]==0x400?16:0;
        if(g[5]>sizeof mainmem-4)return -1;
        L base=alloc_pages(p,alignment);
        if(!base)return -1;
        put(mainmem+g[5],base);
    }else{
        if(p%PAGE||p>=sizeof mainmem)return -1;
        U index=p/PAGE,count=pages[index];
        if(!count||count==0xffff)return -1;
        for(U j=0;j<count;j++)pages[index+j]=0;
    }
    g[3]=0;
    return 0;
}

#ifdef HOMEBREW_HIGH
// One 256 MiB address reservation for the PSL1GHT heap. No backing until mapped.
enum { VM_BASE=0x20000000, VM_SIZE=0x10000000 };
static int reserved;
static int reserve_address(L *g){
    L out=g[6];
    if(reserved||g[3]!=VM_SIZE||g[4]!=0x40f||g[5]||
       !out||out%4||out>sizeof mainmem-4)return -1;
    put(mainmem+out,VM_BASE);
    reserved=1;
    g[3]=0;
    return 0;
}

// One MiB objects, one mapping per object. Static BSS is demand-paged.
enum { BLOCK=1048576, SLOTS=VM_SIZE/BLOCK, FIRST_ID=0x08000001 };
static B backing[VM_SIZE],occupied[SLOTS];
static U objects[SLOTS],blocks[SLOTS],issued,allocated;
static B *vm_access(L at,U n){
    if(n==0||n>VM_SIZE||at<VM_BASE||at-VM_BASE>VM_SIZE-n)return 0;
    U offset=at-VM_BASE;
    for(U j=offset/BLOCK;j<=(offset+n-1)/BLOCK;j++)if(!occupied[j])return 0;
    return backing+offset;
}
static int mapper_call(L *g,U nid){
    if(!reserved)return -1;
    if(nid==0xb257540b){
        if(!g[3]||g[3]%BLOCK||g[3]/BLOCK>SLOTS-allocated||g[4]!=0x400||!g[5]||g[5]%4||
           g[5]>sizeof mainmem-4||issued>=SLOTS)return -1;
        blocks[issued]=g[3]/BLOCK;
        allocated+=blocks[issued];
        put(mainmem+g[5],FIRST_ID+issued++);
    }else{
        L at=g[3],id=g[4]-FIRST_ID;
        if(id>=issued||objects[id]||at<VM_BASE||at>=VM_BASE+VM_SIZE||
           at%BLOCK||occupied[(at-VM_BASE)/BLOCK]||(g[5]&~0x40000UL))return -1;
        U first=(at-VM_BASE)/BLOCK;
        if(blocks[id]>SLOTS-first)return -1;
        for(U j=0;j<blocks[id];j++)if(occupied[first+j])return -1;
        objects[id]=at;
        for(U j=0;j<blocks[id];j++)occupied[first+j]=1;
        image.extra=vm_access;
#ifdef CELL_PPE_JIT
        jit_fast.vm_back=backing;jit_fast.vm_occ=occupied;
#endif
    }
    g[3]=0;return 0;
}

static int search_map(L *g){
    L out=g[6];
    if(g[3]!=VM_BASE||out<4||out%4||out>sizeof mainmem-4)return -1;
    L id=g[4]-FIRST_ID;
    if(id>=issued||objects[id])return -1;
    U count=blocks[id];
    for(U i=0;i+count<=SLOTS;i++){
        U j=0;
        while(j<count&&!occupied[i+j])j++;
        if(j<count){i+=j;continue;}
        L addr=VM_BASE+i*BLOCK;
        g[3]=addr;
        if(mapper_call(g,0xdc578057))return -1;
        put(mainmem+out,addr);
        printf("mapped %u MiB at %lx\n",count,addr);
        return 0;
    }
    return -1;
}
#endif
