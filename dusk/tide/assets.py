"""Six moving groups of fourteen columns, followed by motion and UV tables."""
from math import sin, cos, tau
from struct import pack
from pathlib import Path

groups = [bytearray(16) for _ in range(6)]
uv = bytearray()
palette = ('147f96','37d3ba','ffad46','ef644d','584498','8bd8ec')
for i in range(84):
    g = i%6
    a = tau*(i%28)/28 + (i//28)*.1
    radius = 2.1+2*(i//28)
    x,z = radius*cos(a),radius*sin(a)
    h = 1.6 + .72*sin(a*4+i//28) + (2-i//28)*.68
    w = .2 + .075*(i//28)
    def face(origin, right, up, light):
        color = [v*light/255 for v in bytes.fromhex(palette[g])]
        for u,v in [(0,0),(1,0),(1,1),(0,0),(1,1),(0,1)]:
            p = [o+r*u+t*v for o,r,t in zip(origin,right,up)]
            groups[g].extend(pack('>8f',*p,1,*color,1))
            uv.extend(pack('>4f',u,v,0,1))
    for sign in (-1,1):
        face((x-w,-1,z+w*sign),(2*w,0,0),(0,h,0),.68+.1*sign)
        face((x+w*sign,-1,z-w),(0,0,2*w),(0,h,0),.54+.1*sign)
    for y,b in [(-1,.3),(h-1,1)]:
        face((x-w,y,z-w),(2*w,0,0),(0,0,2*w),b)
data = bytearray()
for group in groups:
    assert len(group)==16+504*32
    data.extend(group.ljust(16384,b'\0'))
for mode in range(2):
    for frame in range(120):
        for g in range(6):
            data.extend(pack('>ff',0,(.4+.65*mode)*sin(tau*(frame/120+g/6))))
assert len(data)<0x20000
Path('assets.bin').write_bytes(data.ljust(0x20000,b'\0')+uv)
