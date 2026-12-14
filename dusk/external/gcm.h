// Single guest, one linear command buffer. No wrap or completion simulation.
enum { CTX=BRIDGE+0x40000, CTRL=CTX+64, LABEL=CTX+4096,
       LOCAL=0xc0000000u, VRAM_SIZE=64*1024*1024 };
static B vram[VRAM_SIZE];
static U mapped_io[256];
static U io,io_len,cmd_len,context_slot;
static U display[8],flip_mode,flip_status;
static U registered,flipped;
static U buttons;
static U vblank_cb,flip_cb,user_cb;
// Track surface reservations. Software drawing does not use hardware Z culling.
static struct {U offset,width,height,start,bound;} zregions[8];
static struct {U location,offset,size,pitch,bound;} tiles[15];
static B *graphics_access(L at,U n){
    if(at>=LOCAL&&n<=VRAM_SIZE&&at-LOCAL<=VRAM_SIZE-n)return vram+(at-LOCAL);
    return vm_access(at,n);
}
static B *command_data(L at,U n){
    if(at<io||n>io_len||at-io>io_len-n)return 0;
    return ppe_data(&image,at,n);
}
static int labels(void){
    U end=get(mainmem+CTRL),at=get(mainmem+CTRL+4),target=4096;
    if(!end&&!at)return 1;
    if(!at)at=4096;
    if(end>cmd_len||end<at||(end-at)%8)return 0;
    while(at<end){
        B *p=command_data(io+at,8);if(!p)return 0;
        U h=get(p),v=get(p+4);
        if(h==0x40050)put(mainmem+CTRL+8,v);
        else if(h==0x41d6c||h==0x40064){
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
#include "rsx_fifo.h"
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
           c%BLOCK||d%BLOCK||!d)return -1;
        if(d<VM_BASE){
            if(d>=BRIDGE||c>BRIDGE-d||d/PAGE<heap_start)return -1;
            for(L i=d;i<d+c;i+=PAGE)if(!pages[i/PAGE])return -1;
        }else{
            if(d>VM_BASE+VM_SIZE-c)return -1;
            for(L i=0;i<c;i+=BLOCK)if(!vm_access(d+i,1))return -1;
        }
        for(U i=0;i<c/BLOCK;i++)mapped_io[i]=d+i*BLOCK;
        io=d;io_len=c;cmd_len=b;
        image.extra=graphics_access;
        put(mainmem+CTX,io+4096);put(mainmem+CTX+4,io+cmd_len-4);
        put(mainmem+CTX+8,io+4096);put(mainmem+CTX+12,0);
        context_slot=a;put(mainmem+a,CTX);break;
    case 0xbc982946:put(mainmem+context_slot,CTX);break;
    case 0x9dc04436:
        if(a>=8||b>=VRAM_SIZE||b%4096||!c||!d||c>4096||d>4096||
           c%64||d%64||c*d*4>VRAM_SIZE-b)return -1;
        zregions[a]=(typeof(*zregions)){b,c,d,g[7],1};break;
    case 0xa75640e8:
        if(a>=8)return -1;
        zregions[a].bound=0;break;
    case 0xbd100dbc:case 0xd0b1d189:
        if(a>=15||b>1||c%65536||d%65536||!d||!g[7]||g[7]%256||
           c>=(b?VM_SIZE:VRAM_SIZE)||d>(b?VM_SIZE:VRAM_SIZE)-c)return -1;
        tiles[a]=(typeof(*tiles)){b,c,d,g[7],nid==0xd0b1d189};break;
    case 0x4524cccd:case 0xd9b7653e:
        if(a>=15||(!tiles[a].size&&nid==0x4524cccd))return -1;
        tiles[a].bound=nid==0x4524cccd;break;
    case 0x21397818:
        if(a!=CTX||b>=8||!(registered&(1u<<b)))return -1;
        if(!submit_state(get(mainmem+CTX+8)-io))return -1;
        pending_flip=b+1;flip_status=0;
        printf("RSX state submitted for display %lu\n",b);
        break;
    case 0x055bd74d:{
        static const U units[]={2,3,4,5,6,7,8,10,12,13,14,16,20,24,26,28,32,40,48,52,56,64,80,96,104,112,128,160,192,208,224,256};
        g[3]=0;
        for(U i=0;a&&i<sizeof units/sizeof *units;i++)if(a<=units[i]*256){g[3]=units[i]*256;break;}
        return 0;
    }
    case 0xa91b0402:case 0xa41ef7e8:case 0x06edea9e:
        if(a&&(!mapped(a,8,4)||!ppe_can_fetch(&image,get(mainmem+a))))return -1;
        if(nid==0xa91b0402)vblank_cb=a;
        else if(nid==0xa41ef7e8)flip_cb=a;
        else user_cb=a;
        break;
    case 0x4d7ce993:if(a!=2)return -1;break; // secondary output disabled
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
    case 0xa114ec67:{
        if(!a||!b||a%BLOCK||b%BLOCK||a>=BRIDGE||b>BRIDGE-a||a/PAGE<heap_start||
           !c||!(out=ppe_data(&image,c,4)))return -1;
        for(L i=a;i<a+b;i+=PAGE)if(!pages[i/PAGE])return -1;
        U slot=0;
        for(U i=0;i<256;i++)if(mapped_io[i]){
            if(mapped_io[i]>=a&&mapped_io[i]<a+b)return -1;
            slot=i+1;
        }
        if(b/BLOCK>256-slot)return -1;
        for(U i=0;i<b/BLOCK;i++)mapped_io[slot+i]=a+i*BLOCK;
        put(out,slot*BLOCK);break;
    }
    case 0x21ac3697:
        out=ppe_data(&image,b,4);if(!out)return -1;
        if(a>=LOCAL&&a-LOCAL<VRAM_SIZE)put(out,a-LOCAL);
        else{
            U i=0;
            while(i<256&&(!mapped_io[i]||a-mapped_io[i]>=BLOCK))i++;
            if(i==256)return -1;
            put(out,i*BLOCK+a-mapped_io[i]);
        }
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
        U h=get(command_data(p,4)),n=h>>18&2047;
        if(!n||n>(end-p-4)/4||(h&0xb0030003)){printf("unsupported header %x\n",h);break;}
        printf("method=%x count=%u data=%x\n",h&0xffff,n,get(command_data(p+4,4)));
        p+=4+n*4;
    }
}
static U callbacks[4],pad_ports;
static B audio_config[16]={2}; // primary PCM configuration, silent output
static int video_out(L *g,U nid){
    B *p;
    printf("video %x %lx %lx %lx\n",nid,g[3],g[4],g[5]);
    switch(nid){
    case 0x4692ab35:case 0xed5d96af:
        if(g[3]||g[5]||!g[4]||!(p=ppe_data(&image,g[4],16)))return -1;
        if(nid==0xed5d96af)memcpy(p,audio_config,16);
        else {
            printf("audio channels=%u encoder=%u mixer=%u\n",p[0],p[1],get(p+12));
            if((p[0]!=2&&p[0]!=6&&p[0]!=8)||p[1]||get(p+12)>2)return -1;
            memcpy(audio_config,p,16);
        }
        break;
    case 0x40e895d3:{
        if(!g[4]||!(p=ppe_data(&image,g[4],4)))return -1;
        U val=0;
        switch(g[3]){
        case 0x111:case 0x112:val=1;break; // English, Cross confirms
        case 0x114:case 0x115:case 0x116:case 0x117:case 0x121:case 0x123:case 0x141:break;
        default:return -1;
        }
        put(p,val);break;
    }
    case 0x9d98afa0:
        if(g[3]>=4||!mapped(g[4],8,4)||g[5])return -1;
        callbacks[g[3]]=g[4];break;
    case 0x189a74da:break; // empty system event queue
    case 0x75bbb672:case 0xe5e2b09d:
        if(g[3]>1)return -1;
        g[3]=!g[3];return 0;
    case 0x1e930eef: // one HDMI display with a 720p mode
        if(g[3]||g[4]||!g[5]||!(p=ppe_data(&image,g[5],456)))return -1;
        __builtin_memset(p,0,456);p[0]=p[1]=p[4]=p[5]=p[6]=1;
        p[32]=2;p[33]=1;p[35]=2;p[39]=4;break;
    case 0xa322db75:g[3]=!g[3]&&g[4]==2&&(g[5]==0||g[5]==2);return 0;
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
