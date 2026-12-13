"""Check ELF translation with the two known guests and malformed inputs."""
import pathlib
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parents[1]
guest = (root/'tests/offset.elf').read_bytes()
with tempfile.TemporaryDirectory() as tmp:
    src = pathlib.Path(tmp)/'guest.elf'
    dest = pathlib.Path(tmp)/'guest.h'
    def translate(data, valid):
        src.write_bytes(data)
        run = subprocess.run([sys.executable, '-O', str(root/'ppe.py'), str(src), str(dest)],
                             capture_output=True, text=True)
        if valid:
            if run.returncode or 'goto p81928;' not in dest.read_text():
                raise AssertionError(run.stderr or 'wrong entry')
        elif not run.returncode or 'ValueError' not in run.stderr:
            raise AssertionError('expected explicit ELF rejection: '+run.stderr)

    translate(guest, True)
    swapped = bytearray(guest)
    swapped[64:176] = guest[120:176]+guest[64:120]
    translate(swapped, True)
    for length in [0,63,175,0x2003]:
        translate(guest[:length], False)
    for at in [0,4,5,19,24,31,32,55,72,104,136,152,175]:
        b = bytearray(guest)
        b[at] ^= 255
        translate(b, False)
    for at,v in [(28,0x30000),(140,0x14000)]:
        b = bytearray(guest)
        b[at:at+4] = v.to_bytes(4,'big')
        translate(b, False)
print('Passed relocated entry, reversed segment order and 19 malformed ELF inputs')
