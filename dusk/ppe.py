from pathlib import Path
import struct
import sys

def text_segment(b):
    """Return the sole executable segment for the ahead-of-time translator."""
    if len(b)<64 or b[:7]!=b'\x7fELF\x02\x02\x01' or struct.unpack_from('>HHI',b,16)!=(2,21,1):
        raise ValueError("expected big-endian PowerPC64 executable")
    entry,ph=struct.unpack_from('>QQ',b,24)
    eh,phsize,count=struct.unpack_from('>HHH',b,52)
    if eh!=64 or phsize!=56 or ph<64 or ph+count*56>len(b):
        raise ValueError("invalid program table")
    loads=[]
    code=[]
    for j in range(count):
        typ,flags,off,v,_,size,mem,align=struct.unpack_from('>II6Q',b,ph+j*56)
        if typ in (2,3):
            raise ValueError("dynamic linking unsupported")
        if typ!=1:
            continue
        if size>mem or off+size>len(b) or v+mem>0x80000:
            raise ValueError("segment outside file or RAM")
        if align>1 and (align&(align-1) or (v-off)%align):
            raise ValueError("bad alignment")
        if not mem:
            continue
        if len(loads)>=16 or any(v<end and start<v+mem for start,end in loads):
            raise ValueError("invalid segment layout")
        loads.append((v,v+mem))
        if flags&1:
            code.append((v,b[off:off+size]))
    if len(code)!=1:
        raise ValueError("translator needs one executable segment")
    start,text=code[0]
    if start%4 or len(text)%4 or entry%4 or not start<=entry<start+len(text):
        raise ValueError("invalid instruction layout or entry")
    return entry,start,text

entry,start,code=text_segment(Path(sys.argv[1] if len(sys.argv)>1 else 'scene.elf').read_bytes())
def signed(x):return (x&32767)-(x&32768)
def translate(p,w):
 op,t,a,b=w>>26,(w>>21)&31,(w>>16)&31,(w>>11)&31
 d=signed(w);T,A,B=[f'G[{j}]' for j in (t,a,b)]
 ea=f'{A if a else 0}+({d})'
 if op in (14,15):return f'{T}={A if a else 0}+({d*(65536 if op==15 else 1)});'
 if op in (24,25,26,27):
  sign='|' if op<26 else '^'
  value=(w&65535)<<((op&1)*16)
  return f'{A}={T}{sign}{value};'
 if op==31 and not w&1:
  xo=w>>1&1023
  if xo in (28,444,316):
   sign={28:'&',444:'|',316:'^'}[xo]
   return f'{A}={T}{sign}{B};'
  if xo==124:return f'{A}=~({T}|{B});'
  if xo==40:return f'{T}={B}-{A};'
 if w&0xfc0007ff==0x7c000214:return f'{T}={A}+{B};'
 if w&0xfc1fffff==0x7c0903a6:return f'ctr={T};'
 if op in (32,34,36,38,40,44,58,62):
  width={32:4,34:1,36:4,38:1,40:2,44:2,58:8,62:8}[op]
  if width==8 and d%4:raise ValueError("unsupported DS access")
  ptr=f'addr({ea},{width})'
  if op==34:return f'{T}=*{ptr};'
  if op==38:return f'*{ptr}=(B){T};'
  if op==40:return f'{T}=be16({ptr});'
  if op==44:return f'{{ B *dest={ptr};dest[0]={T}>>8;dest[1]={T}; }}'
  if op==32:return f'{T}=get({ptr});'
  if op==36:return f'put({ptr},{T});'
  if op==58:return f'{T}=get64({ptr});'
  return f'put64({ptr},{T});'
 if op==11 and t==1:return f'eq=({A}==(L)({d}));'
 if op==16 and w&3==0:
  dest=p+d
  if not start<=dest<start+len(code):raise ValueError("invalid branch target")
  if (t,a) not in ((16,0),(4,2),(12,2)):raise ValueError("unsupported branch")
  cond={(16,0):'--ctr',(4,2):'!eq',(12,2):'eq'}[t,a]
  return f'if({cond})goto p{dest};'
 if w==0x44000002:return 'service(G[11]);'
 if w==0x4e800020:return 'return;'
 raise ValueError(hex(w))
with open(sys.argv[2] if len(sys.argv)>2 else 'ppe.h','w') as f:
 print('static void ppe(U phase){ L G[32]={0},ctr=0,eq=0;G[3]=phase*48;',file=f)
 if entry!=start:print(f'goto p{entry};',file=f)
 for i,(w,) in enumerate(struct.iter_unpack('>I',code)):
  pc=start+i*4;print(f'p{pc}: '+translate(pc,w),file=f)
 print('}',file=f)
