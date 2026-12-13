"""Local read-only ISO9660 / zipped ISO / SFO / PUP preflight. No extraction."""
import argparse
from contextlib import ExitStack
from pathlib import Path
import struct,zipfile,json

def require(ok,message):
    if not ok: raise ValueError(message)

def sfo(data):
    magic,_,keys,values,n=struct.unpack_from('<4s4I',data)
    require(magic==b'\0PSF' and 20+16*n<=keys<=values<=len(data),'bad SFO table')
    result={}
    for i in range(n):
        key,fmt,length,capacity,start=struct.unpack_from('<HHIII',data,20+i*16)
        end=data.find(b'\0',keys+key,values)
        require(end>=0 and length<=capacity and values+start+length<=len(data),'bad SFO entry')
        name=data[keys+key:end].decode('ascii')
        if name in ('TITLE','TITLE_ID','PS3_SYSTEM_VER','APP_VER','CATEGORY'):
            result[name]=data[values+start:values+start+length].rstrip(b'\0').decode()
    return result

def pup(path,inventory=None):
    with path.open('rb') as f:
        magic,version,build,count,header,size=struct.unpack('>8s5Q',f.read(48))
        require(magic==b'SCEUF\0\0\0' and header+size==path.stat().st_size and
                48+32*count<=header and count<=128,'invalid PUP')
        records=[struct.unpack('>4Q',f.read(32)) for i in range(count)]
        for kind,pos,length,_ in records:
            require(header<=pos and pos+length<=header+size,'bad PUP record')
        if inventory is not None:
            for kind,pos,length,_ in records:
                if kind!=0x300:continue
                names=[]
                sce_flash=0
                end=pos+length
                while pos+512<=end:
                    f.seek(pos)
                    block=f.read(512)
                    if not any(block):break
                    checksum=int(block[148:156].strip(b' \0'),8)
                    require(sum(block[:148])+256+sum(block[156:])==checksum,'tar checksum')
                    size=int(block[124:136].strip(b' \0'),8)
                    names.append(block[:100].split(b'\0')[0])
                    if names[-1].startswith(b'dev_flash') and size>=12 and pos+524<=end:
                        sce_flash+=f.read(12)==struct.pack('>4sIHH',b'SCE\0',2,0,3)
                    pos+=512+((size+511)//512)*512
                    require(pos<=end,'tar size')
                inventory.update(package_entries=len(names),sce_flash_packages=sce_flash,
                                 flash_packages=sum(x.startswith(b'dev_flash') for x in names))
        for kind,pos,length,_ in records:
            if kind==256 and length<=32:
                f.seek(pos)
                return f.read(length).decode('ascii').strip()
        raise ValueError('missing PUP version')

def executable(data):
    # Classify and inspect only public headers. No payload decoding.
    if data.startswith(b'SCE\0'):
        info={'format':'SELF'}
        if len(data)<64:return info
        elf,ph=struct.unpack_from('>QQ',data,48)
    elif data.startswith(b'\x7fELF'):
        info={'format':'ELF'}
        if len(data)<64:return info
        elf=0
        ph=struct.unpack_from('>Q',data,32)[0]
    else:return {'format':'unrecognized'}
    if elf+64>len(data) or data[elf:elf+6]!=b'\x7fELF\x02\x02':return info
    machine=struct.unpack_from('>H',data,elf+18)[0]
    entry=struct.unpack_from('>Q',data,elf+24)[0]
    width,count=struct.unpack_from('>HH',data,elf+54)
    info.update(machine=machine,entry=hex(entry),program_headers=count)
    if width!=56 or ph+width*count>len(data):return info
    spans=[]
    for i in range(count):
        kind,flags,pos,addr,_,size,mem,align=struct.unpack_from('>II6Q',data,ph+width*i)
        if kind==1 and mem:
            spans.append((addr,addr+mem))
    if spans:
        info.update(load_segments=len(spans),mapped_bytes=sum(b-a for a,b in spans),
                    highest_end_exclusive=hex(max(b for a,b in spans)))
    return info

def inspect(path,deep=False):
    with ExitStack() as ctx:
        if path.suffix.lower()=='.zip':
            z=ctx.enter_context(zipfile.ZipFile(path))
            images=[i for i in z.infolist() if i.filename.lower().endswith('.iso')]
            require(len(images)==1,'expected one ISO')
            f=ctx.enter_context(z.open(images[0]))
            size=images[0].file_size
        else:
            f=ctx.enter_context(path.open('rb'))
            size=path.stat().st_size
        def read(pos,n):
            require(pos+n<=size and n<=4*1024**2,'read outside limits')
            if pos>f.tell() and isinstance(f,zipfile.ZipExtFile):
                while f.tell()<pos:
                    require(f.read(min(pos-f.tell(),4*1024**2)),'short stream')
            else:f.seek(pos)
            data=f.read(n)
            require(len(data)==n,'short read')
            return data
        def record(r):
            sector,length=struct.unpack_from('<I4xI',r,2)
            require(sector*2048+length<=size,'invalid extent')
            return (sector*2048,length)
        def find(loc,name):
            buf=read(*loc)
            i=0
            while i<len(buf):
                n=buf[i]
                if not n:
                    i=(i//2048+1)*2048
                    continue
                r=buf[i:i+n]
                require(len(r)==n and n>=34 and 33+r[32]<=n,'bad directory record')
                if r[33:33+r[32]].split(b';')[0]==name:
                    require(not r[25]&128,'multi-extent target unsupported')
                    return record(r)
                i+=n
            raise ValueError('missing '+name.decode())
        pvd=read(32768,2048)
        require(pvd[:7]==b'\x01CD001\x01' and pvd[128:130]==b'\x00\x08','expected ISO9660')
        game=find(record(pvd[156:]),b'PS3_GAME')
        param=find(game,b'PARAM.SFO')
        boot=find(find(game,b'USRDIR'),b'EBOOT.BIN')
        info=sfo(read(*param))
        info.update(iso_bytes=size,boot_offset=boot[0],boot_bytes=boot[1])
        if deep:
            require(boot[1]>=16,'short executable')
            info.update(executable(read(boot[0],min(boot[1],65536))))
        return info

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('disc',type=Path)
    parser.add_argument('--pup',type=Path)
    parser.add_argument('--deep',action='store_true')
    args=parser.parse_args()
    result=inspect(args.disc,args.deep)
    if args.pup:result['update_version']=pup(args.pup,result)
    print(json.dumps(result,indent=2))
