"""Generate a minimal disc fixture for the Cell ARM Lab ISO reader."""
from pathlib import Path
import struct, subprocess
subprocess.run('powerpc64-linux-gnu-as -mbig -mppc64 -o build/disc.o launcher/tests/disc.s'.split(),check=True)
subprocess.run('powerpc64-linux-gnu-ld -m elf64ppc -T ../ppe.ld -o build/disc.elf build/disc.o'.split(),check=True)
elf=Path('build/disc.elf').read_bytes()
data=b'skipDISC PASS\n'
image=bytearray(22*2048)
def record(sector,size,name,folder=False):
    buf=bytearray((34+len(name))&~1)
    buf[0]=len(buf)
    for pos,value in [(2,sector),(10,size)]:
        struct.pack_into('<I',buf,pos,value)
        struct.pack_into('>I',buf,pos+4,value)
    buf[25]=2 if folder else 0
    buf[32]=len(name)
    buf[33:33+len(name)]=name
    return buf
def write(pos,b):
    image[pos:pos+len(b)]=b
write(32768,b'\1CD001\1')
write(32768+128,b'\0\x08')
write(32768+156,record(18,2048,b'\0',True))
write(18*2048,record(19,2048,b'PS3_GAME',True))
write(19*2048,record(20,2048,b'USRDIR',True))
write(20*2048,record(22,len(elf),b'EBOOT.BIN;1')+record(21,len(data),b'DATA.TXT;1'))
write(21*2048,data)
image.extend(elf)
image.extend(bytes(-len(image)%2048))
Path('build/DiscTest.iso').write_bytes(image)
