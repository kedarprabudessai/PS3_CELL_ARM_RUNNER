// Single guest, one linear command buffer. No wrap or completion simulation.
enum { CTX=BRIDGE+0x40000, CTRL=CTX+64, LABEL=CTX+4096,
       LOCAL=0xc0000000u, VRAM_SIZE=64*1024*1024 };
static B vram[VRAM_SIZE];
static U io,io_len,cmd_len;
static U display[8],flip_mode,flip_status;
static U registered,flipped;
static U buttons;
static B *graphics_access(L at,U n){
    if(at>=LOCAL&&n<=VRAM_SIZE&&at-LOCAL<=VRAM_SIZE-n)return vram+(at-LOCAL);
    return vm_access(at,n);
}
static int labels(void){
    U end=get(mainmem+CTRL),at=get(mainmem+CTRL+4),target=4096;
    if(!at)at=4096;
    if(end>cmd_len||end<at||(end-at)%8)return 0;
    while(at<end){
        B *p=vm_access(io+at,8);if(!p)return 0;
        U h=get(p),v=get(p+4);
        if(h==0x41d6c||h==0x40064){
            if(v>=4096||v%16)return 0;
            target=v;
        }else if(target>=4096)return 0;
        else if(h==0x41d70)put(mainmem+LABEL+target,(v&0xff00ff00)|((v&255)<<16)|((v>>16)&255));
        else if(h!=0x40068||get(mainmem+LABEL+target)!=v)return 0;
        at+=8;
    }
    put(mainmem+CTRL+4,end);return 1;
}
#include "flight.h"
static int gcm(L *g,U nid){
    L a=g[3],b=g[4],c=g[5],d=g[6];
    B *out;
    printf("GCM %x %lx %lx %lx %lx %lx\n",nid,a,b,c,d,g[7]);
    if(!io&&nid!=0x15bae46b)return -1;
    switch(nid){
    case 0x15bae46b:
        int writable=0;
        for(U i=0;i<image.count;i++){
            PpeSegment *s=image.segments+i;
            if((s->flags&2)&&a>=s->address&&s->memory_size>=4&&a-s->address<=s->memory_size-4)writable=1;
        }
        if(io||a%4||!writable||b<4096||b>c||b%4||!c||c>VM_SIZE||
           c%BLOCK||d%BLOCK||d<VM_BASE||d>VM_BASE+VM_SIZE-c)return -1;
        for(L i=0;i<c;i+=BLOCK)if(!vm_access(d+i,1))return -1;
        io=d;io_len=c;cmd_len=b;
        image.extra=graphics_access;
        put(mainmem+CTX,io+4096);put(mainmem+CTX+4,io+cmd_len-4);
        put(mainmem+CTX+8,io+4096);put(mainmem+CTX+12,0);
        put(mainmem+a,CTX);break;
    case 0x4ae8d215:if(a!=1&&a!=2)return -1;flip_mode=a;break;
    case 0xb2e761d4:flip_status=1;break;
    case 0x72a577ce:g[3]=flip_status;return 0;
    case 0xa53d12ae:if(a>=8||b>VRAM_SIZE-5120*720||c!=5120||d!=1280||g[7]!=720)return -1;display[a]=b;registered|=1u<<a;break;
    case 0xdc09357e:
        if(a!=CTX||b>=8||!(registered&(1u<<b)))return -1;
        if(get(mainmem+CTX+8)!=io+4096&&!flight_draw(b))return -1;
        flipped=b+1;flip_status=0;g[3]=0;
#ifdef PAD_SMOKE_TEST
        static U sampled;
        if(sampled++<9){
            U checksum=2166136261u;
            for(U i=0;i<5120*720;i++)checksum=(checksum^vram[display[b]+i])*16777619u;
            printf("checksum %lu %08x\n",b,checksum);
        }
#endif
        printf("Guest flip %lu offset=%x\n",b,display[b]);
        return 2; // yield at a completed direct framebuffer flip
    case 0x983fb9aa:if(a!=CTX||flip_status)return -1;if(start_fifo>4096){put(mainmem+CTX+8,io+4096);start_fifo=4096;put(mainmem+CTRL,4096);put(mainmem+CTRL+4,4096);}break;
    case 0xa547adde:g[3]=CTRL;return 0;
    case 0xf80196c1:if(a>=256||!labels())return -1;g[3]=LABEL+a*16;return 0;
    case 0xe315a0b2:
        out=ppe_data(&image,a,24);if(!out)return -1;
        put(out,LOCAL);put(out+4,io);put(out+8,VRAM_SIZE);put(out+12,io_len);
        put(out+16,650000000);put(out+20,500000000);break;
    case 0x21ac3697:
        out=ppe_data(&image,b,4);if(!out)return -1;
        if(a>=LOCAL&&a-LOCAL<VRAM_SIZE)put(out,a-LOCAL);
        else if(a>=io&&a-io<io_len)put(out,a-io);
        else return -1;
        break;
    default:return -1;
    }
    g[3]=0;return 0;
}
static void report_fifo(void){
    if(!io)return;
    if(flipped)return;
    U end=get(mainmem+CTX+8);
    printf("FIFO current=%x put=%x\n",end,get(mainmem+CTRL));
    if(end<io+4096||end>io+cmd_len||end%4)return;
    for(U p=io+4096;p<end;){
        U h=get(vm_access(p,4)),n=h>>18&2047;
        if(!n||n>(end-p-4)/4||(h&0xb0030003)){printf("unsupported header %x\n",h);break;}
        printf("method=%x count=%u data=%x\n",h&0xffff,n,get(vm_access(p+4,4)));
        p+=4+n*4;
    }
}
static U callbacks[4],pad_ports;
static int video_out(L *g,U nid){
    B *p;
    printf("video %x %lx %lx %lx\n",nid,g[3],g[4],g[5]);
    switch(nid){
    case 0x9d98afa0:
        if(g[3]>=4||!mapped(g[4],8,4)||g[5])return -1;
        callbacks[g[3]]=g[4];break;
    case 0x189a74da:break; // empty system event queue
    case 0x887572d5:
        if(g[3]||g[4]||!(p=ppe_data(&image,g[5],16)))return -1;
        __builtin_memset(p,0,16);
        p[0]=0;p[8]=2;p[9]=1;p[11]=2;p[15]=1;break;
    case 0xe558748d:
        if(g[3]!=2||!(p=ppe_data(&image,g[4],4)))return -1;
        put(p,(1280<<16)|720);break;
    case 0x0bae8772:
        if(g[3]||!(p=ppe_data(&image,g[4],16))||p[0]!=2||p[1]||get(p+12)!=5120)return -1;
        break;
    default:return -1;
    }
    g[3]=0;return 0;
}
