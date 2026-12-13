"""Run the ARM loader regression with ADB. Use from dusk/ after sh tests/build.sh."""
import secrets
import subprocess
import sys

def adb(*args):
    return subprocess.check_output(['adb','-s',sys.argv[1],*args],timeout=45)

remote='/data/local/tmp/ppe-check-'+secrets.token_hex(8)
try:
    adb('push','build/loader-test',remote)
    adb('shell','chmod','700',remote)
    result=adb('shell',remote)
    if not result.startswith(b'PASS:'):
        raise RuntimeError('Missing ARM test result')
    print(result.decode().strip())
finally:
    adb('shell','rm','-f',remote)
    adb('shell','test','!','-e',remote)
