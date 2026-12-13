import re
from pathlib import Path
import struct
names='layer'.split()
out=open('blocks.h','w')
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
 if op==13:return f'{T}=receive(s,{a});',None
 if op==269:return f'MUST(wr(s,{a},{T}[0]));',None
 if op&~7 in [0x120,0x1a0]:
  return f'transfer(s,&r[{t}],{A}[0]+({d*16}),{int((op&~7)==0x120)});',None
 k=b&31
 ops={192:f'{A}+{B}',577:f'{A}^{B}',65:f'{A}|{B}',960:f'(V)({A}=={B})',120:f'({A}<<{k})|({A}>>{(-k)%32})',193:f'{A}&{B}',705:f'{A}&~{B}',64:f'{B}-{A}',704:f'(V)({A}>{B})',123:f'{A}<<{b%64}' if b%64<32 else 'splat(0)',121:f'{A}>>{(-b)%64}' if (-b)%64<32 else 'splat(0)'}
 val=ops.get(op)
 if op==708:val=f'(V)((F){A}+(F){B})'
 if op&~3==516:val=f'splat({i})'
 for opcode,sign in [(224,'+'),(160,'&'),(544,'^'),(32,'|')]:
  if op&~7==opcode:val=f'{A}{sign}splat({d})'
 if not val:raise ValueError(hex(w))
 return f'{T}={val};',None
for name in names:
 data=Path(name+'.elf').read_bytes()
 assert data[:6]==b'\x7fELF\x01\x02' and data[18:20]==b'\x00\x17'
 entry,ph=struct.unpack_from('>II',data,24)
 assert struct.unpack_from('>H',data,44)[0]==1
 typ,start,addr,_,length=struct.unpack_from('>5I',data,ph)
 assert typ==1 and length%4==0 and start+length<=len(data)
 words={addr+4*i:w[0] for i,w in enumerate(struct.iter_unpack('>I',data[start:start+length]))}
 ir={};todo=[entry];leaders={entry}
 while todo:
  p=todo.pop()
  if p in ir:continue
  code,targets=decode(p,words[p]);ir[p]=code
  if targets is None:todo.append(p+4)
  else:leaders.update(targets);todo.extend(targets)
 emit('static B data_'+name+'[]={'+','.join(map(str,data))+'};')
 emit('static __attribute__((noinline)) int compiled_'+name+'(State *s){')
 regs=sorted(set(re.findall(r'r\[(\d+)\]', ' '.join(ir.values()))))
 for idx in regs:emit(f'V v{idx}=r[{idx}];')
 for p in sorted(ir):
  if p in leaders:
   emit(f'p{p}:;')
   count=1
   while p+count*4 in ir and p+count*4 not in leaders:count+=1
   emit(f'steps+={count}; if(steps>2000000)return -1;')
  line=re.sub(r'r\[(\d+)\]',r'v\1',ir[p])
  if line.startswith('pc='):
   for idx in regs:emit(f'r[{idx}]=v{idx};')
  emit(line)
 emit('}')
 print(name,len(ir),'reachable instructions',len(leaders),'blocks')
emit('static struct {B *data;L size;int (*fn)(State*);} guests[]={')
for name in names:emit('{data_'+name+',sizeof data_'+name+',compiled_'+name+'},')
emit('};')
