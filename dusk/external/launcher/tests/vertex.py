"""Exercise the actual NV40 source and execution functions with synthetic words."""
from pathlib import Path
import subprocess
import tempfile

source = (Path(__file__).resolve().parents[2] / 'rsx_draw.h').read_text()
code = """
#include <assert.h>
typedef unsigned U;
typedef unsigned char B;
static U vp_prog[512][4], vp_start;
static float vp_const[468][4];
static void rsx_vp_attr(U i,U v,float *out){
    out[0]=-2;out[1]=3;out[2]=4;out[3]=1;
}
"""
code += source[source.index('typedef struct { float x,y,z,w,u,v;'):source.index('#include "rsx_half.h"')]
code += source[source.index('static void rsx_vp_src'):source.index('static int rsx_read_vert')]
code += """
int main(void){
    RsxVert vt;
    // Vector MOV abs(input) to position. Swizzle xyzw.
    U *p=vp_prog[0];
    U src=(0x1b<<8)|2;
    p[0]=(1u<<30)|(1u<<21)|(63u<<15);
    p[1]=(1u<<22)|(src>>9);
    p[2]=(src&511)<<23;
    p[3]=(15<<13)|1;
    rsx_vp_exec(0,&vt);
    assert(vt.x==2 && vt.y==3 && vt.z==4 && vt.w==1);
    // Set CC1 to (-2,3,4,1). Only the negative lane may be negated.
    __builtin_memcpy(vp_prog[1],p,16);
    __builtin_memcpy(vp_prog[2],p,16);
    p[0]=(1u<<25)|(1u<<14)|(63u<<15);
    p[3]=(15u<<13)|(31u<<2);
    vp_prog[1][0]&=~(1u<<21);
    vp_prog[1][3]&=~1u;
    vp_prog[2][0]=(1u<<30)|(1u<<25)|(63u<<15)|(1u<<13)|(1u<<10)|(0x1bu<<2);
    vp_prog[2][1]|=1u<<7;
    rsx_vp_exec(0,&vt);
    assert(vt.x==2 && vt.y==3 && vt.z==4 && vt.w==1);
    p[0]=(1u<<30)|(1u<<21)|(63u<<15);
    p[3]=(15<<13)|1;
    // Scalar RCP input.x to temporary 3, then vector MOV temp to position.
    __builtin_memcpy(vp_prog[1],p,16);
    src=(0x1b<<8)|(3<<2)|1;
    vp_prog[1][0]&=~(1u<<21);
    vp_prog[1][1]=(1u<<22)|(src>>9);
    vp_prog[1][2]=(src&511)<<23;
    p[0]=0;p[1]=2u<<27;p[2]=0;
    p[3]=(2u<<21)|(15u<<17)|(3u<<7)|(31u<<2);
    rsx_vp_exec(0,&vt);
    assert(vt.x==-.5f && vt.y==-.5f && vt.z==-.5f && vt.w==-.5f);
}
"""
with tempfile.TemporaryDirectory() as d:
    exe = Path(d) / 'vertex'
    subprocess.run(['cc','-x','c','-','-O2','-lm','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print("Passed vector and scalar NV40 routing tests")
