from pathlib import Path
import struct
b=Path('scene.elf').read_bytes()
assert b[:6]==b'\x7fELF\x02\x02' and b[18:20]==b'\x00\x15'
entry,ph=struct.unpack_from('>QQ',b,24)
def seg(i):
 typ,flags,off,v,_,size,mem,_=struct.unpack_from('>II6Q',b,ph+i*56)
 assert typ==1 and off+size<=len(b) and mem==size
 return v,b[off:off+size]
start,code=seg(0);base,data=seg(1)
assert start==entry and base==65536
Path('assets.bin').write_bytes(data)
def signed(x):return (x&32767)-(x&32768)
def translate(p,w):
 op,t,a,b=w>>26,(w>>21)&31,(w>>16)&31,(w>>11)&31
 d=signed(w);T,A,B=[f'G[{j}]' for j in (t,a,b)]
 ea=f'{A}+({d})'
 if op in (14,15):return f'{T}={A if a else 0}+({d*(65536 if op==15 else 1)});'
 if op==24:return f'{A}={T}|{w&65535};'
 if w&0xfc0007ff==0x7c000214:return f'{T}={A}+{B};'
 if w&0xfc1fffff==0x7c0903a6:return f'ctr={T};'
 if op in (32,36,58,62):
  if op in (58,62):assert d%4==0
  if op==32:return f'{T}=get(addr({ea}));'
  if op==36:return f'put(addr({ea}),{T});'
  if op==58:return f'{T}=get64(addr({ea}));'
  return f'put64(addr({ea}),{T});'
 if op==11 and t==1:return f'eq=({A}==(L)({d}));'
 if op==16 and w&3==0:
  dest=p+d;assert start<=dest<start+len(code)
  cond={(16,0):'--ctr',(4,2):'!eq'}[t,a]
  return f'if({cond})goto p{dest};'
 if w==0x44000002:return 'service(G[11]);'
 if w==0x4e800020:return 'return;'
 raise ValueError(hex(w))
with open('ppe.h','w') as f:
 print('static void ppe(U phase){ L G[32]={0},ctr=0,eq=0;G[3]=phase*48;',file=f)
 for i,(w,) in enumerate(struct.iter_unpack('>I',code)):
  pc=start+i*4;print(f'p{pc}: '+translate(pc,w),file=f)
 print('}',file=f)
