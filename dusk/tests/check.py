from pathlib import Path
import hashlib
import struct
import sys
from reference import cases,scalar,vector

def check(data):
    if len(data)!=256*208+4 or data[-4:]!=b'PASS':
        raise ValueError('ARM run incomplete or internal comparison failed')
    taken = 0
    for i,buf in enumerate(cases()):
        a,b = struct.unpack_from('>i12xi',buf)
        taken += a>b
        for name,start,expected in [('PPE',208*i,scalar(buf)),('SPU',208*i+96,vector(buf))]:
            if data[start:start+len(expected)]!=expected:
                raise ValueError(f'{name} case {i} differs from reference')
    print(f'PASS 256 PPE and 256 SPU cases. SPU signed branch outcomes {taken}/{256-taken}.')
    print('ARM output SHA-256',hashlib.sha256(data).hexdigest())

if __name__=='__main__':
    check(Path(sys.argv[1]).read_bytes())
