"""Exercise byte bone indices, address load and indexed constant reads together."""
from pathlib import Path
import subprocess
import tempfile

src = (Path(__file__).resolve().parents[2] / 'rsx_draw.h').read_text()
code = """
#include <assert.h>
#include <stdint.h>
typedef unsigned U;
typedef unsigned char B;
static U vp_prog[512][4],vp_start,vfmt[16];
static float vp_const[468][4];
static B record[8]={3,6,9,12,255,255,255,255};
static B *rsx_vptr(U attr,U idx){return attr==7?record:0;}
static U half(B *p){return (p[0]<<8)|p[1];}
static float rsx_f32(B *p){assert(0);}
static float rsx_f16(U x){assert(0);}
"""
code += src[src.index('typedef struct { float x,y,z,w,u,v;'):src.index('#include "rsx_half.h"')]
code += src[src.index('static void rsx_vp_attr'):src.index('static int rsx_read_vert')]
code += """
int main(void){
    vfmt[7]=0x2c47;
    float a[4];
    rsx_vp_attr(7,0,a);
    for(U i=0;i<4;i++)assert(a[i]==3*(i+1));
    // ARL address.xyzw, input[7].xyzw
    U src=(0x1b<<8)|2;
    vp_prog[0][1]=(13u<<22)|(7u<<8)|(src>>9);
    vp_prog[0][2]=(src&511)<<23;
    vp_prog[0][3]=15u<<13;
    // MOV position, constant[16 + address.component]
    src=(0x1b<<8)|3;
    U *p=vp_prog[1];
    p[1]=(1u<<22)|(16u<<12)|(src>>9);
    p[2]=(src&511)<<23;
    p[3]=(15u<<13)|3;
    for(U i=0;i<4;i++){
        p[0]=(1u<<30)|(63u<<15)|i;
        vp_const[16+3*(i+1)][0]=i+10;
        RsxVert v;
        rsx_vp_exec(0,&v);
        assert(v.x==i+10);
    }
    // ARL A1 using an all-x swizzle while A0 keeps all four indices.
    __builtin_memcpy(vp_prog[2],vp_prog[1],16);
    vp_prog[1][0]=1u<<15;
    vp_prog[1][1]=(13u<<22)|(7u<<8);
    vp_prog[1][2]=2u<<23;
    vp_prog[1][3]=15u<<13;
    RsxVert v;
    rsx_vp_exec(0,&v);
    assert(v.x==13);
    vp_prog[2][0]|=1u<<24;
    rsx_vp_exec(0,&v);
    assert(v.x==10);
}
"""
with tempfile.TemporaryDirectory() as temp:
    exe=Path(temp)/'skinning'
    subprocess.run(['cc','-x','c','-','-O2','-lm','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('Passed four byte indices and relative vertex constant addressing')
