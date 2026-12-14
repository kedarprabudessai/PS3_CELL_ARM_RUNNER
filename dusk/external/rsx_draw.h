// Software RSX 2D/3D textured triangle rasterizer for CELL-ARM-Lab.
static U surf_fmt,blend_en,blend_s,blend_d,depth_en,idx_off,idx_dma,rsx_draws,rsx_tris,rsx_px,rsx_skip_draw,rsx_idx_draws;
static U surf_w=1280,surf_h=720;
static float vp_ox=640.f,vp_oy=360.f,vp_sx=640.f,vp_sy=-360.f;
static float zbuf[1280*720];
static U vp_load,vp_cload,vp_log_done;
static float vp_const[468][4];
static U vp_prog[512][4];
static U voff[16],vfmt[16];
static U rsx_morton(U x,U y,U w,U h){
    U res=0,bit=1,xb=0,yb=0;
    while((1u<<xb)<w||(1u<<yb)<h){
        if((1u<<xb)<w){if(x&1)res|=bit;x>>=1;bit<<=1;xb++;}
        if((1u<<yb)<h){if(y&1)res|=bit;y>>=1;bit<<=1;yb++;}
    }
    return res;
}
static void rsx_dxt_rgb(const B *blk,U lx,U ly,B *out){
    U c0=blk[0]|((U)blk[1]<<8),c1=blk[2]|((U)blk[3]<<8);
    U r0=((c0>>11)&31)*255/31,g0=((c0>>5)&63)*255/63,b0=(c0&31)*255/31;
    U r1=((c1>>11)&31)*255/31,g1=((c1>>5)&63)*255/63,b1=(c1&31)*255/31;
    U code=blk[4]|((U)blk[5]<<8)|((U)blk[6]<<16)|((U)blk[7]<<24);
    U idx=(code>>(2*(ly*4+lx)))&3;
    if(idx==0){out[1]=r0;out[2]=g0;out[3]=b0;}
    else if(idx==1){out[1]=r1;out[2]=g1;out[3]=b1;}
    else if(c0>c1){
        out[1]=idx==2?(2*r0+r1)/3:(r0+2*r1)/3;
        out[2]=idx==2?(2*g0+g1)/3:(g0+2*g1)/3;
        out[3]=idx==2?(2*b0+b1)/3:(b0+2*b1)/3;
    }else if(idx==2){
        out[1]=(r0+r1)>>1;out[2]=(g0+g1)>>1;out[3]=(b0+b1)>>1;
    }else{out[0]=0;out[1]=0;out[2]=0;out[3]=0;}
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
static void rsx_sample(const B *tp,U fmt,U w,U h,U pitch,float u,float v,B *argb){
    argb[0]=255;argb[1]=255;argb[2]=255;argb[3]=255;
    if(!tp||!w||!h)return;
    u-=__builtin_floorf(u);v-=__builtin_floorf(v);
    U px=(U)(u*(float)w);if(px>=w)px=w-1;
    U py=(U)(v*(float)h);if(py>=h)py=h-1;
    U base_fmt=(fmt>>8)&0x9f,lin=(fmt>>5)&1;
    if(base_fmt==0x85){
        U off=lin?(py*(pitch?pitch:w*4)+px*4):(rsx_morton(px,py,w,h)*4);
        const B *p=tp+off;
        argb[0]=p[0];argb[1]=p[1];argb[2]=p[2];argb[3]=p[3];
    }else if(base_fmt==0x81){
        U off=lin?(py*(pitch?pitch:w)+px):rsx_morton(px,py,w,h);
        argb[0]=tp[off];
    }else if(base_fmt==0x86||base_fmt==0x87||base_fmt==0x88){
        U bsz=base_fmt==0x86?8:16,bw=(w+3)>>2,bh=(h+3)>>2;
        U bx=px>>2,by=py>>2,lx=px&3,ly=py&3;
        U boff=lin?(by*(pitch?pitch:bw*bsz)+bx*bsz):(rsx_morton(bx,by,bw,bh)*bsz);
        const B *blk=tp+boff;
        if(base_fmt==0x86){
            rsx_dxt_rgb(blk,lx,ly,argb);
        }else if(base_fmt==0x87){
            U a=blk[(ly*2)+(lx>>1)];
            argb[0]=((lx&1)?(a>>4):(a&15))*17;
            rsx_dxt_rgb(blk+8,lx,ly,argb);
        }else{
            U a0=blk[0],a1=blk[1],bi=ly*4+lx;
            uint64_t ab=0;for(int k=0;k<6;k++)ab|=((uint64_t)blk[2+k])<<(8*k);
            U idx=(U)((ab>>(3*bi))&7);
            if(idx==0)argb[0]=a0;
            else if(idx==1)argb[0]=a1;
            else if(a0>a1)argb[0]=((8-idx)*a0+(idx-1)*a1)/7;
            else if(idx==6)argb[0]=0;
            else if(idx==7)argb[0]=255;
            else argb[0]=((6-idx)*a0+(idx-1)*a1)/5;
            rsx_dxt_rgb(blk+8,lx,ly,argb);
        }
    }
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
static float rsx_f16(U h){
    U s=(h>>15)&1,e=(h>>10)&31,m=h&1023;
    if(!e)return 0.f;
    U f=(s<<31)|((e+112)<<23)|(m<<13);
    float res;__builtin_memcpy(&res,&f,4);return res;
}
static int rsx_read_vert(U idx,RsxVert *vt,int is3d){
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
        else if(tf==5||tf==7){vt->u=(int16_t)half(tp)/4096.f;vt->v=(int16_t)half(tp+2)/4096.f;}
        else{vt->u=0.f;vt->v=0.f;}
    }else{vt->u=0.f;vt->v=0.f;}
    return 1;
}
static void rsx_tri_screen(const RsxVert *v0,const RsxVert *v1,const RsxVert *v2,
                           const B *tp,U tfmt,U tw,U th,U tpitch,int is3d){
    if(surf_off>VRAM_SIZE-5120*720)return;
    rsx_tris++;
    if(rsx_skip_draw)return;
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
    U pitch=surf_pitch?surf_pitch:5120;
    for(int y=miny;y<maxy;y++){
        float py=(float)y+0.5f;
        B *row=vram+surf_off+y*pitch;
        float *zrow=zbuf+y*1280;
        for(int x=minx;x<maxx;x++){
            float px=(float)x+0.5f;
            float w0=((x1-px)*(y2-py)-(y1-py)*(x2-px))*inv;
            float w1=((x2-px)*(y0-py)-(y2-py)*(x0-px))*inv;
            float w2=1.0f-w0-w1;
            if(w0<-1e-4f||w1<-1e-4f||w2<-1e-4f)continue;
            if(depth_en&&is3d){
                float pz=w0*v0->z+w1*v1->z+w2*v2->z;
                if(pz>=zrow[x])continue;
                zrow[x]=pz;
            }
            B tc[4]={255,255,255,255};
            if(tp){
                float tu=w0*v0->u+w1*v1->u+w2*v2->u;
                float tv=w0*v0->v+w1*v1->v+w2*v2->v;
                rsx_sample(tp,tfmt,tw,th,tpitch,tu,tv,tc);
            }
            U a=tc[0];
            if(!a)continue;
            rsx_px++;
            B *dst=row+x*4;
            if(!blend_en||(a==255&&blend_d!=1)){
                dst[0]=255;dst[1]=tc[1];dst[2]=tc[2];dst[3]=tc[3];
            }else if(blend_d==1){
                U r1=dst[1]+(tc[1]*a)/255,g1=dst[2]+(tc[2]*a)/255,b1=dst[3]+(tc[3]*a)/255;
                dst[0]=255;dst[1]=r1>255?255:(B)r1;dst[2]=g1>255?255:(B)g1;dst[3]=b1>255?255:(B)b1;
            }else{
                U ia=255-a;
                dst[0]=255;
                dst[1]=(B)((tc[1]*a+dst[1]*ia)/255);
                dst[2]=(B)((tc[2]*a+dst[2]*ia)/255);
                dst[3]=(B)((tc[3]*a+dst[3]*ia)/255);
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
    for(int i=0;i<4;i++)r_v.c[i]=a->c[i];
    return r_v;
}
static void rsx_tri(const RsxVert *v0,const RsxVert *v1,const RsxVert *v2,
                    const B *tp,U tfmt,U tw,U th,U tpitch,int is3d){
    if(!is3d){rsx_tri_screen(v0,v1,v2,tp,tfmt,tw,th,tpitch,0);return;}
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
static void rsx_draw(U first,U count,int indexed){
    if(count<3||count>4096)return;
    if(indexed)rsx_idx_draws++;else rsx_draws++;
    U tw=tex_wh[0]>>16,th=tex_wh[0]&0xffff,tfmt=tex_fmt[0],tpitch=tex_pitch[0];
    U base_fmt=(tfmt>>8)&0x9f;
    U tbytes=0;
    if(tw&&th&&tw<=2048&&th<=2048){
        if(base_fmt==0x85)tbytes=th*(tpitch?tpitch:tw*4);
        else if(base_fmt==0x81)tbytes=th*(tpitch?tpitch:tw);
        else if(base_fmt==0x86)tbytes=((th+3)>>2)*(tpitch?tpitch:((tw+3)>>2)*8);
        else if(base_fmt==0x87||base_fmt==0x88)tbytes=((th+3)>>2)*(tpitch?tpitch:((tw+3)>>2)*16);
    }
    const B *tp=tbytes?rsx_tex_base(0,tbytes):0;
    int is3d=(vp_const[2][3]<-0.5f&&vfmt[0]!=0x1c32&&surf_off!=display[0]&&surf_off!=display[1]);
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
    (void)indexed;
}
