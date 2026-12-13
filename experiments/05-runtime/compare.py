import csv,struct,subprocess as sp,sys,statistics as st,hashlib,secrets,pathlib
def ref(n):
 s=7530
 out=bytearray()
 for _ in range(4096):
  s=(1664525*s+1013904223)%2**32
  a=s
  for i in range(n):
   a=(a+91)%2**32
   a=((a*128)%2**32+a//2**25)^0xfffffcfd
  out+=a.to_bytes(4,'big')
 return out
def adb(*a):return sp.check_output(['adb','-s',sys.argv[1],*a],timeout=45)
if len(sys.argv)>1:
 assert adb('shell','getprop ro.product.model').strip()==b'ASUS_X00TD'
 p='/data/local/tmp/spu5-'+secrets.token_hex(6)
 try:
  adb('push','phone',p)
  adb('shell','chmod','700',p)
  for i in range(3):
   pathlib.Path(f'arm{i}.bin').write_bytes(adb('exec-out',p))
 finally: print(adb('shell','rm -f '+p+' && test ! -e '+p+' && echo cleaned'))
 for i in range(3):pathlib.Path(f'x86{i}.bin').write_bytes(sp.check_output(['./laptop']))
cases={n:ref(n) for n in [1,16,256]}
for n,data in cases.items():print(n,hashlib.sha256(data).hexdigest())
with open('timings.csv','w') as f,open('summary.csv','w') as h:
 w=csv.writer(f);z=csv.writer(h)
 w.writerow('device batch rounds rep fused instructions ns mailbox gets puts'.split())
 z.writerow('device rounds instructions interpreter_ms specialized_ms speedup'.split())
 for dev in ['arm','x86']:
  times={}
  for batch in range(3):
   buf=pathlib.Path(f'{dev}{batch}.bin').read_bytes()
   assert len(buf)==102144,len(buf)
   pos=0
   for n in cases:
    for rep in range(10):
     for j in range(2):
      row=struct.unpack_from('<8Q',buf,pos);pos+=64
      _,_,opt,c,t,mail,g,p=row
      assert row[:3]==(n,rep,(rep+j)%2) and (mail,g,p)==(8,1,1) and t>0 and c==34+1024*(6+5*n),row
      if rep==9:
       assert buf[pos:pos+16384]==cases[n]
       pos+=16384
      if rep:times.setdefault((n,opt),[]).append(t)
      w.writerow([dev,batch,*row])
   assert pos==len(buf)
  for n in cases:
   a,b=[st.median(times[n,i])/1e6 for i in range(2)]
   line=[dev,n,34+1024*(6+5*n),a,b,round(a/b,2)]
   z.writerow(line);print(*line)
