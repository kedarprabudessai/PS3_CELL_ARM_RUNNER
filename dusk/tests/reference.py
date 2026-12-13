"""Independent equations for the assembled fixtures, with deterministic inputs."""
import random
import struct

def cases():
    rng = random.Random(636)
    edge = [0, 1, 0x7fffffff, 0x80000000, 0xffffffff, 0x01234567, 0x89abcdef, 0x100]
    for i in range(256):
        words = [rng.getrandbits(32) for _ in range(8)]
        if i < 64:
            words[0], words[4] = edge[i//8], edge[i%8]
        if i%2 == 0:
            words[1] &= ~255
        else:
            words[1] |= 1
        yield struct.pack('>8I', *words)

def scalar(buf):
    x,y = struct.unpack_from('>QQ',buf)
    mask = 2**64-1
    vals = [x & y,x | y,x ^ y,~(x | y) & mask,(y-x) & mask,
            x ^ 0x8001,y ^ 0xbeef0000,x | 0x40210000]
    tail = buf[7:8]+b'\xa5'+buf[6:8]+buf[4:8]+struct.pack('>q',1 if buf[7] else -1)
    return buf[:16]+struct.pack('>8Q',*vals)+tail

def vector(buf):
    x,y = struct.unpack('>4i',buf[:16]),struct.unpack('>4i',buf[16:])
    ops = [lambda a,b: ~(a & b), lambda a,b: ~(a | b), lambda a,b: ~(a ^ b),
           lambda a,b: a | ~b, lambda a,b: -int(a>b), lambda a,b: -512-a]
    words = [op(a,b) for op in ops for a,b in zip(x,y)]
    if x[0] > y[0]:
        words.extend(((a & 0xffffffff)>>1) | ((a&1)<<31) for a in x)
    else:
        words.extend(y)
    return struct.pack('>28I',*(v & 0xffffffff for v in words))

if __name__=='__main__':
    from pathlib import Path
    Path('build/input.bin').write_bytes(b''.join(cases()))
