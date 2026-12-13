"""Bind the AOT fast path to the trusted Tide text and its entry address."""
from pathlib import Path
import struct
data=Path('build/tide.elf').read_bytes()
entry,table=struct.unpack_from('>QQ',data,24)
kind,flags,offset,base,_,length=struct.unpack_from('>II4Q',data,table)
if kind!=1 or not flags&1 or base!=entry or length>4096:
    raise ValueError('unexpected Tide layout')
text=data[offset:offset+length]
Path('build/key.h').write_text('static const L cached_start='+str(entry)+';\nstatic const B cached_code[]={'+','.join(map(str,text))+'};\n')
