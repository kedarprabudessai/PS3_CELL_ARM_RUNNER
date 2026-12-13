"""Use only developer-built, trusted fixtures on the selected Android device."""
import secrets,struct,sys,subprocess as sp
from pathlib import Path
root='/data/local/tmp/boot-'+secrets.token_hex(8)
def adb(*args,ok=True):
    return sp.run(['adb','-s',sys.argv[1],*args],check=ok,capture_output=True,timeout=40)
adb('shell','mkdir',root)
try:
    for name in ['runner','bytes']:
        adb('push','build/'+name,root+'/'+name)
        adb('shell','chmod','700',root+'/'+name)
    if adb('exec-out',root+'/bytes').stdout!=b'PASS':raise RuntimeError('SPU comparison failed')
    print('ABSDB and AVGB passed all 65536 byte pairs')
    elf=Path('build/hello.elf').read_bytes()
    off=struct.unpack_from('>Q',elf,struct.unpack_from('>Q',elf,32)[0]+8)[0]
    def run(data,status,text,option=""):
        Path('build/probe.elf').write_bytes(data)
        adb('push','build/probe.elf',root+'/guest')
        result=adb('shell',f'cd {root} && ./runner {option} < guest',ok=False)
        print(result.returncode,result.stdout.decode().strip())
        if result.returncode!=status or text not in result.stdout:raise RuntimeError(result)
    run(elf,0,b'ARM PASS')
    descriptor=Path("build/opd.elf").read_bytes()
    run(descriptor,0,b'ARM PASS','descriptor')
    run(descriptor,2,b'invalid')
    run(descriptor.replace(bytes.fromhex('0000100000010000'),b'\xff'*8),2,b'invalid','descriptor')
    # Synthetic 64 KiB aligned layout. Two populated segments and a
    # descriptor in writable data. No game code or assets.
    large=bytearray(28578592)
    large[:64]=elf[:64]
    struct.pack_into('>QQ',large,24,27724296,64)
    struct.pack_into('>Q',large,40,0)
    struct.pack_into('>HHH',large,58,0,0,0)
    struct.pack_into('>II6Q',large,64,1,5,0,65536,65536,27640088,27640088,65536)
    struct.pack_into('>II6Q',large,120,1,6,27656192,27721728,27721728,922400,6468464,65536)
    large[4096:4100]=bytes.fromhex('4e800020')
    struct.pack_into('>II',large,27724296-65536,65536+4096,27721728)
    run(large,0,b'','descriptor')
    print("Large synthetic layout returned successfully")
    run(elf[:57],2,b'invalid')
    for word in [0xffffffff,0x48000000,0x44000002]:
        run(elf[:off]+struct.pack('>I',word)+elf[off+4:],1,b'pc=1000')
    run(elf.replace(bytes.fromhex('38a00009'),bytes.fromhex('38a01000')),1,b'stopped')
finally:
    adb('shell',f'rm -f {root}/runner {root}/bytes {root}/guest && rmdir {root}')
