import secrets,subprocess as sp,sys
def adb(*args):return sp.check_output(['adb','-s',sys.argv[1],*args],timeout=90).decode().strip()
assert adb('shell','getprop ro.product.model')=='ASUS_X00TD'
p='/data/local/tmp/exp3-'+secrets.token_hex(6)
try:
 adb('push','test3',p)
 adb('shell','chmod','700',p)
 r=adb('exec-out',p)
 print(r[:280],r[-280:])
 open('log.txt','w').write(r+'\n')
 assert r.endswith('# verified')
 open('runs.csv','w').write('\n'.join(l for l in r.splitlines() if not l.startswith('#'))+'\n')
finally:
 print(adb('shell','rm -f '+p+' && test ! -e '+p+' && echo cleaned'))
