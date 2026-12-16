// Single guest, one linear command buffer. No wrap or completion simulation.
enum { CTX=BRIDGE+0x40000, CTRL=CTX+64, LABEL=CTX+4096,
       LOCAL=0xc0000000u, VRAM_SIZE=256*1024*1024 };
static B vram[VRAM_SIZE];
static U io,io_len,cmd_len,next_io_off;
static struct { L ea; U size,off; } ea_map[32];
static U ea_maps;
static L io_to_ea(U off){
    if(off<io_len)return io+off;
    for(U i=0;i<ea_maps;i++)if(off>=ea_map[i].off&&off-ea_map[i].off<ea_map[i].size)return ea_map[i].ea+(off-ea_map[i].off);
    return 0;
}
static U display[8],flip_mode,flip_status;
static U registered,flipped;
static U left_stick=0x00800080;
static U buttons,vblank_handler,flip_handler,gcm_cb_opd;
static B *graphics_access(L at,U n){
    if(at>=LOCAL&&n<=VRAM_SIZE&&at-LOCAL<=VRAM_SIZE-n)return vram+(at-LOCAL);
    return vm_access(at,n);
}
static U surf_off,surf_pitch,clear_val,prim_mode,tex_off[3],tex_fmt[3],tex_wh[3],tex_pitch[3];
#ifdef LIBRARY_APP
#include "launcher/gpu_gles.h"
static U vp_dirty_lo=468,vp_dirty_hi;
#endif
#include "rsx_draw.h"
#include "rsx_ranges.h"
static B *rsx_tex_ptr(U i,U bytes){
    if((tex_fmt[i]&3)==2){
        L ea=io_to_ea(tex_off[i]);
        if(!ea&&ea_maps&&tex_off[i]>=ea_map[ea_maps-1].off)
            ea=ea_map[ea_maps-1].ea+(tex_off[i]-ea_map[ea_maps-1].off);
        return ea?ppe_data(&image,ea,bytes):0;
    }
    return (tex_off[i]<=VRAM_SIZE&&bytes<=VRAM_SIZE-tex_off[i])?vram+tex_off[i]:0;
}
static void rsx_yuv_blit(void){
    if(surf_off>VRAM_SIZE-5120*720)return;
    U yp=tex_pitch[0]?tex_pitch[0]:640,up=tex_pitch[1]?tex_pitch[1]:320,vp=tex_pitch[2]?tex_pitch[2]:320;
    B *Y=rsx_tex_ptr(0,yp*480),*U_p=rsx_tex_ptr(1,up*240),*V_p=rsx_tex_ptr(2,vp*240),*dst=vram+surf_off;
    if(!Y||!U_p||!V_p)return;
#ifdef LIBRARY_APP
    gpu_gles_yuv_blit(vram,VRAM_SIZE,surf_off,Y,yp,U_p,up,V_p,vp);
    return;
#endif
    for(int y=0;y<720;y++){
        int sy=(y*480)/720,cy=sy>>1;
        B *yr=Y+sy*yp,*ur=U_p+cy*up,*vr=V_p+cy*vp,*dr=dst+y*5120;
        for(int x=0;x<1280;x+=2){
            int sx=(x*640)/1280,cx=sx>>1;
            int y0=yr[sx]-16,y1=yr[sx+1]-16,u=ur[cx]-128,v=vr[cx]-128;
            int r0=(298*y0+409*v+128)>>8,g0=(298*y0-100*u-208*v+128)>>8,b0=(298*y0+516*u+128)>>8;
            int r1=(298*y1+409*v+128)>>8,g1=(298*y1-100*u-208*v+128)>>8,b1=(298*y1+516*u+128)>>8;
            dr[0]=255;dr[1]=r0<0?0:r0>255?255:r0;dr[2]=g0<0?0:g0>255?255:g0;dr[3]=b0<0?0:b0>255?255:b0;
            dr[4]=255;dr[5]=r1<0?0:r1>255?255:r1;dr[6]=g1<0?0:g1>255?255:g1;dr[7]=b1<0?0:b1>255?255:b1;
            dr+=8;
        }
    }
}
static int labels(void){
    U end=get(mainmem+CTRL),at=get(mainmem+CTRL+4),target=4096,ret[8],sp=0;
    if(!end)return 1;
    if(!at)at=end>=io_len?(end&~(U)(BLOCK-1)):4096;
    if(!io_to_ea(end))return 0;
    U limit=0;
    while(at!=end&&limit++<65536){
        L ea=io_to_ea(at);if(!ea)return 0;
        B *p=ppe_data(&image,ea,4);if(!p)return 0;
        U h=get(p);
        if(!h){at+=4;continue;}
        if((h&0xe0000003)==0x20000000){at=h&0x1ffffffc;continue;}
        if((h&0x00000003)==0x00000002){if(sp>=8)return 0;ret[sp++]=at+4;at=h&0xfffffffc;continue;}
        if(h==0x00020000){at=sp?ret[--sp]:at+4;continue;}
        U n=(h>>18)&2047,m=h&0xffff;
        if((h&0x90030003)||!n)return 0;
        B *dp=ppe_data(&image,ea,4+4*n);if(!dp)return 0;
        if((m<=0x328&&m+4*n>0x300)||(m<=0xa74&&m+4*n>0xa6c)||m==0x08e4||m==0x1d60){
            for(U k=0;k<n;k++)rsx_state(m+((h&0x40000000)?0:4*k),get(dp+4+4*k));
        }
        if(n==1&&(m==0x1d6c||m==0x0064)){
            U v=get(dp+4);
            if(v>=4096||v%16)return 0;
            target=v;
        }else if(n==1&&(m==0x1d70||m==0x0068)){
            if(target>=4096)return 0;
            U v=get(dp+4);
            put(mainmem+LABEL+target,(v&0xff00ff00)|((v&255)<<16)|((v>>16)&255));
        }else if(m==0x0200&&n>=2){
            surf_w=get(dp+4)>>16;surf_h=get(dp+8)>>16;
            if(!surf_w||surf_w>1280)surf_w=1280;if(!surf_h||surf_h>720)surf_h=720;
        }else if(m==0x0208&&n>=3){
            surf_pitch=get(dp+8);surf_off=get(dp+12);
        }else if(m==0x020c&&n>=1){
            surf_pitch=get(dp+4);if(n>=2)surf_off=get(dp+8);
        }else if(m==0x0210&&n>=1){
            surf_off=get(dp+4);
        }else if(m==0x1d90&&n>=1){
            clear_val=get(dp+4);
        }else if(m==0x1d94&&n>=1){
            U cm=get(dp+4);
#ifdef LIBRARY_APP
            gpu_gles_clear(vram,VRAM_SIZE,surf_off,surf_w,surf_h,surf_pitch,cm,clear_val);
#else
            if((cm&0xf0)&&surf_off<=VRAM_SIZE-5120*720){
                U c=__builtin_bswap32(clear_val),p=surf_pitch?surf_pitch:5120;
                for(U y=0;y<surf_h;y++)for(U x=0;x<surf_w;x++)__builtin_memcpy(vram+surf_off+y*p+4*x,&c,4);
            }
            if(cm&3)for(U i=0;i<1280*720;i++)zbuf[i]=1.0f;
#endif
        }else if(m>=0x1a00&&m<=0x1a58){
            U ti=(m-0x1a00)>>5,tm=(m-0x1a00)&31;
            if(ti<3){
                if(tm==0){tex_off[ti]=get(dp+4);if(n>=2)tex_fmt[ti]=get(dp+8);}
                else if(tm==4)tex_fmt[ti]=get(dp+4);
                else if(tm==0x18)tex_wh[ti]=get(dp+4);
            }
        }else if(m>=0x1840&&m<=0x1848&&n>=1){
            tex_pitch[(m-0x1840)>>2]=get(dp+4)&0xfffff;
        }else if(m>=0x1680&&m<0x16c0&&n>=1){
            U vi=(m-0x1680)>>2;
            for(U k=0;k<n&&vi+k<16;k++)voff[vi+k]=get(dp+4+4*k);
        }else if(m>=0x1740&&m<0x1780&&n>=1){
            U vi=(m-0x1740)>>2;
            for(U k=0;k<n&&vi+k<16;k++)vfmt[vi+k]=get(dp+4+4*k);
        }else if(m==0x1e9c&&n>=1){
            vp_load=get(dp+4)&511;
        }else if(m>=0x0b80&&m<0x0c00&&n>=4){
            for(U k=0;k+3<n&&vp_load<512;k+=4,vp_load++)
                for(U w=0;w<4;w++)vp_prog[vp_load][w]=get(dp+4+4*(k+w));
            vp_gen++;
        }else if(m==0x1ea0&&n>=1){
            vp_start=get(dp+4)&511;
        }else if(m==0x1efc&&n>=5){
            vp_cload=get(dp+4)%468;
            U sc=vp_cload;
            for(U k=1;k+3<n&&vp_cload<468;k+=4,vp_cload++)
                for(U w=0;w<4;w++){U u=get(dp+4+4*(k+w));__builtin_memcpy(&vp_const[vp_cload][w],&u,4);}
#ifdef LIBRARY_APP
            if(vp_cload>sc){
                if(sc<vp_dirty_lo)vp_dirty_lo=sc;
                if(vp_cload-1>vp_dirty_hi)vp_dirty_hi=vp_cload-1;
            }
#endif
        }else if(m==0x0a20&&n>=8){
            U u0=get(dp+4),u1=get(dp+8),u2=get(dp+12),u4=get(dp+20),u5=get(dp+24),u6=get(dp+28);
            __builtin_memcpy(&vp_ox,&u0,4);__builtin_memcpy(&vp_oy,&u1,4);
            __builtin_memcpy(&vp_sx,&u4,4);__builtin_memcpy(&vp_sy,&u5,4);
#ifdef LIBRARY_APP
            {
                static int zlog;
                if(!zlog++){
                    float oz,sz;
                    __builtin_memcpy(&oz,&u2,4);__builtin_memcpy(&sz,&u6,4);
                    extern int __android_log_print(int,const char*,const char*,...);
                    __android_log_print(4,"CellGPU","Viewport Z: oz=%g sz=%g ox=%g sx=%g oy=%g sy=%g",oz,sz,vp_ox,vp_sx,vp_oy,vp_sy);
                }
            }
#endif
        }else if(m==0x181c&&n>=1){
            idx_off=get(dp+4);if(n>=2)idx_dma=get(dp+8);
        }else if(m==0x1820&&n>=1){
            idx_dma=get(dp+4);
        }else if(m==0x1808&&n>=1){
            prim_mode=get(dp+4);
        }else if(m==0x1824&&n>=1){
            rsx_ranges(dp+4,n,1);
        }else if(m==0x1814&&n>=1){
            if(prim_mode==6&&(tex_fmt[0]&0xff00)==0xa100&&
               tex_wh[0]==0x028001e0&&tex_wh[1]==0x014000f0&&tex_wh[2]==0x014000f0){
                rsx_yuv_blit();
            }else{
                rsx_ranges(dp+4,n,0);
            }
        }
        at+=4+4*n;
    }
    put(mainmem+CTRL+4,end);return at==end;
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
        if(io||a%4||!writable||b<4096||b>c||b%4||!c||c>VM_SIZE||c%BLOCK||d%BLOCK)return -1;
        if(d>=VM_BASE&&d<=VM_BASE+VM_SIZE-c){
            for(L i=0;i<c;i+=BLOCK)if(!vm_access(d+i,1))return -1;
        }else if(d<heap_start*PAGE||d>BRIDGE||c>BRIDGE-d)return -1;
        io=d;io_len=c;cmd_len=b;next_io_off=c;
        image.extra=graphics_access;
#ifdef CELL_PPE_JIT
        jit_fast.vram=vram;
#endif
        put(mainmem+CTX,io+4096);put(mainmem+CTX+4,io+cmd_len-4);
        put(mainmem+CTX+8,io+4096);put(mainmem+CTX+12,gcm_cb_opd);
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
        else{
            U found=0;
            for(U i=0;i<ea_maps;i++)if(a>=ea_map[i].ea&&a-ea_map[i].ea<ea_map[i].size){
                put(out,ea_map[i].off+(a-ea_map[i].ea));found=1;break;
            }
            if(!found)return -1;
        }
        break;
    case 0xa114ec67:
        if(!b||(a%BLOCK)||(b%BLOCK)||ea_maps>=32||next_io_off+b>256*1024*1024)return -1;
        if(!ppe_data(&image,a,b))return -1;
        out=ppe_data(&image,c,4);if(!out)return -1;
        ea_map[ea_maps++]=(typeof(ea_map[0])){a,b,next_io_off};
        put(out,next_io_off);
        next_io_off+=b;
        break;
    case 0x055bd74d:{
        static const U pitches[]={0x200,0x300,0x400,0x500,0x600,0x700,0x800,0xa00,0xc00,0xe00,
            0x1000,0x1400,0x1800,0x1c00,0x2000,0x2800,0x3000,0x3800,0x4000,0x5000,0x6000,0x7000,
            0x8000,0xa000,0xc000,0xe000,0x10000};
        U res=0;
        for(U i=0;i<sizeof pitches/sizeof*pitches;i++)if(pitches[i]>=a){res=pitches[i];break;}
        g[3]=res;return 0;
    }
    case 0x9dc04436:
        if(a>=8)return -1;
        break;
    case 0xbc982946:
        break;
    case 0x21397818:{
        B *ctxp=ppe_data(&image,a,16);
        if(b>=8||!(registered&(1u<<b))||!ctxp)return -1;
        if(!get(ctxp+12))put(ctxp+12,gcm_cb_opd);
        labels();
        flipped=b+1;flip_status=0;g[3]=0;
        return 2;
    }
    case 0x4d7ce993:
        if(a>4)return -1;
        break;
    case 0xa91b0402:
        if(a&&!mapped(a,8,4))return -1;
        vblank_handler=a;break;
    case 0xa41ef7e8:
        if(a&&!mapped(a,8,4))return -1;
        flip_handler=a;break;
    case 0xefd00f54:
        for(U i=0;i<ea_maps;i++)if(ea_map[i].ea==a){ea_map[i]=ea_map[--ea_maps];break;}
        break;
    default:return -1;
    }
    g[3]=0;return 0;
}
static void report_fifo(void){
    if(!io)return;
    if(flipped)return;
    U end=get(mainmem+CTX+8),put_off=get(mainmem+CTRL);
    printf("FIFO current=%x put=%x\n",end,put_off);
    if(end<io+4096||end>io+cmd_len||end%4)return;
    for(U p=io+4096;p<end;){
        B *hp=ppe_data(&image,p,4);if(!hp)break;
        U h=get(hp),n=h>>18&2047;
        if(!n||n>(end-p-4)/4||(h&0xb0030003)){printf("unsupported header %x\n",h);break;}
        B *dp=ppe_data(&image,p+4,4);if(!dp)break;
        printf("method=%x count=%u data=%x\n",h&0xffff,n,get(dp));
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
    case 0x4692ab35:
        if(g[3]||!(p=ppe_data(&image,g[4],16))||(g[5]&&!ppe_data(&image,g[5],8)))return -1;
        break;
    case 0x75bbb672:
        if(g[3])return -1;
        g[3]=1;return 0;
    case 0x1e930eef:
        if(g[3]||g[4]||!(p=ppe_data(&image,g[5],292)))return -1;
        __builtin_memset(p,0,292);
        p[0]=1;p[1]=1;p[4]=1;p[6]=1;
        p[36]=2;p[37]=1;p[39]=2;p[43]=1;
        break;
    case 0xa322db75:
        if(g[3])return -1;
        g[3]=(g[4]==2);return 0;
    case 0x40e895d3:
        if(!(p=ppe_data(&image,g[4],4)))return -1;
        put(p,(g[3]==0x111||g[3]==0x112)?1:g[3]==0x118?2:0);
        break;
    case 0xfbd5c856: // cellSaveDataAutoLoad2
        g[3]=0x8002b407u;return 0;
    default:return -1;
    }
    g[3]=0;return 0;
}
