from pathlib import Path
import struct
def outputs(path):
 raw=Path(path).read_bytes()
 pos=0
 for _ in range(250):
  g,n,m,rep,l,t,c=struct.unpack_from('<7Q',raw,pos);pos+=56
  yield (g,n,m,rep,l,c)
  if rep==(7 if m<2 else 5) and m!=0:
   for i in range(6 if m>=3 else 1):
    yield raw[pos:pos+16384];pos+=16384
 assert pos==len(raw)
assert list(outputs('original/results.bin'))==list(outputs('results.bin'))
print('Both versions match on 250 metadata records and 75 output blocks.')
