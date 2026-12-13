import subprocess as sp,secrets,sys,time,struct,csv,json,re
adb=['adb','-s',sys.argv[1]]
def call(*args):return sp.check_output(adb+list(args),timeout=60)
def sh(s):return call('shell',s).decode().strip()
assert sh('getprop ro.product.model')=='ASUS_X00TD'
d='/data/local/tmp/six-'+secrets.token_hex(6)
g=json.loads(sh('cmd gpu vkjson'))['devices'][0]
json.dump(dict(name=g['properties']['deviceName'],api=g['properties']['apiVersion'],queues=g['queues'],limits={k:v for k,v in g['properties']['limits'].items() if 'Compute' in k}),open('gpu.json','w'),indent=2)
sh('mkdir '+d)
try:
 call('push','bench',d+'/bench')
 sh('chmod 700 '+d+'/bench')
 with open('samples.csv','w') as f,open('battery.csv','w') as h:
  w=csv.writer(f);w.writerow(['workers','worker','kernel','start_ns','end_ns','vectors','cpu_at_end'])
  z=csv.writer(h);z.writerow(['workers','seconds','battery_C'])
  for m in [1,6]:
   cmd='cd '+d+' && ( '+''.join('./bench '+('long ' if m==6 else '')+f'>r{i} & ' for i in range(m))+'wait )'
   t=time.monotonic()
   p=sp.Popen(adb+['shell',cmd])
   while True:
    temp=int(re.search(r'temperature: (\d+)',sh('dumpsys battery')).group(1))/10
    z.writerow([m,round(time.monotonic()-t,2),temp]);h.flush()
    print(m,round(time.monotonic()-t,2),temp,flush=True)
    if p.poll()!=None:break
    try:p.wait(timeout=4)
    except sp.TimeoutExpired: pass
   for i in range(m):
    buf=call('exec-out','cat',d+f'/r{i}')
    assert len(buf)>=800 and len(buf)%40==0,(i,len(buf))
    for k,s,e,c,cpu in struct.iter_unpack('<5Q',buf):
     w.writerow([m,i,['add','mul','fmla','bank2K','store256K','mixed'][k],s,e,c,cpu])
    f.flush()
finally:
 print(sh('cd '+d+' && rm -f bench r0 r1 r2 r3 r4 r5 && cd .. && rmdir '+d+' && echo cleaned'))
