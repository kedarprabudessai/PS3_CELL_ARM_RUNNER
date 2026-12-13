from pathlib import Path
import secrets, subprocess as sp, sys
adb=['adb','-s',sys.argv[1]]
path='/data/local/tmp/tide-'+secrets.token_hex(8)
try:
    sp.run(adb+['push','build/orbit',path],check=True)
    sp.run(adb+['shell','chmod','700',path],check=True)
    with open('build/run.bin','wb') as out:
        sp.run(adb+['exec-out',path],stdout=out,timeout=120,check=True)
finally:
    sp.run(adb+['shell','rm','-f',path],check=True)
print(Path('build/run.bin').stat().st_size)
