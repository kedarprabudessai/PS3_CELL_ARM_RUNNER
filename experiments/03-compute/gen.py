import struct
# Encode one synthetic SPU block, then decode the bytes for both native targets.
block=[(0xc0,11,0,1),(0x078,12,11,7),(0x241,0,12,2)]
raw=b''.join(struct.pack('>I',op<<21|b<<14|a<<7|t) for op,t,a,b in block)
open('spu.bin','wb').write(raw)
words=struct.unpack('>3I',raw)
with open('generated.h','w') as f,open('kernel.comp','w') as g:
 print('static volatile unsigned code[]={'+','.join(map(hex,words))+'};',file=f)
 print('static inline V block(V r0,V r1,V r2){V r11,r12;',file=f)
 print('''#version 450
layout(local_size_x=64) in;
layout(set=0,binding=0,std430) buffer Data {uvec4 x[];};
layout(push_constant) uniform P {uint rounds;};
void main(){
 uint i=gl_GlobalInvocationID.x;
 uvec4 r0=x[i],r1=uvec4(1,3,5,7),r2=uvec4(0x98765432u,0xabcd4321u,0x12345678u,0x87654321u),r11,r12;
 for(uint j=0;j<rounds;j++){''',file=g)
 for w in words:
  op,t,a,b=w>>21,w&127,w>>7&127,w>>14&127
  expr={192:f'r{a}+r{b}',577:f'r{a}^r{b}',120:f'(r{a}<<{b})|(r{a}>>{32-b})'}[op]
  for out in [f,g]:print(f'r{t}={expr};',file=out)
 print('return r0;}',file=f)
 print('} x[i]=r0;}',file=g)
