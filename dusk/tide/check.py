"""Verify the Android readback independently from the two guest engines."""
import hashlib, lzma, struct, sys, wave
from pathlib import Path

offline = '--offline' in sys.argv
source = lzma.open('zenfone.xz') if offline else open('build/run.bin','rb')
assets = Path('assets.bin' if offline else 'build/assets.bin').read_bytes()
hashes=[]
def check(ok, item):
    if not ok:
        raise SystemExit(f'Failed {item}')
def take(n):
    b=source.read(n)
    check(len(b)==n,'readback length')
    hashes.append(hashlib.sha256(b).hexdigest())
    return b

frames=set()
for mode in range(2):
    for phase in range(120):
        stream=take(181464)
        check(stream[:16]==struct.pack('>4I',0x40a74,1,0x41808,5),'begin')
        check(stream[-8:]==struct.pack('>2I',0x41808,0),'end')
        for g in range(6):
            off=98304+48*(120*mode+phase)+8*g
            dx,dy=struct.unpack_from('>ff',assets,off)
            for j in range(504):
                k=g*504+j
                at=g*16384+16+j*32
                x,y,z,w=struct.unpack_from('>4f',assets,at)
                packet=struct.pack('>I16sI16sI4f',0x101c30,assets[at+16:at+32],
                                   0x101c80,assets[131072+k*16:131088+k*16],
                                   0x101c00,x+dx,y+dy,z,w)
                check(stream[16+k*60:76+k*60]==packet,(mode,phase,k))
        if phase%30==0:
            rgba=take(960*540*4)
            check(len(set(rgba[::4]))>6,'color variation')
            frames.add(hashes[-1])
            if not offline: Path(f'build/{mode}-{phase}.rgba').write_bytes(rgba)
    pcm=take(9600)
    samples=struct.unpack('<4800h',pcm)
    count=sum(a<=0<b for a,b in zip(samples,samples[1:]))
    check(abs(count-(44,66)[mode])<=1 and 1050<max(samples)<=1100,'tone')
    print('mode',mode,'positive crossings',count,'peak',max(samples))
    if not offline:
        with wave.open(f'build/tone{mode}.wav','wb') as wav:
            wav.setparams((1,2,48000,0,'NONE','NONE'))
            wav.writeframes(pcm)
check(not source.read(1) and len(frames)==8,'frame diversity or trailing bytes')
digest=hashlib.sha256(''.join(hashes).encode()).hexdigest()
print('240 command streams, 725760 vertices, 8 views and 2 tones passed',digest)
if offline or Path('golden.sha256').exists():
    check(digest==Path('golden.sha256').read_text().strip(),'saved capture')
if not offline: Path('build/result.sha256').write_text(digest+'\n')
