"""Compare every binary16 pattern with Python's IEEE 754 decoder."""
from pathlib import Path
import math, struct, subprocess, tempfile

src = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "half"
    program = """
#include <stdio.h>
typedef unsigned U;
#include "rsx_half.h"
int main(void){
    for(U h=0;h<65536;h++){
        float value=rsx_f16(h);
        if(fwrite(&value,sizeof value,1,stdout)!=1)return 1;
    }
}
"""
    subprocess.run(["cc", "-O2", "-I", src, "-x", "c", "-", "-o", exe],
                   text=True, input=program, check=True)
    data = subprocess.check_output([exe])
    assert len(data) == 65536 * 4
    for h, (value,) in enumerate(struct.iter_unpack("=f", data)):
        expected, = struct.unpack("=e", struct.pack("=H", h))
        if math.isnan(expected):
            assert math.isnan(value), hex(h)
        else:
            assert struct.pack("=f", value) == struct.pack("=f", expected), hex(h)
print("Passed all 65,536 binary16 encodings")
