// One tile list per 16x16 region, in guest primitive order.
_Static_assert(sizeof(RsxVert)==28,"Vulkan vertex ABI");
static RsxVert projected[8192][3];
static U gathering,projected_count,offsets[3601],cursor[3600],references[262144];
static struct {int left,right,top,bottom;} bounds[8192];
extern int gpu_draw(void*,float*,const void*,const U*,const void*,U,const U*,const U*);

static int submit_batch(const B *tp,U fmt,U w,U h,U pitch,U span){
    U base=(fmt>>8)&0x9f,linear=(fmt>>13)&1;
    if(!projected_count)return 1;
    if(!pitch)pitch=base==0x85?w*4:((w+3)/4)*(base==0x86?8:16);
    if(pitch&3)return 0;
    U cfg[]={w,h,pitch/4,base,linear,depth_func==0x203,
             alpha_en?1+alpha_ref+(alpha_func==0x204):0,span};
    __builtin_memset(offsets,0,sizeof(offsets));
    for(U i=0;i<projected_count;i++){
        for(int y=bounds[i].top;y<=bounds[i].bottom;y++)
            for(int x=bounds[i].left;x<=bounds[i].right;x++)offsets[y*80+x+1]++;
    }
    for(U t=0;t<3600;t++){
        cursor[t]=offsets[t];
        if(offsets[t+1]>256)return 0;
        offsets[t+1]+=offsets[t];
    }
    // Small draws cost more to upload than to shade locally.
    static U accepted;
    if(offsets[3600]>262144||offsets[3600]<(accepted?12000:500))return 0;
    for(U i=0;i<projected_count;i++){
        for(int y=bounds[i].top;y<=bounds[i].bottom;y++)
            for(int x=bounds[i].left;x<=bounds[i].right;x++)references[cursor[y*80+x]++]=i;
    }
    accepted=1;
    return gpu_draw(vram+surf_off,zbuf,tp,cfg,projected,projected_count,offsets,references);
}
