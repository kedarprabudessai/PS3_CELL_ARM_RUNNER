import re
from pathlib import Path
import struct
import sys
source=Path(sys.argv[1] if len(sys.argv)>1 else 'layer.elf')
names=[source.stem]
out=open(sys.argv[2] if len(sys.argv)>2 else 'blocks.h','w')
def emit(*s):print(*s,file=out)
def signed(k,w):return (k&((1<<(w-1))-1))-(k&(1<<(w-1)))
def decode(pc,w):
 op,t,a,b=w>>21,w&127,w>>7&127,w>>14&127
 i=signed(w>>7,16);d=signed(w>>14,10)
 A,B,T=f'r[{a}]',f'r[{b}]',f'r[{t}]'
 if w<16384:return f'pc={pc+4};return {w};',[]
 if op&~3 in (0x100,0x108,0x190):
  addr=pc+4*i
  if op&~3==0x190:return f'goto p{addr};',[addr]
  cond='!' if op&~3==0x100 else ''
  return f'if({cond}{T}[0])goto p{addr};',[addr,pc+4]
 if op==13:
  if a not in (24,29):raise ValueError('unsupported read channel')
  return f'read_channel(s,{a},&{T})',[pc+4]
 if op==269:
  if a not in (*range(16,24),28):raise ValueError('unsupported write channel')
  return f'write_channel(s,{a},{T}[0])',[pc+4]
 if op&~7 in [0x120,0x1a0]:
  return f'transfer(s,&r[{t}],{A}[0]+({d*16}),{int((op&~7)==0x120)});',None
 k=b&31
 ops={192:f'{A}+{B}',577:f'{A}^{B}',65:f'{A}|{B}',960:f'(V)({A}=={B})',120:f'({A}<<{k})|({A}>>{(-k)%32})',193:f'{A}&{B}',705:f'{A}&~{B}',64:f'{B}-{A}',704:f'(V)({A}>{B})',123:f'{A}<<{b%64}' if b%64<32 else 'splat(0)',121:f'{A}>>{(-b)%64}' if (-b)%64<32 else 'splat(0)'}
 ops.update({201:f'~({A}&{B})',73:f'~({A}|{B})',585:f'~({A}^{B})',713:f'{A}|~{B}',
             576:f'(V)((SignedWords){A}>(SignedWords){B})'})
 val=ops.get(op)
 if op==83:val=f"(V)(((ByteVec){A}>(ByteVec){B})&((ByteVec){A}-(ByteVec){B}) | ((ByteVec){A}<=(ByteVec){B})&((ByteVec){B}-(ByteVec){A}))"
 if op==211:val=f"(V)(((ByteVec){A}|(ByteVec){B})-(((ByteVec){A}^(ByteVec){B})>>1))"
 if op&~7==96:val=f'splat({d})-{A}'
 if op==708:val=f'(V)((F){A}+(F){B})'
 if op&~3==516:val=f'splat({i})'
 for opcode,sign in [(224,'+'),(160,'&'),(544,'^'),(32,'|')]:
  if op&~7==opcode:val=f'{A}{sign}splat({d})'
 if not val:raise ValueError(hex(w))
 return f'{T}={val};',None
for name in names:
 data=source.read_bytes()
 if len(data)<52 or not (data[:6]==b'\x7fELF\x01\x02' and data[18:20]==b'\x00\x17'):raise ValueError('invalid SPU ELF')
 entry,ph=struct.unpack_from('>II',data,24)
 if ph+32>len(data) or struct.unpack_from('>H',data,44)[0]!=1:raise ValueError('invalid program table')
 typ,start,addr,_,length=struct.unpack_from('>5I',data,ph)
 if typ!=1 or length%4 or addr%4 or start+length>len(data) or addr+length>262144:raise ValueError('invalid SPU load')
 words={addr+4*i:w[0] for i,w in enumerate(struct.iter_unpack('>I',data[start:start+length]))}
 ir={};todo=[entry];leaders={entry}
 while todo:
  p=todo.pop()
  if p in ir:continue
  if p not in words:raise ValueError(f"invalid instruction address {p:#x}")
  code,targets=decode(p,words[p]);ir[p]=code
  if targets is None:todo.append(p+4)
  else:leaders.update(targets);todo.extend(targets)
 emit('static B data_'+name+'[]={'+','.join(map(str,data))+'};')
 emit('static __attribute__((noinline)) int compiled_'+name+'(State *s){')
 regs=sorted(set(re.findall(r'r\[(\d+)\]', ' '.join(ir.values()))))
 for idx in regs:emit(f'V v{idx}=r[{idx}];')
 channels={p for p,line in ir.items() if line.startswith(('read_channel','write_channel'))}
 leaders.update(channels)
 if channels:
  emit('int io; switch(pc){')
  for p in sorted(channels|{entry}):emit(f'case {p}:goto p{p};')
  emit('default:return -4;}')
 elif entry!=min(ir):emit(f'goto p{entry};')
 for p in sorted(ir):
  if p in leaders:
   emit(f'p{p}:;')
   count=1
   while p+count*4 in ir and p+count*4 not in leaders:count+=1
   emit(f'steps+={count}; if(steps>2000000)return -1;')
  line=re.sub(r'r\[(\d+)\]',r'v\1',ir[p])
  if p in channels:
   emit(f'io={line};if(io!=IO_DONE){{pc={p};steps--;goto suspended;}}')
   continue
  if line.startswith('pc='):
   for idx in regs:emit(f'r[{idx}]=v{idx};')
  emit(line)
 if channels:
  emit('suspended:;')
  for idx in regs:emit(f'r[{idx}]=v{idx};')
  emit('return io;')
 emit('}')
 print(name,len(ir),'reachable instructions',len(leaders),'blocks')
emit('static struct {B *data;L size;int (*fn)(State*);} guests[]={')
for name in names:emit('{data_'+name+',sizeof data_'+name+',compiled_'+name+'},')
emit('};')
