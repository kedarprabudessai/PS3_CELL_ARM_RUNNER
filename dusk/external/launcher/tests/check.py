"""Exercise the Android-independent importer on the host with generated inputs."""
from pathlib import Path
import hashlib, struct, subprocess, tempfile, zipfile
src=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as root:
    d=Path(root)
    subprocess.run(['javac','-d',root,src/'GuestFile.java',src/'tests/ImportCheck.java'],check=True)
    good=bytearray(128)
    good[:6]=b'\x7fELF\x02\x02'
    good[18:20]=b'\x00\x15'
    checksum='OK '+hashlib.sha256(good).hexdigest()
    image=bytearray(22*2048)
    def record(sector,size,name):
        b=bytearray(33+len(name))
        b[0]=len(b)
        struct.pack_into('<I',b,2,sector)
        struct.pack_into('<I',b,10,size)
        b[32]=len(name)
        b[33:]=name
        return b
    def write(pos,data):
        image[pos:pos+len(data)]=data
    write(32768,b'\x01CD001\x01')
    write(32768+128,b'\0\x08')
    write(32768+156,record(18,2048,b'\x00'))
    write(18*2048,record(19,2048,b'PS3_GAME'))
    write(19*2048,record(20,2048,b'USRDIR'))
    write(20*2048,record(21,len(good),b'EBOOT.BIN;1'))
    write(21*2048,good)
    examples={'sample.elf':good,'game.iso':image,'truncated.iso':image[:-2048],
              'bad.elf':b'\x7fELF'+bytes(128),'game.pkg':b'\x7fPKG',
              'firmware.pup':b'SCEU','junk':b'hello','short.self':b'SCE\0'+bytes(60)}
    for filename,data in examples.items():
        (d/filename).write_bytes(data)
    for filename,entry,data in [('disc.zip','disc.iso',image),('program.zip','PS3_GAME/USRDIR/EBOOT.BIN',good),
                                ('nested.zip','../../sample.elf',good),('empty.zip','notes.txt',b'none')]:
        with zipfile.ZipFile(d/filename,'w',compression=zipfile.ZIP_DEFLATED) as z:
            z.writestr(entry,data)
    with (d/'oversize.elf').open('wb') as big:
        big.write(good)
        big.truncate(32*1024*1024)
    paths=sorted(f for f in d.iterdir() if f.is_file())
    results=subprocess.check_output(['java','-cp',root,'org.cellarmlab.player.ImportCheck',*paths],text=True).splitlines()
    assert len(paths)==len(results)
    for p,result in zip(paths,results):
        valid=p.name in {'sample.elf','game.iso','disc.zip','program.zip','nested.zip'}
        assert (result==checksum if valid else result.startswith('NO ')),(p,result)
    print('Passed',len(paths),'direct, ISO, ZIP, size and rejection checks')
