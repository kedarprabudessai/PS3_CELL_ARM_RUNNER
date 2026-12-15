"""Exercise the live vertex cache and tile submission without an Android device."""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[2]
src=(root/'rsx_draw.h').read_text()
code="""
#include <assert.h>
typedef unsigned U;
typedef unsigned char B;
typedef struct { float x,y,z,w,u,v; B c[4]; } RsxVert;
static U surf_off,depth_func=0x203,alpha_en,alpha_ref,alpha_func;
static float zbuf[1];
static B vram[1];
static int rsx_read_vertex(U idx,RsxVert *v,int d){
    v->x=idx;return idx!=3;
}
"""
code+=src[src.index('static U draw_epoch'):src.index('#ifdef LIBRARY_APP',src.index('static U draw_epoch'))]
code+="""
#include "rsx_batch.h"
static U submitted;
int gpu_draw(void *dst,float *z,const void *tp,const U *cfg,const void *v,U n,const U *off,const U *refs){
    assert(cfg[2]==4 && cfg[3]==0x85 && cfg[4]==1 && cfg[5]==1 && n==2);
    for(U i=0;i<3600;i++){
        assert(off[i+1]==off[i]+2);
        assert(refs[off[i]]==0 && refs[off[i]+1]==1);
    }
    submitted++;
    return 1;
}
int main(void){
    RsxVert v={0};
    draw_epoch=1;
    assert(rsx_read_vert(7,&v,1) && rsx_read_vert(7,&v,1) && cache_hits==1);
    assert(rsx_read_vert(4103,&v,1) && v.x==4103);
    assert(rsx_read_vert(7,&v,1) && v.x==7 && cache_misses==3);
    draw_epoch++;
    assert(rsx_read_vert(7,&v,1) && cache_misses==4);
    assert(!rsx_read_vert(3,&v,1) && !rsx_read_vert(3,&v,1));
    projected_count=2;
    for(U i=0;i<2;i++){bounds[i].right=79;bounds[i].bottom=44;}
    assert(submit_batch(vram,0xa500,4,4,16,64) && submitted==1);
    projected_count=257;
    assert(!submit_batch(vram,0xa500,4,4,16,64) && submitted==1);
}
"""
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/'batch'
    subprocess.run(['cc','-I',root,'-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('Passed vertex cache, epoch, collision, tile order and overflow tests')
