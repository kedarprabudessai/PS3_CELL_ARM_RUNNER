"""Run regression fixtures on the selected physical ARM device from dusk/."""
from pathlib import Path
import secrets
import subprocess
import sys
from check import check

def adb(*args):
    return subprocess.check_output(['adb','-s',sys.argv[1],*args],timeout=45)

def run(binary):
    remote='/data/local/tmp/cell-check-'+secrets.token_hex(8)
    try:
        adb('push','build/'+binary,remote)
        adb('shell','chmod','700',remote)
        return adb('exec-out',remote)
    finally:
        adb('shell','rm','-f',remote)
        adb('shell','test','!','-e',remote)

result=run('loader-test')
if not result.startswith(b'PASS:'):
    raise RuntimeError('Missing ARM loader result')
print(result.decode().strip())
data=run('diff-test')
check(data)
Path('build/device.bin').write_bytes(data)
result=run('channel-test')
if not result.startswith(b'PASS:'):
    raise RuntimeError('Missing channel test result')
print(result.decode().strip())
