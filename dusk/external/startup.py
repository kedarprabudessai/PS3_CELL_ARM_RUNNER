"""Exercise trusted SELF fixtures and optionally preflight a local retail SELF."""
from pathlib import Path
import secrets, struct, subprocess as sp, sys, zlib

def wrap(elf,compressed):
    count=struct.unpack_from('>H',elf,56)[0]
    header=bytearray(1024)
    struct.pack_into('>4sIHHIQQ',header,0,b'SCE\0',2,0,1,0,1024,len(elf))
    struct.pack_into('>6Q',header,32,3,112,144,208,0,656)
    header[144:208]=elf[:64]
    for i in range(count):
        p=elf[64+56*i:120+56*i]
        header[208+i*56:264+i*56]=p
        offset,_,_,size=struct.unpack_from('>4Q',p,8)
        data=elf[offset:offset+size]
        if compressed:data=zlib.compress(data)
        struct.pack_into('>QQIIQ',header,656+i*32,len(header),len(data),1+compressed,0,0)
        header.extend(data)
    return header

def test(serial,retail=None):
    folder='/data/local/tmp/start-'+secrets.token_hex(10)
    def adb(*args,check=True):
        return sp.run(['adb','-s',serial,*args],capture_output=True,check=check,timeout=45)
    def run(path,arg,code,token):
        adb('push',str(path),folder+'/guest')
        r=adb('shell',f'cd {folder} && ./runner {arg} < guest',check=False)
        print(r.stdout.decode().strip())
        if r.returncode!=code or token not in r.stdout:raise RuntimeError(r)
    adb('shell','mkdir','-m','700',folder)
    try:
        adb('push','build/runner',folder+'/runner')
        adb('shell','chmod','700',folder+'/runner')
        path=Path('build/fixture.self')
        for name,arg in [('hello',''),('opd','descriptor')]:
            for compressed in (False,True):
                sample=wrap(Path('build',name+'.elf').read_bytes(),compressed)
                path.write_bytes(sample)
                run(path,arg,0,b'ARM PASS')
        for offset,value in [(72,2**63),(656,2**63),(680,1)]:
            bad=sample.copy()
            struct.pack_into('>Q',bad,offset,value)
            path.write_bytes(bad)
            run(path,'descriptor',2,b'invalid')
        path.write_bytes(sample[:-2])
        run(path,'descriptor',2,b'invalid')
        run("build/memory.elf","",0,b"")
        print("Memory allocation and free passed")
        data=Path("build/memory.elf").read_bytes()
        for old,new in [("38800200","38800201"),("7e639b78","7e238b78")]:
            bad=data.replace(bytes.fromhex(old),bytes.fromhex(new),1)
            if bad==data:raise RuntimeError("missing instruction")
            path.write_bytes(bad)
            run(path,"",1,b"stopped at pc=")
        if retail:
            run(retail,'inspect',2,b'PPE instructions=0')
    finally:
        adb('shell',f'rm -f {folder}/guest {folder}/runner && rmdir {folder} && test ! -e {folder}')

if __name__=='__main__':test(*sys.argv[1:])
