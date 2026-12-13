from verify_both import outputs
import struct,statistics,csv,pathlib
hashes={}
for item in outputs('results.bin'):
 if isinstance(item,tuple):
  g,n,m,rep,l,c=item
  if m==4 and rep==5:hashes[g]=2166136261
 elif m==4:
  h=hashes[g]
  for x in item:h=((h^x)*16777619)&0xffffffff
  hashes[g]=h
rows=list(struct.iter_unpack('<5Q',pathlib.Path('sustained/results.bin').read_bytes()))
assert len(rows)%5==0 and rows[-1][3]>=30000000000
with open('sustained/verified.csv','w') as f:
 w=csv.writer(f);w.writerow(['cycle','program','start_ns','end_ns','hash','ms_per_exchange'])
 for i,(cycle,g,a,b,h) in enumerate(rows):
  assert (cycle,g)==divmod(i,5) and b>a and h==hashes[g]
  w.writerow([cycle,g,a,b,h,(b-a)/12e6])
print(len(rows)//5,'cycles',len(rows)*12,'six-way exchanges',rows[-1][3]/1e9,'s')
for i,name in enumerate(['transform','mix','logic','branch','compare']):
 x=[(b-a)/12e6 for _,g,a,b,h in rows if g==i]
 print(name,'first 10 / overall / last 10 medians (ms)',*[round(statistics.median(z),3) for z in (x[:10],x,x[-10:])])
