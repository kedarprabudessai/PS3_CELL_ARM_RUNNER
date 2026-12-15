"""Validate guest audio layout without sending test tones to the device."""
from pathlib import Path
import subprocess
import tempfile

code = """
#include <assert.h>
typedef unsigned U;
typedef unsigned char B;
enum { PAGE=65536 };
static B mainmem[2*PAGE];
static U audio_buf=PAGE,audio_ch=2,audio_blk=8;
static U get(B *p){U u;__builtin_memcpy(&u,p,4);return __builtin_bswap32(u);}
#include "pcm.h"
int main(void){
    queue_audio(0);assert(!pcm_used);
    B *p=mainmem+PAGE+4096+2048;
    p[0]=0x3f;p[1]=0x80;p[4]=0xbf;p[5]=0x80;
    p[8]=0x7f;p[9]=0xc0;
    queue_audio(1);
    assert(pcm_used==512 && audio_nonzero==1);
    assert(pcm_fifo[0]==32767 && pcm_fifo[1]==-32767 && !pcm_fifo[2]);
    for(int i=0;i<20;i++)queue_audio(1);
    assert(pcm_used==8192);
    pcm_used=0;
    queue_audio(8);audio_ch=9;queue_audio(0);
    assert(pcm_used==0);
}
"""
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/'pcm'
    subprocess.run(['cc','-I',Path(__file__).resolve().parents[1],'-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('Passed stereo PCM, silence, NaN, queue and range checks')
