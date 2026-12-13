import subprocess as sp,sys,secrets,pathlib
def adb(*args):return sp.check_output(['adb','-s',sys.argv[1],*args],timeout=120)
assert adb('shell','getprop ro.product.model').strip()==b'ASUS_X00TD'
p='/data/local/tmp/arm6-'+secrets.token_hex(6)
try:
 adb('push','test6',p)
 adb('shell','chmod','700',p)
 raw=adb('exec-out',p)
 print(len(raw),raw[-45:])
 pathlib.Path('results.bin').write_bytes(raw)
 assert len(raw)%200==0 and len(raw)>0
finally:print(adb('shell','rm -f '+p+' && test ! -e '+p+' && echo cleaned'))
