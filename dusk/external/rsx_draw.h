// Software RSX 2D/3D textured triangle rasterizer for CELL-ARM-Lab.
static U surf_fmt,blend_en,blend_s,blend_d,depth_en,idx_off,idx_dma,rsx_draws,rsx_tris,rsx_3d_tris,rsx_px,rsx_skip_draw,rsx_coarse_3d,rsx_idx_draws;
#include "rsx_state.h"
static U surf_w=1280,surf_h=720;
static float vp_ox=640.f,vp_oy=360.f,vp_sx=640.f,vp_sy=-360.f;
static float zbuf[1280*720];
static U vp_load,vp_cload,vp_start,vp_log_done,vp_gen=1;
static float vp_const[468][4];
static U vp_prog[512][4];
static U voff[16],vfmt[16];
static const B *dxt_cache_blk,*dxt_cache_tp;
static U dxt_cache_fmt,dxt_cache_bx=~0u,dxt_cache_by=~0u;
// Hold a working set of decoded 4x4 blocks. The generation changes on
// every draw because the guest may have replaced data at the same address.
static struct {U generation,offset; B rgba[16][4];} dxt_lines[1024];
static U dxt_generation;
static B (*dxt_cache_px)[4];
static void dxt_begin(void){
    dxt_cache_tp=dxt_cache_blk=0;
    if(!++dxt_generation){__builtin_memset(dxt_lines,0,sizeof(dxt_lines));dxt_generation=1;}
}
static U rsx_morton(U x,U y,U w,U h){
    if(w==h&&(w&(w-1))==0){
        x=(x|(x<<8))&0x00FF00FFu;x=(x|(x<<4))&0x0F0F0F0Fu;x=(x|(x<<2))&0x33333333u;x=(x|(x<<1))&0x55555555u;
        y=(y|(y<<8))&0x00FF00FFu;y=(y|(y<<4))&0x0F0F0F0Fu;y=(y|(y<<2))&0x33333333u;y=(y|(y<<1))&0x55555555u;
        return x|(y<<1);
    }
    U res=0,bit=1,xb=0,yb=0;
    while((1u<<xb)<w||(1u<<yb)<h){
        if((1u<<xb)<w){if(x&1)res|=bit;x>>=1;bit<<=1;xb++;}
        if((1u<<yb)<h){if(y&1)res|=bit;y>>=1;bit<<=1;yb++;}
    }
    return res;
}
static void rsx_dxt_decode_block(const B *blk,U base_fmt){
    const B *cblk=base_fmt==0x86?blk:blk+8;
    U c0=cblk[0]|((U)cblk[1]<<8),c1=cblk[2]|((U)cblk[3]<<8);
    U r0=((c0>>11)&31)*255/31,g0=((c0>>5)&63)*255/63,b0=(c0&31)*255/31;
    U r1=((c1>>11)&31)*255/31,g1=((c1>>5)&63)*255/63,b1=(c1&31)*255/31;
    U code=cblk[4]|((U)cblk[5]<<8)|((U)cblk[6]<<16)|((U)cblk[7]<<24);
    B pal[4][4]={{255,(B)r0,(B)g0,(B)b0},{255,(B)r1,(B)g1,(B)b1},{255,0,0,0},{255,0,0,0}};
    if(c0>c1||base_fmt!=0x86){
        pal[2][1]=(B)((2*r0+r1)/3);pal[2][2]=(B)((2*g0+g1)/3);pal[2][3]=(B)((2*b0+b1)/3);
        pal[3][1]=(B)((r0+2*r1)/3);pal[3][2]=(B)((g0+2*g1)/3);pal[3][3]=(B)((b0+2*b1)/3);
    }else{
        pal[2][1]=(B)((r0+r1)>>1);pal[2][2]=(B)((g0+g1)>>1);pal[2][3]=(B)((b0+b1)>>1);
        pal[3][0]=0;
    }
    uint64_t ab=0;U a0=0,a1=0;
    if(base_fmt==0x88){
        a0=blk[0];a1=blk[1];
        for(int k=0;k<6;k++)ab|=((uint64_t)blk[2+k])<<(8*k);
    }
    for(U i=0;i<16;i++){
        U idx=(code>>(2*i))&3;
        dxt_cache_px[i][0]=pal[idx][0];dxt_cache_px[i][1]=pal[idx][1];
        dxt_cache_px[i][2]=pal[idx][2];dxt_cache_px[i][3]=pal[idx][3];
        if(base_fmt==0x87){
            U a=blk[(i>>1)];
            dxt_cache_px[i][0]=((i&1)?(a>>4):(a&15))*17;
        }else if(base_fmt==0x88){
            U ai=(U)((ab>>(3*i))&7);
            if(ai==0)dxt_cache_px[i][0]=(B)a0;
            else if(ai==1)dxt_cache_px[i][0]=(B)a1;
            else if(a0>a1)dxt_cache_px[i][0]=(B)(((8-ai)*a0+(ai-1)*a1)/7);
            else if(ai==6)dxt_cache_px[i][0]=0;
            else if(ai==7)dxt_cache_px[i][0]=255;
            else dxt_cache_px[i][0]=(B)(((6-ai)*a0+(ai-1)*a1)/5);
        }
    }
}
static B *rsx_tex_base(U i,U bytes){
    if((tex_fmt[i]&3)==2){
        L ea=io_to_ea(tex_off[i]);
        if(!ea&&ea_maps&&tex_off[i]>=ea_map[ea_maps-1].off)
            ea=ea_map[ea_maps-1].ea+(tex_off[i]-ea_map[ea_maps-1].off);
        return ea?ppe_data(&image,ea,bytes):0;
    }
    return (tex_off[i]<=VRAM_SIZE&&bytes<=VRAM_SIZE-tex_off[i])?vram+tex_off[i]:0;
}
static U rsx_texture_span(U fmt,U w,U h,U pitch){
    if(!w||!h||w>2048||h>2048)return 0;
    U base=(fmt>>8)&0x9f;
    U bytes=base==0x81?1:base==0x85?4:base==0x86?8:(base==0x87||base==0x88)?16:0;
    if(!bytes)return 0;
    if(bytes>=8){w=(w+3)/4;h=(h+3)/4;}
    if(fmt&(1u<<13)){
        if(!pitch)pitch=w*bytes;
        if(pitch<w*bytes||pitch>0xfffff)return 0;
        return (h-1)*pitch+w*bytes;
    }
    return (rsx_morton(w-1,h-1,w,h)+1)*bytes;
}
static void rsx_sample(const B *tp,U fmt,U w,U h,U pitch,float u,float v,B *argb){
    if(u<0.f||u>=1.f){int ui=(int)u;u-=ui;if(u<0.f)u+=1.f;}
    if(v<0.f||v>=1.f){int vi=(int)v;v-=vi;if(v<0.f)v+=1.f;}
    U px=(U)(u*(float)w);if(px>=w)px=w-1;
    U py=(U)(v*(float)h);if(py>=h)py=h-1;
    U base_fmt=(fmt>>8)&0x9f,lin=(fmt>>13)&1;
    if(base_fmt==0x85){
        U off=lin?(py*(pitch?pitch:w*4)+px*4):(rsx_morton(px,py,w,h)*4);
        __builtin_memcpy(argb,tp+off,4);
    }else if(base_fmt==0x81){
        U off=lin?(py*(pitch?pitch:w)+px):rsx_morton(px,py,w,h);
        argb[0]=tp[off];argb[1]=255;argb[2]=255;argb[3]=255;
    }else if(base_fmt==0x86||base_fmt==0x87||base_fmt==0x88){
        U bx=px>>2,by=py>>2,lx=px&3,ly=py&3;
        if(tp!=dxt_cache_tp||bx!=dxt_cache_bx||by!=dxt_cache_by||base_fmt!=dxt_cache_fmt){
            U bsz=base_fmt==0x86?8:16,bw=(w+3)>>2,bh=(h+3)>>2;
            U boff=lin?(by*(pitch?pitch:bw*bsz)+bx*bsz):(rsx_morton(bx,by,bw,bh)*bsz);
            const B *blk=tp+boff;
            if(blk!=dxt_cache_blk||base_fmt!=dxt_cache_fmt){
                U slot=(bx+by*67u)&1023;
                dxt_cache_px=dxt_lines[slot].rgba;
                if(!dxt_generation||dxt_lines[slot].generation!=dxt_generation||
                   dxt_lines[slot].offset!=boff||tp!=dxt_cache_tp||base_fmt!=dxt_cache_fmt){
                    rsx_dxt_decode_block(blk,base_fmt);
                    dxt_lines[slot].offset=boff;
                    dxt_lines[slot].generation=dxt_generation;
                }
                dxt_cache_blk=blk;dxt_cache_fmt=base_fmt;
            }
            dxt_cache_tp=tp;dxt_cache_bx=bx;dxt_cache_by=by;
        }
        __builtin_memcpy(argb,dxt_cache_px[(ly<<2)|lx],4);
    }else{argb[0]=255;argb[1]=255;argb[2]=255;argb[3]=255;}
}
static B *rsx_vptr(U attr,U idx){
    U fmt=vfmt[attr],sz=(fmt>>4)&15,stride=(fmt>>8)&255;
    if(!sz||!stride)return 0;
    U off=voff[attr];
    if(off&0x80000000u){
        L ea=io_to_ea((off&0x7fffffffu)+idx*stride);
        return ea?ppe_data(&image,ea,16):0;
    }
    U v=off+idx*stride;
    return (v<=VRAM_SIZE-16)?vram+v:0;
}
static float rsx_f32(B *p){
    U u=get(p);float f;__builtin_memcpy(&f,&u,4);return f;
}
typedef struct { float x,y,z,w,u,v; B c[4]; } RsxVert;
#include "rsx_half.h"
static void rsx_vp_attr(U attr,U idx,float *out){
    out[0]=0.f;out[1]=0.f;out[2]=0.f;out[3]=1.f;
    if(attr==3){out[0]=1.f;out[1]=1.f;out[2]=1.f;out[3]=1.f;}
    B *p=rsx_vptr(attr,idx);if(!p)return;
    U fmt=vfmt[attr],tf=fmt&15,sz=(fmt>>4)&15;if(sz>4)sz=4;
    for(U k=0;k<sz;k++){
        if(tf==1)out[k]=(float)(int16_t)half(p+2*k)/32767.f;
        else if(tf==2)out[k]=rsx_f32(p+4*k);
        else if(tf==3)out[k]=rsx_f16(half(p+2*k));
        else if(tf==4)out[k]=(float)p[k]/255.f;
        else if(tf==5)out[k]=(float)(int16_t)half(p+2*k);
        else if(tf==7)out[k]=(float)p[k];
        else if(tf==6)out[k]=(float)p[k];
    }
}
static void rsx_vp_src(U s,float vr[32][4],float vin[16][4],U iidx,const float *cval,int abs_f,float *dst){
    static const float z4[4]={0.f,0.f,0.f,0.f};
    U typ=s&3,reg=(s>>2)&0x3f,swz=(s>>8)&0xff,neg=(s>>16)&1;
    const float *base=typ==1?vr[reg&31]:typ==2?vin[iidx&15]:typ==3?cval:z4;
    for(int k=0;k<4;k++){
        float v=base[(swz>>(6-2*k))&3];
        if(abs_f&&v<0.f)v=-v;
        if(neg)v=-v;
        dst[k]=v;
    }
}
static void rsx_vp_exec(U idx,RsxVert *vt){
#if defined(LIBRARY_APP) && defined(RSX_TRACE_SKIN)
    extern int __android_log_print(int,const char*,const char*,...);
    static U sampled;
    int trace=(vfmt[7]&255)==0x47 && sampled<1;
    if(trace){
        sampled++;
        float indices[4],weights[4];
        rsx_vp_attr(7,idx,indices);rsx_vp_attr(1,idx,weights);
        __android_log_print(4,"CellSkin","idx %u bones %g %g %g %g weights %g %g %g %g",idx,indices[0],indices[1],indices[2],indices[3],weights[0],weights[1],weights[2],weights[3]);
    }
#endif
    float vr[32][4],vin[16][4],vo[16][4];
    int address[2][4]={{0}};
    float condition[2][4]={{0}};
    B vin_ok[16]={0};
    for(int i=0;i<32;i++)vr[i][0]=vr[i][1]=vr[i][2]=vr[i][3]=0.f;
    for(int i=0;i<16;i++)vo[i][0]=vo[i][1]=vo[i][2]=vo[i][3]=(i==1)?1.f:0.f;
    vo[0][3]=1.f;
    for(U step=0,vpc=vp_start;step<128&&vpc<512;step++,vpc++){
        U w0=vp_prog[vpc][0],w1=vp_prog[vpc][1],w2=vp_prog[vpc][2],w3=vp_prog[vpc][3];
        if(!(w0|w1|w2|w3))break;
        int *a0=address[(w0>>24)&1];
        float *cc=condition[(w0>>25)&1];
        U enabled=15;
        if(w0&(1u<<13)){
            U comparison=(w0>>10)&7;
            for(int k=0;k<4;k++){
                float code=cc[(w0>>(8-2*k))&3];
                U flag=code<0?1:code==0?2:4;
                if(!(comparison&flag))enabled&=~(8u>>k);
            }
        }
        U vop=(w1>>22)&31,sop=w1>>27;
        U cidx=(w1>>12)&0x3ff,iidx=(w1>>8)&15;
        if(w3&2){int ci=(int)cidx+a0[w0&3];cidx=(ci>=0&&ci<468)?(U)ci:0;}
        else if(cidx>=468)cidx=0;
        const float *cv=vp_const[cidx];
        if(!vin_ok[iidx]){rsx_vp_attr(iidx,idx,vin[iidx]);vin_ok[iidx]=1;}
        U s0=((w1&0xff)<<9)|(w2>>23),s1=(w2>>6)&0x1ffff,s2=((w2&0x3f)<<11)|(w3>>21);
        float a[4],b[4],c[4],vout[4]={0},sr[4]={0};
        if(vop){
            rsx_vp_src(s0,vr,vin,iidx,cv,(w0>>21)&1,a);
            rsx_vp_src(s1,vr,vin,iidx,cv,(w0>>22)&1,b);
            rsx_vp_src(s2,vr,vin,iidx,cv,(w0>>23)&1,c);
            if(vop==1)for(int k=0;k<4;k++)vout[k]=a[k];
            else if(vop==2)for(int k=0;k<4;k++)vout[k]=a[k]*b[k];
            else if(vop==3)for(int k=0;k<4;k++)vout[k]=a[k]+c[k];
            else if(vop==4)for(int k=0;k<4;k++)vout[k]=a[k]*b[k]+c[k];
            else if(vop==5){float d=a[0]*b[0]+a[1]*b[1]+a[2]*b[2];vout[0]=vout[1]=vout[2]=vout[3]=d;}
            else if(vop==6){float d=a[0]*b[0]+a[1]*b[1]+a[2]*b[2]+b[3];vout[0]=vout[1]=vout[2]=vout[3]=d;}
            else if(vop==7){float d=a[0]*b[0]+a[1]*b[1]+a[2]*b[2]+a[3]*b[3];vout[0]=vout[1]=vout[2]=vout[3]=d;}
            else if(vop==9)for(int k=0;k<4;k++)vout[k]=a[k]<b[k]?a[k]:b[k];
            else if(vop==10)for(int k=0;k<4;k++)vout[k]=a[k]>b[k]?a[k]:b[k];
            else if(vop==11)for(int k=0;k<4;k++)vout[k]=a[k]<b[k]?1.f:0.f;
            else if(vop==12)for(int k=0;k<4;k++)vout[k]=a[k]>=b[k]?1.f:0.f;
            else if(vop==13){
                U wm=(w3>>13)&enabled;
                int *target=address[(w0>>15)&1];
                for(int k=0;k<4;k++)if(wm&(8>>k)){float fl=a[k];int iv=(int)fl;if((float)iv>fl)iv--;target[k]=iv;}
            }
            else if(vop==14)for(int k=0;k<4;k++){float fl=a[k];int iv=(int)fl;if((float)iv>fl)iv--;vout[k]=fl-(float)iv;}
            else if(vop==15)for(int k=0;k<4;k++){float fl=a[k];int iv=(int)fl;if((float)iv>fl)iv--;vout[k]=(float)iv;}
        }
        if(sop){
            rsx_vp_src(s2,vr,vin,iidx,cv,(w0>>23)&1,c);
            float sv=c[0];
            if(sop==1)sr[0]=sv;
            else if(sop==2)sr[0]=sv!=0.f?1.f/sv:0.f;
            else if(sop==3)sr[0]=sv!=0.f?1.f/sv:0.f;
            else if(sop==4)sr[0]=sv>0.f?1.f/__builtin_sqrtf(sv):0.f;
            sr[1]=sr[2]=sr[3]=sr[0];
        }
#if defined(LIBRARY_APP) && defined(RSX_TRACE_SKIN)
        if(trace)__android_log_print(4,"CellSkin","%u op %u/%u attr %u const %u relative %u addr %d mask %x enabled %x temp %u out %u result %.3g %.3g %.3g %.3g",step,vop,sop,iidx,cidx,(w3>>1)&1,a0[w0&3],(w3>>13)&15,enabled,(w0>>15)&63,(w3>>2)&31,vout[0],vout[1],vout[2],vout[3]);
#endif
        if(vop&&vop!=13){
            U vdst=(w0>>15)&0x3f,wm=(w3>>13)&enabled,oreg=(w3>>2)&31;
            if(w0&(1u<<14))for(int k=0;k<4;k++)if(wm&(8>>k))cc[k]=vout[k];
            if(vdst<32)for(int k=0;k<4;k++)if(wm&(8>>k))vr[vdst][k]=vout[k];
            if(oreg<16&&(w0&(1u<<30)))for(int k=0;k<4;k++)if(wm&(8>>k))vo[oreg][k]=vout[k];
        }
        if(sop){
            U sdst=(w3>>7)&0x3f,sm=(w3>>17)&enabled,oreg=(w3>>2)&31;
            if(w0&(1u<<29))for(int k=0;k<4;k++)if(sm&(8>>k))cc[k]=sr[k];
            if(sdst<32)for(int k=0;k<4;k++)if(sm&(8>>k))vr[sdst][k]=sr[k];
            if(oreg<16&&!(w0&(1u<<30)))for(int k=0;k<4;k++)if(sm&(8>>k))vo[oreg][k]=sr[k];
        }
        if(w3&1)break;
    }
    vt->x=vo[0][0];vt->y=vo[0][1];vt->z=vo[0][2];vt->w=vo[0][3];
    vt->u=vo[7][0];vt->v=vo[7][1];
    for(int k=0;k<4;k++){float c=vo[1][k]*255.f;vt->c[k]=c<=0.f?0:c>=255.f?255:(B)c;}
}
static int rsx_read_vertex(U idx,RsxVert *vt,int is3d){
    if(is3d&&(vfmt[1]&0xf0)&&(vp_prog[vp_start][0]|vp_prog[vp_start][1]|vp_prog[vp_start][2]|vp_prog[vp_start][3])){
        rsx_vp_exec(idx,vt);return 1;
    }
    B *p=rsx_vptr(0,idx);if(!p)return 0;
    float px=rsx_f32(p),py=rsx_f32(p+4),pz=rsx_f32(p+8);
    if(is3d){
        float mx=px*vp_const[12][0]+py*vp_const[13][0]+pz*vp_const[14][0]+vp_const[15][0];
        float my=px*vp_const[12][1]+py*vp_const[13][1]+pz*vp_const[14][1]+vp_const[15][1];
        float mz=px*vp_const[12][2]+py*vp_const[13][2]+pz*vp_const[14][2]+vp_const[15][2];
        float mw=px*vp_const[12][3]+py*vp_const[13][3]+pz*vp_const[14][3]+vp_const[15][3];
        if(mw==0.f)mw=1.f;
        float vx=mx*vp_const[4][0]+my*vp_const[5][0]+mz*vp_const[6][0]+mw*vp_const[7][0];
        float vy=mx*vp_const[4][1]+my*vp_const[5][1]+mz*vp_const[6][1]+mw*vp_const[7][1];
        float vz=mx*vp_const[4][2]+my*vp_const[5][2]+mz*vp_const[6][2]+mw*vp_const[7][2];
        float vw=mx*vp_const[4][3]+my*vp_const[5][3]+mz*vp_const[6][3]+mw*vp_const[7][3];
        vt->x=vx*vp_const[0][0]+vy*vp_const[1][0]+vz*vp_const[2][0]+vw*vp_const[3][0];
        vt->y=vx*vp_const[0][1]+vy*vp_const[1][1]+vz*vp_const[2][1]+vw*vp_const[3][1];
        vt->z=vx*vp_const[0][2]+vy*vp_const[1][2]+vz*vp_const[2][2]+vw*vp_const[3][2];
        vt->w=vx*vp_const[0][3]+vy*vp_const[1][3]+vz*vp_const[2][3]+vw*vp_const[3][3];
    }else{
        if(!(px>=-2048.f&&px<=4096.f&&py>=-2048.f&&py<=4096.f))return 0;
        if(tex_off[0]==0xdc8000&&(surf_off==display[0]||surf_off==display[1])&&px>=-1.01f&&px<=1.01f&&py>=-1.01f&&py<=1.01f){
            vt->x=(px+1.f)*640.f;vt->y=(1.f-py)*360.f;
        }else{vt->x=px;vt->y=py;}
        vt->z=0.f;vt->w=1.f;
    }
    B *cp=rsx_vptr(3,idx);
    if(cp){vt->c[0]=cp[0];vt->c[1]=cp[1];vt->c[2]=cp[2];vt->c[3]=cp[3];}
    else{vt->c[0]=255;vt->c[1]=255;vt->c[2]=255;vt->c[3]=255;}
    B *tp=rsx_vptr(8,idx);
    if(tp){
        U tf=vfmt[8]&15;
        if(tf==2){vt->u=rsx_f32(tp);vt->v=rsx_f32(tp+4);}
        else if(tf==3){vt->u=rsx_f16(half(tp));vt->v=rsx_f16(half(tp+2));}
        else if(tf==7){vt->u=tp[0];vt->v=tp[1];}
        else if(tf==5){vt->u=(int16_t)half(tp)/4096.f;vt->v=(int16_t)half(tp+2)/4096.f;}
        else{vt->u=0.f;vt->v=0.f;}
    }else{vt->u=0.f;vt->v=0.f;}
    return 1;
}
// Reuse transformed vertices only within this draw's immutable shader state.
static U draw_epoch,cache_hits,cache_misses;
static struct {U epoch,index; RsxVert v;} post_transform[4096];
static int rsx_read_vert(U idx,RsxVert *out,int is3d){
    if(!is3d)return rsx_read_vertex(idx,out,0);
    U slot=idx&4095;
    if(post_transform[slot].epoch==draw_epoch&&post_transform[slot].index==idx){
        *out=post_transform[slot].v;cache_hits++;return 1;
    }
    if(!rsx_read_vertex(idx,out,1))return 0;
    post_transform[slot].epoch=draw_epoch;post_transform[slot].index=idx;
    post_transform[slot].v=*out;cache_misses++;
    return 1;
}
#ifdef LIBRARY_APP
#endif
#if defined(LIBRARY_APP) && defined(USE_VK_BATCH)
#include "rsx_batch.h"
extern void gpu_invalidate(void);
extern void gpu_sync(void);
#endif
static void rsx_tri_screen(const RsxVert *v0,const RsxVert *v1,const RsxVert *v2,
                           const B *tp,U tfmt,U tw,U th,U tpitch,int is3d){
    if(surf_off>VRAM_SIZE-5120*720)return;
    rsx_tris++;
    if(rsx_skip_draw)return;
#if defined(LIBRARY_APP) && defined(USE_VK_BATCH)
    gpu_sync();
#endif
    float x0=v0->x,y0=v0->y,x1=v1->x,y1=v1->y,x2=v2->x,y2=v2->y;
    float area=(x1-x0)*(y2-y0)-(y1-y0)*(x2-x0);
    if(area>-0.01f&&area<0.01f)return;
    float inv=1.0f/area;
    int minx=(int)(x0<x1?(x0<x2?x0:x2):(x1<x2?x1:x2));
    int maxx=(int)(x0>x1?(x0>x2?x0:x2):(x1>x2?x1:x2))+1;
    int miny=(int)(y0<y1?(y0<y2?y0:y2):(y1<y2?y1:y2));
    int maxy=(int)(y0>y1?(y0>y2?y0:y2):(y1>y2?y1:y2))+1;
    if(minx<0)minx=0;if(miny<0)miny=0;if(maxx>(int)surf_w)maxx=(int)surf_w;if(maxy>(int)surf_h)maxy=(int)surf_h;
    if(minx>=maxx||miny>=maxy)return;
#if defined(LIBRARY_APP) && defined(USE_VK_BATCH)
    if(gathering){
        U i=projected_count++;
        projected[i][0]=*v0;projected[i][1]=*v1;projected[i][2]=*v2;
        bounds[i].left=minx/16;bounds[i].right=(maxx-1)/16;
        bounds[i].top=miny/16;bounds[i].bottom=(maxy-1)/16;
        return;
    }
#endif
#if defined(LIBRARY_APP) && defined(USE_VK_BATCH)
    gpu_invalidate();
#endif
    U pitch=surf_pitch?surf_pitch:5120;
    float dw0_dx=(y1-y2)*inv,dw1_dx=(y2-y0)*inv;
    float dw0_dy=(x2-x1)*inv,dw1_dy=(x0-x2)*inv;
    float px0=(float)minx+0.5f,py0=(float)miny+0.5f;
    float w0_row=((x1-px0)*(y2-py0)-(y1-py0)*(x2-px0))*inv;
    float w1_row=((x2-px0)*(y0-py0)-(y2-py0)*(x0-px0))*inv;
    float iw0=is3d?1.f/v0->w:1.f,iw1=is3d?1.f/v1->w:1.f,iw2=is3d?1.f/v2->w:1.f;
    float dw2_dx=-dw0_dx-dw1_dx;
    U c0,c1,c2;
    __builtin_memcpy(&c0,v0->c,4);__builtin_memcpy(&c1,v1->c,4);__builtin_memcpy(&c2,v2->c,4);
    int white=c0==~0u&&c1==~0u&&c2==~0u;
    int step=(is3d&&rsx_coarse_3d)?2:1;
    for(int y=miny;y<maxy;y+=step,w0_row+=dw0_dy*step,w1_row+=dw1_dy*step){
        float w_a[3]={w0_row,w1_row,1.0f-w0_row-w1_row},d_a[3]={dw0_dx,dw1_dx,dw2_dx};
        int ts=0,te=maxx-minx,ok_s=1;
        for(int k=0;k<3;k++){
            float d=d_a[k],w=w_a[k];
            if(d>1e-7f){float v=(-1e-4f-w)/d;int ti=(int)v;if((float)ti<v)ti++;if(ti>ts)ts=ti;}
            else if(d<-1e-7f){float v=(-1e-4f-w)/d;int ti=(int)v;if((float)ti>v)ti--;if(ti+1<te)te=ti+1;}
            else if(w<-1e-4f){ok_s=0;break;}
        }
        if(!ok_s||ts>=te)continue;
        int xs=minx+ts,xe=minx+te;

        B *row=vram+surf_off+y*pitch;
        float *zrow=zbuf+y*1280;
        for(int x=xs;x<xe;x+=step){
            float dx=(float)(x-minx);
            float a0=w0_row+dx*dw0_dx,a1=w1_row+dx*dw1_dx,a2=1.f-a0-a1;
            // Depth is already divided by W. Only varying attributes need correction.
            float pz=a0*v0->z+a1*v1->z+a2*v2->z;
            if(depth_en&&is3d&&!rsx_compare(depth_func,pz,zrow[x]))continue;
            if(is3d){
                a0*=iw0;a1*=iw1;a2*=iw2;
                float sum=a0+a1+a2;
                if(!(sum>0.f))continue;
                float scale=1.f/sum;
                a0*=scale;a1*=scale;a2*=scale;
            }
            B tc[4]={255,255,255,255};
            if(tp)rsx_sample(tp,tfmt,tw,th,tpitch,
                a0*v0->u+a1*v1->u+a2*v2->u,a0*v0->v+a1*v1->v+a2*v2->v,tc);
            if(!white)for(int k=0;k<((blend_en||alpha_en)?4:3);k++){
                float f=a0*v0->c[k]+a1*v1->c[k]+a2*v2->c[k];
                U c=f<=0?0:f>=255?255:(U)(f+.5f);
                int channel=(k+1)&3;
                tc[channel]=(B)((tc[channel]*(c+1))>>8);
            }
            U a=tc[0];
            if(alpha_en&&!rsx_compare(alpha_func,a,alpha_ref))continue;
            if(blend_en&&is3d&&blend_s<=0x307&&blend_d<=0x307&&
               (blend_s<=1||blend_s>=0x300)&&(blend_d<=1||blend_d>=0x300)){
                B *dest=row+x*4;
                for(int k=1;k<=3;k++){
                    U factors[10]={0,255,tc[k],255-tc[k],a,255-a,dest[0],255-dest[0],dest[k],255-dest[k]};
                    U src_factor=factors[blend_s<2?blend_s:blend_s-0x300+2];
                    U dst_factor=factors[blend_d<2?blend_d:blend_d-0x300+2];
                    U value=((tc[k]*src_factor+dest[k]*dst_factor+127)*257u)>>16;
                    dest[k]=value>255?255:(B)value;
                }
                if(depth_en&&depth_write)zrow[x]=pz;
                dest[0]=255;rsx_px++;
                continue;
            }
            if(blend_en){
                if(blend_s!=1&&!a)continue;
                if((blend_d==1||blend_d==0x0301)&&!(tc[1]|tc[2]|tc[3]))continue;
            }else if(tp&&!a&&!alpha_en)continue;
            if(depth_en&&is3d&&depth_write)zrow[x]=pz;
            rsx_px++;
            B *dst=row+x*4;
            if(!blend_en||(a==255&&blend_d!=1&&blend_s!=1&&blend_d!=0x0301)){
                tc[0]=255;__builtin_memcpy(dst,tc,4);
            }else if(blend_d==1){
                U a1=(blend_s==1)?256:(a+1);
                U r1=dst[1]+((tc[1]*a1)>>8),g1=dst[2]+((tc[2]*a1)>>8),b1=dst[3]+((tc[3]*a1)>>8);
                dst[0]=255;dst[1]=r1>255?255:(B)r1;dst[2]=g1>255?255:(B)g1;dst[3]=b1>255?255:(B)b1;
            }else if(blend_s==1&&blend_d==0x0301){
                U r1=tc[1]+((dst[1]*(256-tc[1]))>>8),g1=tc[2]+((dst[2]*(256-tc[2]))>>8),b1=tc[3]+((dst[3]*(256-tc[3]))>>8);
                dst[0]=255;dst[1]=r1>255?255:(B)r1;dst[2]=g1>255?255:(B)g1;dst[3]=b1>255?255:(B)b1;
            }else if(blend_s==1&&blend_d==0x0303){
                U ia1=(255-a)+1;
                U r1=tc[1]+((dst[1]*ia1)>>8),g1=tc[2]+((dst[2]*ia1)>>8),b1=tc[3]+((dst[3]*ia1)>>8);
                dst[0]=255;dst[1]=r1>255?255:(B)r1;dst[2]=g1>255?255:(B)g1;dst[3]=b1>255?255:(B)b1;
            }else{
                U a1=a+1,ia1=(255-a)+1;
                dst[0]=255;
                dst[1]=(B)((tc[1]*a1+dst[1]*ia1)>>8);
                dst[2]=(B)((tc[2]*a1+dst[2]*ia1)>>8);
                dst[3]=(B)((tc[3]*a1+dst[3]*ia1)>>8);
            }
            if(step==2){
                U px4=*(U*)dst;
                if(x+1<xe)((U*)dst)[1]=px4;
                if(y+1<maxy){
                    U *dst2=(U*)(dst+pitch);
                    dst2[0]=px4;
                    if(x+1<xe)dst2[1]=px4;
                }
            }
        }
    }
}
static void rsx_proj(RsxVert *v){
    float iw=1.f/v->w;
    v->x=vp_ox+v->x*iw*vp_sx;v->y=vp_oy+v->y*iw*vp_sy;v->z=v->z*iw;
}
static RsxVert rsx_lerp(const RsxVert *a,const RsxVert *b,float t){
    RsxVert r_v;
    r_v.x=a->x+(b->x-a->x)*t;r_v.y=a->y+(b->y-a->y)*t;
    r_v.z=a->z+(b->z-a->z)*t;r_v.w=a->w+(b->w-a->w)*t;
    r_v.u=a->u+(b->u-a->u)*t;r_v.v=a->v+(b->v-a->v)*t;
    for(int i=0;i<4;i++)r_v.c[i]=(B)(a->c[i]+(b->c[i]-a->c[i])*t+.5f);
    return r_v;
}
static void rsx_tri(const RsxVert *v0,const RsxVert *v1,const RsxVert *v2,
                    const B *tp,U tfmt,U tw,U th,U tpitch,int is3d){
    if(!is3d){rsx_tri_screen(v0,v1,v2,tp,tfmt,tw,th,tpitch,0);return;}
    rsx_3d_tris++;
    if(rsx_skip_draw){rsx_tris++;return;}
    const RsxVert *in[3]={v0,v1,v2};
    RsxVert poly[4];int n=0;
    const float near_w=0.05f;
    for(int i=0;i<3;i++){
        const RsxVert *cur=in[i],*nxt=in[(i+1)%3];
        int c_in=cur->w>=near_w,n_in=nxt->w>=near_w;
        if(c_in)poly[n++]=*cur;
        if(c_in!=n_in){
            float t=(near_w-cur->w)/(nxt->w-cur->w);
            poly[n++]=rsx_lerp(cur,nxt,t);
        }
    }
    if(n<3)return;
    for(int i=0;i<n;i++)rsx_proj(&poly[i]);
    rsx_tri_screen(&poly[0],&poly[1],&poly[2],tp,tfmt,tw,th,tpitch,1);
    if(n==4)rsx_tri_screen(&poly[0],&poly[2],&poly[3],tp,tfmt,tw,th,tpitch,1);
}
static U rsx_vidx(U pos,int indexed){
    if(!indexed)return pos;
    U is16=(idx_dma>>4)&1,sz=is16?2:4;
    B *p=0;
    if(idx_dma&1){L ea=io_to_ea(idx_off+pos*sz);p=ea?ppe_data(&image,ea,sz):0;}
    else if(idx_off+pos*sz<=VRAM_SIZE-sz)p=vram+idx_off+pos*sz;
    return p?(is16?half(p):get(p)):0;
}
#ifdef LIBRARY_APP
static uint8_t *rsx_io_ptr(uint32_t off,uint32_t bytes){
    L ea=io_to_ea(off);
    if(!ea&&ea_maps&&off>=ea_map[ea_maps-1].off)
        ea=ea_map[ea_maps-1].ea+(off-ea_map[ea_maps-1].off);
    return ea?ppe_data(&image,ea,bytes):0;
}
static uint8_t *rsx_vptr_wrap(uint32_t attr,uint32_t idx){return rsx_vptr(attr,idx);}
static uint32_t rsx_vidx_wrap(uint32_t pos,int indexed){return rsx_vidx(pos,indexed);}
#endif
static void rsx_draw_impl(U first,U count,int indexed){
    if(count<3||count>2047*256)return;
    int is3d=(vp_const[2][3]<-0.5f&&vfmt[0]!=0x1c32&&surf_off!=display[0]&&surf_off!=display[1]);
    if(rsx_skip_draw){rsx_tris++;if(is3d)rsx_3d_tris++;return;}
#ifdef LIBRARY_APP
    if(is3d){
        extern int __android_log_print(int,const char*,const char*,...);
        static U seen[32],num;
        U key=vfmt[0]^(vfmt[1]<<16)^vp_prog[vp_start][1]^prim_mode;
        U j=0;while(j<num&&seen[j]!=key)j++;
        if(j==num&&num<32){
            seen[num++]=key;
            __android_log_print(4,"CellDraw","prim %u n %u fmt %x %x %x %x %x %x vp %u depth %u %x %u blend %u %x %x",prim_mode,count,vfmt[0],vfmt[1],vfmt[2],vfmt[3],vfmt[7],vfmt[8],vp_start,depth_en,depth_func,depth_write,blend_en,blend_s,blend_d);
        }
    }
#endif
    if(indexed)rsx_idx_draws++;else rsx_draws++;
    U tw=tex_wh[0]>>16,th=tex_wh[0]&0xffff,tfmt=tex_fmt[0],tpitch=tex_pitch[0];
    U base_fmt=(tfmt>>8)&0x9f;
    if(tex_off[0]==0xdc8000&&(surf_off==display[0]||surf_off==display[1])&&!blend_en&&surf_off<=VRAM_SIZE-5120*720&&count==4&&tw==1280&&th==720&&base_fmt==0x85){
#ifdef LIBRARY_APP
        gpu_gles_blit(vram,VRAM_SIZE,surf_off,0xdc8000u,1280,720);
#else
        __builtin_memcpy(vram+surf_off,vram+0xdc8000,5120*720);
#endif
        return;
    }
    // The legacy screen-space path uses linear 2D atlases. Keep its addressing
    // separate until the texture upload and remap methods are fully modeled.
    if(!is3d && ((tfmt>>4)&15)==2)tfmt|=1u<<13;
    // Packed DXT assets use consecutive rows of compressed blocks.
    // Non-linear descriptors do not supply a linear row pitch.
    if(base_fmt>=0x86&&base_fmt<=0x88&&!(tfmt&(1u<<13))){
        tfmt|=1u<<13;tpitch=0;
    }
    U tbytes=rsx_texture_span(tfmt,tw,th,tpitch);
    const B *tp=tbytes?rsx_tex_base(0,tbytes):0;
#ifdef LIBRARY_APP
    U tw1=tex_wh[1]>>16,th1=tex_wh[1]&0xffff,tfmt1=tex_fmt[1],tpitch1=tex_pitch[1],bf1=(tfmt1>>8)&0x9f;
    if(!is3d&&((tfmt1>>4)&15)==2)tfmt1|=1u<<13;
    if(bf1>=0x86&&bf1<=0x88&&!(tfmt1&(1u<<13))){tfmt1|=1u<<13;tpitch1=0;}
    U t1bytes=rsx_texture_span(tfmt1,tw1,th1,tpitch1);
    const B *tp1=t1bytes?rsx_tex_base(1,t1bytes):0;
    const B *fpp=0;U fp_bytes=0,fp_loc=fp_addr&3u,foff=fp_addr&~3u;
    if(fp_loc==1&&foff<VRAM_SIZE){fp_bytes=VRAM_SIZE-foff;if(fp_bytes>1024)fp_bytes=1024;fpp=vram+foff;}
    else if(fp_loc==2){fp_bytes=512;fpp=rsx_io_ptr(foff,fp_bytes);}
    rsx_tris+=count/3;
    if(is3d)rsx_3d_tris+=count/3;
    GpuGlesDraw gd={
        surf_off,surf_pitch,surf_w,surf_h,
        prim_mode,first,count,indexed,is3d,
        idx_off,idx_dma,
        tex_off[0],tfmt,tex_wh[0],tpitch,tp,tbytes,
        voff,vfmt,&vp_prog[0][0],vp_start,vp_gen,&vp_const[0][0],&vp_dirty_lo,&vp_dirty_hi,
        display[0],display[1],
        alpha_en,alpha_func,alpha_ref,
        blend_en,blend_s,blend_d,
        depth_en,depth_func,depth_write,
        vram,VRAM_SIZE,rsx_io_ptr,rsx_vptr_wrap,rsx_vidx_wrap,
        fpp,fp_addr,fp_bytes,
        blend_sa,blend_da,blend_eq,color_mask,
        tex_off[1],tfmt1,tex_wh[1],tpitch1,tp1,t1bytes
    };
    gpu_gles_draw(&gd);
    return;
#endif
    dxt_begin();
    if(!++draw_epoch){
        __builtin_memset(post_transform,0,sizeof(post_transform));draw_epoch=1;
    }
#if defined(LIBRARY_APP) && defined(USE_VK_BATCH)
    projected_count=0;
    // Clipping can produce at most two triangles per strip vertex.
    gathering=is3d&&count<=4096&&(prim_mode==5||prim_mode==6)&&tp&&
        tbytes<=4194304&&base_fmt>=0x85&&base_fmt<=0x88&&
        surf_w==1280&&surf_h==720&&surf_pitch==5120&&
        !blend_en&&depth_en&&depth_write&&(depth_func==0x201||depth_func==0x203)&&
        (!alpha_en||alpha_func==0x204||alpha_func==0x206)&&
        ((L)tp+tbytes<=(L)(vram+surf_off)||(L)tp>=(L)(vram+surf_off)+5120*720);
#endif
    RsxVert v0,v1,v2;
    if(prim_mode==5){
        for(U i=0;i+2<count;i+=3){
            U i0=rsx_vidx(first+i,indexed),i1=rsx_vidx(first+i+1,indexed),i2=rsx_vidx(first+i+2,indexed);
            if(rsx_read_vert(i0,&v0,is3d)&&rsx_read_vert(i1,&v1,is3d)&&rsx_read_vert(i2,&v2,is3d))
                rsx_tri(&v0,&v1,&v2,tp,tfmt,tw,th,tpitch,is3d);
        }
    }else if(prim_mode==6){
        for(U i=0;i+2<count;i++){
            U ia=rsx_vidx((i&1)?first+i+1:first+i,indexed),ib=rsx_vidx((i&1)?first+i:first+i+1,indexed),ic=rsx_vidx(first+i+2,indexed);
            if(rsx_read_vert(ia,&v0,is3d)&&rsx_read_vert(ib,&v1,is3d)&&rsx_read_vert(ic,&v2,is3d))
                rsx_tri(&v0,&v1,&v2,tp,tfmt,tw,th,tpitch,is3d);
        }
    }else if(prim_mode==7){
        if(!rsx_read_vert(rsx_vidx(first,indexed),&v0,is3d))return;
        for(U i=1;i+1<count;i++){
            if(rsx_read_vert(rsx_vidx(first+i,indexed),&v1,is3d)&&rsx_read_vert(rsx_vidx(first+i+1,indexed),&v2,is3d))
                rsx_tri(&v0,&v1,&v2,tp,tfmt,tw,th,tpitch,is3d);
        }
    }else if(prim_mode==8){
        for(U i=0;i+3<count;i+=4){
            RsxVert v3;
            if(rsx_read_vert(rsx_vidx(first+i,indexed),&v0,is3d)&&rsx_read_vert(rsx_vidx(first+i+1,indexed),&v1,is3d)&&
               rsx_read_vert(rsx_vidx(first+i+2,indexed),&v2,is3d)&&rsx_read_vert(rsx_vidx(first+i+3,indexed),&v3,is3d)){
                rsx_tri(&v0,&v1,&v2,tp,tfmt,tw,th,tpitch,is3d);
                rsx_tri(&v0,&v2,&v3,tp,tfmt,tw,th,tpitch,is3d);
            }
        }
    }
#if defined(LIBRARY_APP) && defined(USE_VK_BATCH)
    if(gathering){
        gathering=0;
        if(!submit_batch(tp,tfmt,tw,th,tpitch,tbytes)){
            rsx_tris-=projected_count;
            for(U i=0;i<projected_count;i++)
                rsx_tri_screen(projected[i],projected[i]+1,projected[i]+2,tp,tfmt,tw,th,tpitch,1);
        }
    }
    if(is3d&&cache_hits+cache_misses>=1000000){
        extern int __android_log_print(int,const char*,const char*,...);
        __android_log_print(4,"CellDraw","Vertex cache %u hits %u misses, surface %ux%u pitch %u texture %x",cache_hits,cache_misses,surf_w,surf_h,surf_pitch,tfmt);
        cache_hits=cache_misses=0;
    }
#endif
    (void)indexed;
}

static void rsx_draw(U first,U count,int indexed){
#ifdef LIBRARY_APP
    extern int clock_gettime(int,L*);
    extern int __android_log_print(int,const char*,const char*,...);
    static L elapsed;
    static U draws;
    L start[2],end[2];
    clock_gettime(1,start);
#endif
    rsx_draw_impl(first,count,indexed);
#ifdef LIBRARY_APP
    clock_gettime(1,end);
    elapsed+=(end[0]-start[0])*1000000000L+end[1]-start[1];
    if(++draws==10000){
        __android_log_print(4,"CellDraw","10000 draws: %ld ms",elapsed/1000000L);
        draws=0;elapsed=0;
    }
#endif
}
