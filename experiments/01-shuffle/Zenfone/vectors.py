# Lane zero corresponds to architectural byte zero. No host word reinterpretation.
import random
r=random.Random(7530)
def ref(t,k):
    if k < 128: return t[k%32]
    if k < 192: return 0
    if k < 224: return 255
    return 128
with open('vectors.bin','wb') as f:
    for i in range(4096):
        table=r.randbytes(32)
        mask=bytes((i+j*17)%256 for j in range(16))
        simple=bytes(k%32 for k in mask)
        f.write(table+mask+bytes(ref(table,k) for k in mask)+simple+bytes(ref(table,k) for k in simple))
