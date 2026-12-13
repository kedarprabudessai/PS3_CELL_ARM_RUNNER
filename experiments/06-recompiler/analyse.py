import csv,struct,statistics,pathlib,functools
names=['transform','mix','logic','branch','compare']
raw=pathlib.Path('results.bin').read_bytes()
pos=0;measure={};checks=[]
with open('records.csv','w') as f:
 w=csv.writer(f);w.writerow('program rounds mode rep loops elapsed_ns last_worker0_guest_instructions'.split())
 for z in range(250):
  g,n,m,rep,l,t,c=struct.unpack_from('<7Q',raw,pos);pos+=56
  assert g==z//50 and t and c
  w.writerow([names[g],n,m,rep,l,t,c])
  if rep:measure.setdefault((g,n,m),[]).append(t/l/1e6)
  if rep==(7 if m<2 else 5) and m!=0:
   for i in range(6 if m>=3 else 1):
    seed=7 if m==1 else (i+11)%6 if m==4 else i
    checks.append((g,seed,n*(12 if m==4 else 1),raw[pos:pos+16384]))
    pos+=16384
assert len(checks)==75 and pos==len(raw)
def med(g,n,m):return statistics.median(measure[g,n,m])
with open('summary.csv','w') as f:
 w=csv.writer(f);w.writerow('program rounds interpreter_ms compiled_ms speedup serial_batch_ms parallel_batch_ms exchange_batch_ms parallel_speedup'.split())
 for g in range(5):
  for n in [4,128]:
   a,b=med(g,n,0),med(g,n,1)
   row=[names[g],n,a,b,a/b]
   if n==128:
    x,y,z=[med(g,n,m) for m in [2,3,4]]
    row.extend([x,y,z,6*x/y])
   row=[round(x,5) if isinstance(x,float) else x for x in row]
   print(*row,flush=True);w.writerow(row)
M=2**32-1
@functools.lru_cache(None)
def reference(g,seed,n):
 x=7530+seed;data=[]
 for _ in range(4096):
  x=(1664525*x+1013904223)&M;data.append(x)
 if g==3:
  for i in range(0,4096,4):
   v=data[i:i+4]
   for _ in range(n):
    odd=v[0]&1
    for j,a in enumerate(v):
     a=(a+47)&M if odd else a^(M-136)
     v[j]=(((a<<5)|(a>>27))-771)&M
   data[i:i+4]=v
 else:
  for i,x in enumerate(data):
   if g==0:
    for _ in range(n):
     x=(x+91)&M;x=(((x<<7)&M)|(x>>25))^(M-770)
   elif g==1:
    for _ in range(n):
     x^=(x<<13)&M;x^=x>>17;x^=(x<<5)&M
   elif g==2:
    for _ in range(n):
     y=(x<<11)|(x>>21);x=((((y&(M-770))|(x&770))-91)&M)^123
   else:
    for _ in range(n):
     y=((x<<23)&M)|(x>>9);x=(((x^(M-770 if x>y else 0))+y)&M)|2
   data[i]=x
 return struct.pack('>4096I',*data)
for idx,(g,seed,n,d) in enumerate(checks):
 assert reference(g,seed,n)==d,(idx,g,seed,n)
print('All 75 archived output blocks match.')
