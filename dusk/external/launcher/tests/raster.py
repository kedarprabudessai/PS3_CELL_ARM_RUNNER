"""Run production triangle interpolation on a tiny reference target."""
from pathlib import Path
import subprocess
import tempfile

src = (Path(__file__).resolve().parents[2] / 'rsx_draw.h').read_text()
code = """
#include <assert.h>
typedef unsigned U;
typedef unsigned char B;
#define VRAM_SIZE (5120*720)
static B vram[64];
static U surf_pitch=16,surf_off, surf_w=4,surf_h=4,rsx_tris,rsx_skip_draw,
         rsx_coarse_3d,depth_en=1,blend_en,blend_s,blend_d,rsx_px;
static float zbuf[1280*4],first_u,first_v;
static void rsx_sample(const B *p,U f,U w,U h,U pitch,float u,float v,B *c){
    if(!rsx_px){first_u=u;first_v=v;}
}
"""
code += (Path(__file__).resolve().parents[2] / 'rsx_state.h').read_text()
code += src[src.index('typedef struct { float x,y,z,w,u,v;'):src.index('} RsxVert;')+10]
code += src[src.index('static void rsx_tri_screen'):src.index('static void rsx_proj')]
code += src[src.index('static RsxVert rsx_lerp'):src.index('static void rsx_tri(')]
code += """
int main(void){
    RsxVert a={0,0,0,1,0,0,{255,0,0,255}}, b={2,0,1,2,1,0,{0,255,0,255}},
            c={0,2,1,4,0,1,{0,0,255,255}};
    zbuf[0]=1;
    rsx_tri_screen(&a,&b,&c,vram,0,1,1,4,1);
    // Screen weights 1/2,1/4,1/4 become 8/11,2/11,1/11.
    assert(first_u>.18181f && first_u<.18183f && first_v>.09090f && first_v<.09092f);
    assert(zbuf[0]==.5f && vram[1]==185 && vram[2]==46 && vram[3]==23);
    RsxVert mid=rsx_lerp(&a,&b,.5f);
    assert(mid.c[0]==128 && mid.c[1]==128);
    rsx_px=0;
    rsx_tri_screen(&a,&b,&c,vram,0,1,1,4,0);
    assert(first_u==.25f && first_v==.25f);
    blend_en=1;blend_s=0x307;blend_d=0;depth_en=0;
    vram[1]=255;vram[2]=0;vram[3]=0;
    rsx_tri_screen(&a,&b,&c,vram,0,1,1,4,1);
    assert(vram[1]==0 && vram[2]==46 && vram[3]==23);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'test'
    subprocess.run(['cc','-O2','-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('Passed perspective UV, color, depth, clipping and affine 2D checks')
