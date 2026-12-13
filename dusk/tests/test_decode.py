"""Reject unsupported words even when Python assertions are disabled."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

root=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
    src=Path(tmp)/'mutant.elf'
    dest=Path(tmp)/'generated.h'
    for name,script,words in [
        ('scalar','ppe.py',[0xffffffff,0xe8c50001,0x41827ffc,0x40000000,0x7cc83839]),
        ('vector','translate.py',[0xffffffff,0x327f0000]),
    ]:
        data=(root/'tests'/f'{name}.elf').read_bytes()
        if name=='scalar':
            ph=struct.unpack_from('>Q',data,32)[0]
            offset=struct.unpack_from('>Q',data,ph+8)[0]
        else:
            entry,ph=struct.unpack_from('>II',data,24)
            start,base=struct.unpack_from('>II',data,ph+4)
            offset=start+entry-base
        for word in words:
            buf=bytearray(data)
            struct.pack_into('>I',buf,offset,word)
            src.write_bytes(buf)
            result=subprocess.run([sys.executable,'-O',str(root/script),str(src),str(dest)],
                                  capture_output=True,text=True)
            if not result.returncode or 'ValueError' not in result.stderr:
                raise RuntimeError(f'{name} instruction {word:#010x} failed rejection check')
print('Passed seven unsupported instruction and branch-target checks')
