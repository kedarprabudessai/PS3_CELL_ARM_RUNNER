import secrets,struct,subprocess as sp,sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from startup import wrap

base='/data/local/tmp/relay-'+secrets.token_hex(8)
def adb(*args,check=True):
    return sp.run(['adb','-s',sys.argv[1],*args],capture_output=True,check=check,timeout=30)
def attempt(data,expected,code=0,arg='relay'):
    tmp=Path('build/case.bin')
    tmp.write_bytes(data)
    adb('push',str(tmp),base+'/guest')
    run=adb('shell',f'cd {base} && ./runner {arg} < guest',check=False)
    if run.returncode!=code or expected not in run.stdout:
        raise RuntimeError((run.returncode,run.stdout,expected))
    print(run.stdout,flush=True)

def replace(data,old,new):
    if data.count(old)!=1:raise ValueError(old)
    return data.replace(old,new)

guest=Path('build/relay.elf').read_bytes()
adb('shell','mkdir','-m','700',base)
try:
    adb('push','build/runner',base+'/runner')
    adb('shell','chmod','700',base+'/runner')
    for index,string in enumerate([b'Relay on ARM64',b'',b'X',b'odd',b'0123456789'*5]):
        data=bytearray(guest)
        data[0x20030:0x20031+len(string)]=string+b'\0'
        value=5381
        for ch in string:value=((value*33)^ch)&0xffffffff
        expected=struct.pack('>Q',value)+b' imports=6 yields=1 joins=1 status=0 transitions=2'
        attempt(data,expected)
        if not index:
            for compressed in (False,True):attempt(wrap(data,compressed),expected)
    for old,new in [(b'sysPrxForUser',b'badPrxForUser'),(bytes.fromhex('2d36462b'),b'????'),
                    (bytes.fromhex('1b434cec'),bytes(4))]:
        attempt(replace(guest,old,new),b'import rejection',1)
    attempt(replace(guest,bytes.fromhex('32267a31'),bytes.fromhex('2d36462b')),b'import rejection',1)
    attempt(guest.replace(bytes.fromhex('38600018'),bytes.fromhex('38600019'),1),b'thread=1 stopped',1)
    for old,new in [('e87f0010','38600001'),('3ce00001','3ce00002'),('389f0008','38800000')]:
        attempt(replace(guest,bytes.fromhex(old),bytes.fromhex(new)),b'thread=1 stopped',1)
    corrupt=bytearray(guest)
    params=corrupt.index(bytes.fromhex('1b434cec'))-4
    import_table=struct.unpack_from('>I',corrupt,params+24)[0]
    struct.pack_into('>I',corrupt,import_table+24,0x10000)
    attempt(corrupt,b'import rejection',1)
    tide=Path('build/tide.elf').read_bytes()
    attempt(tide,b'cache=1',0,'key')
    attempt(tide[:4096]+bytes(4)+tide[4100:],b'cache=0',0,'key')
finally:
    adb('shell',f'rm -f {base}/guest {base}/runner && rmdir {base}')
