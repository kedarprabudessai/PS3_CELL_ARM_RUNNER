"""Check RSX layout bit, row padding and block addressing."""
from pathlib import Path
import subprocess
import tempfile

src=(Path(__file__).resolve().parents[2]/'rsx_draw.h').read_text()
code = '#include <stdint.h>\n#include <assert.h>\ntypedef unsigned U; typedef unsigned char B; typedef unsigned long L;\n'
code += src[src.index('static const B *dxt_cache_blk'):src.index('static B *rsx_tex_base')]
code += src[src.index('static U rsx_texture_span'):src.index('static B *rsx_vptr')]
code += """
int main(void){
    B data[128]={0},out[4];
    data[24]=42;data[8]=75;
    rsx_sample(data,0xa500,4,4,24,0,.25f,out);
    assert(out[0]==42 && rsx_texture_span(0xa500,4,4,24)==88);
    rsx_sample(data,0x8520,4,4,24,0,.25f,out);
    assert(out[0]==75 && rsx_texture_span(0x8520,4,4,24)==64);
    assert(!rsx_texture_span(0xa500,4,4,12));
    assert(rsx_texture_span(0xa600,8,8,32)==48);
    dxt_begin();
    data[32]=0;data[33]=248;
    rsx_sample(data,0xa600,8,8,32,0,.5f,out);
    assert(out[1]==255 && !out[2] && !out[3]);
    rsx_sample(data,0xa600,8,8,32,.5f,.5f,out);
    rsx_sample(data,0xa600,8,8,32,0,.5f,out);
    assert(out[1]==255 && !out[2] && !out[3]);
    data[32]=31;data[33]=0;
    dxt_begin();
    rsx_sample(data,0xa600,8,8,32,0,.5f,out);
    assert(!out[1] && !out[2] && out[3]==255);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe=Path(tmp)/'texture'
    subprocess.run(['cc','-O2','-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('Passed padded linear, Morton, invalid pitch and DXT1 addressing')
