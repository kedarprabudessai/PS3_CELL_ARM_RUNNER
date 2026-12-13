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
        if(!alignment||!p||p>sizeof mainmem||p%(alignment*PAGE)||g[5]>sizeof mainmem-4)return -1;
        U count=p/PAGE,i=(heap_start+alignment-1)/alignment*alignment;
        for(;i+count<=PAGES;i+=alignment){
            U j=0;
            while(j<count&&!pages[i+j])j++;
            if(j==count)break;
        }
        if(i+count>PAGES)return -1;
        for(U j=0;j<count;j++)pages[i+j]=j?0xffff:count;
        __builtin_memset(mainmem+i*PAGE,0,p);
        put(mainmem+g[5],i*PAGE);
    }else{
        if(p%PAGE||p>=sizeof mainmem)return -1;
        U index=p/PAGE,count=pages[index];
        if(!count||count==0xffff)return -1;
        for(U j=0;j<count;j++)pages[index+j]=0;
    }
    g[3]=0;
    return 0;
}
