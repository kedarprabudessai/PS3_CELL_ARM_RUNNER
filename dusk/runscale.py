import secrets,subprocess as sp,sys,pathlib
def adb(*args):return sp.check_output(['adb','-s',sys.argv[1],*args],timeout=210)
assert adb('shell','getprop ro.product.model').strip()==b'ASUS_X00TD'
p='/data/local/tmp/armdemo-'+secrets.token_hex(6)
try:
 adb('push','armdemo',p)
 adb('shell','chmod','700',p)
 raw=adb('exec-out',p)
 print(len(raw),raw[-60:])
 pathlib.Path('scaling.bin').write_bytes(raw)
 assert raw.endswith(b'verified')
finally:print(adb('shell','rm -f '+p+' && test ! -e '+p+' && echo cleaned'))
