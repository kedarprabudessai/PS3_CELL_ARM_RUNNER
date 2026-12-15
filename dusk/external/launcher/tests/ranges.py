"""Check draw packet boundaries and NV40 state independently of the Android UI."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
code = """
#include <assert.h>
typedef unsigned U;
typedef unsigned char B;
static U depth_en,blend_en,blend_s,blend_d;
#include "rsx_state.h"
static U get(B *p){return (U)p[0]<<24|p[1]<<16|p[2]<<8|p[3];}
static U calls,first[3],count[3];
static void rsx_draw(U start,U size,int indexed){
    assert(indexed && calls<3);
    first[calls]=start;count[calls++]=size;
}
#include "rsx_ranges.h"
int main(void){
    B data[]={255,0,0,0, 255,0,1,0, 0,0,2,0, 2,0,4,0};
    rsx_ranges(data,4,1);
    assert(calls==2 && first[0]==0 && count[0]==513 && first[1]==1024 && count[1]==3);
    rsx_state(0x304,1);rsx_state(0x30c,127);
    assert(alpha_en && alpha_ref==127 && !depth_en && !blend_en);
    rsx_state(0x310,1);rsx_state(0x314,0x1000302);rsx_state(0x318,0x303);
    rsx_state(0x344,0);rsx_state(0x348,0);
    assert(blend_en && blend_s==0x302 && blend_d==0x303);
    rsx_state(0xa6c,0x203);rsx_state(0xa70,0);rsx_state(0xa74,1);
    assert(depth_en && !depth_write && rsx_compare(depth_func,.5f,.5f));
    for(U i=0;i<8;i++){
        assert(rsx_compare(0x200+i,1,2)==!!(i&1));
        assert(rsx_compare(0x200+i,2,2)==!!(i&2));
        assert(rsx_compare(0x200+i,3,2)==!!(i&4));
    }
}
"""
with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / 'ranges'
    subprocess.run(['cc','-I',root,'-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('Passed 513-index packet, disjoint spans, state and comparison checks')
