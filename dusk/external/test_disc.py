"""Minimal synthetic disc. No game or firmware data."""
from inspect_disc import inspect,pup
from pathlib import Path
from tempfile import TemporaryDirectory
import struct,zipfile
def rec(name,sector,length=2048):
    entry=bytearray(33+len(name))
    entry[0]=len(entry)
    struct.pack_into('<I4xI',entry,2,sector,length)
    entry[32]=len(name)
    entry[33:]=name
    return entry
data=bytearray(24*2048)
def store(sector,buf,offset=0):
    start=sector*2048+offset
    data[start:start+len(buf)]=buf
store(16,b'\x01CD001\x01')
store(16,b'\0\x08',128)
store(16,rec(b'\0',17),156)
store(17,rec(b'PS3_GAME',18))
store(18,rec(b'PARAM.SFO;1',20)+rec(b'USRDIR',19))
store(19,rec(b'EBOOT.BIN;1',21))
store(20,struct.pack('<4s4IHHIII',b'\0PSF',0,36,42,1,0,516,5,5,0)+b'TITLE\0Test\0')
store(21,b'SCE\0')
with TemporaryDirectory() as tmp:
    path=Path(tmp)/'test.zip'
    with zipfile.ZipFile(path,'w',zipfile.ZIP_DEFLATED) as z:z.writestr('test.iso',data)
    info=inspect(path,True)
    if info['TITLE']!='Test' or info['format']!='SELF':raise ValueError(info)
    path=Path(tmp)/'test.iso'
    store(19,rec(b'EBOOT.BIN;1',9999))
    path.write_bytes(data)
    try:inspect(path)
    except ValueError:pass
    else:raise ValueError('accepted bad extent')
    path.write_bytes(struct.pack('>8s9Q',b'SCEUF\0\0\0',1,0,1,80,5,256,80,5,0)+b'1.00\n')
    if pup(path)!='1.00':raise ValueError('version')
print('Passed synthetic ZIP, ISO bounds and PUP version tests')
