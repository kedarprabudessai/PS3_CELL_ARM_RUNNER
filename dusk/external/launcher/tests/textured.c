// Exercise the production shader and ABI on Android with an independent oracle.
#include "../scanout.c"
static uint32_t frame[pixels],starts[3601],indices[3600];
static float z[pixels];
typedef struct {float x,y,z,w,u,v;uint32_t color;} V;
static int verify(void){
    if(!prepare())return 1;
    state=1;
    V tri[]={{0,0,.25,1,0,0,~0u},{512,0,.25,2,1,0,~0u},{0,512,.25,4,0,1,~0u}};
    for(int i=0;i<=3600;i++)starts[i]=i;
    for(unsigned fmt=0x85;fmt<=0x88;fmt++){
        uint32_t tex[]={0x0000f800,0,0x0000f800,0};
        uint32_t cfg[]={4,4,4,fmt,1,1,0,16};
        if(fmt==0x85){
            cfg[0]=2;cfg[1]=2;cfg[2]=2;
            tex[0]=0x112233ff;tex[1]=0x223344ff;tex[2]=0x334455ff;tex[3]=0x445566ff;
        }else if(fmt>=0x87){
            tex[0]=fmt==0x87?0xffffffff:255;tex[1]=fmt==0x87?0xffffffff:0;
        }
        gpu_invalidate();
        for(unsigned i=0;i<pixels;i++){frame[i]=0;z[i]=i%7?.75f:.125f;}
        if(!gpu_draw(frame,z,tex,cfg,tri,1,starts,indices))return 2;
        unsigned errors=0;
        for(unsigned y=0;y<720;y++)for(unsigned x=0;x<1280;x++){
            unsigned i=y*1280+x;
            unsigned hit=x+y<512&&i%7;
            unsigned color=0xffff;
            if(fmt==0x85&&hit){
                unsigned u=2*(2*x+1),v=2*y+1,t=4*(1022-2*x-2*y)+u+v;
                color=tex[(2*u>=t)+2*(2*v>=t)];
            }
            errors+=frame[i]!=(hit?color:0)||z[i]!=(hit?.25f:i%7?.75f:.125f);
        }
        LOG("Textured %x mismatches %u / 921600",fmt,errors);
        if(errors)return 3;
    }
    // Alpha cutout, with 3-bit DXT5 indices spanning the word boundary.
    // Constant UV selects texel 5, whose index begins at bit 31.
    uint32_t block[]={0x800000ffu,2u,0x0000f800,0};
    uint32_t cfg[]={4,4,4,0x88,1,1,111,16};
    for(int j=0;j<3;j++){tri[j].u=.375f;tri[j].v=.375f;}
    gpu_invalidate();
    for(unsigned i=0;i<pixels;i++){frame[i]=0;z[i]=1;}
    // Selector 5 interpolates 3/7 of 255 = 109.
    if(!gpu_draw(frame,z,block,cfg,tri,1,starts,indices)||frame[0]!=0||z[0]!=1)return 4;
    cfg[6]=110;
    if(!gpu_draw(frame,z,block,cfg,tri,1,starts,indices)||frame[0]!=0xffff||z[0]!=.25f)return 5;
    LOG("DXT5 split selector and alpha threshold passed");
    return 0;
}
void _start(void){
    register long status __asm__("x0")=verify();
    register long call __asm__("x8")=94;
    __asm__ volatile("svc 0"::"r"(status),"r"(call):"memory");
}
