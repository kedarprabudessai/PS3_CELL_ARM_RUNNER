import secrets, subprocess as sp, sys, time
from pathlib import Path

adb=['adb','-s',sys.argv[1]]
root='/data/local/tmp/guest18-'+secrets.token_hex(8)
def shell(cmd):
    return sp.check_output(adb+['shell',cmd],text=True,timeout=20)
def battery():
    status=shell('dumpsys battery')
    return next(int(x.split(':')[1])/10 for x in status.splitlines() if x.strip().startswith('temperature:'))
def push(path,name):
    sp.run(adb+['push',str(path),root+'/'+name],check=True)
shell('mkdir '+root)
try:
    push('build/runner','runner')
    shell('chmod 700 '+root+'/runner')
    push('build/tide.elf','guest')
    for name in sys.argv[2:]:
        if name not in ['compare','stress','bench']:raise ValueError(name)
        started=time.monotonic()
        with open('build/'+name+'.csv','w') as out,open('build/'+name+'-battery.csv','w') as log:
            with sp.Popen(adb+['shell',f'cd {root} && ./runner {name} < guest'],stdout=out) as process:
                while True:
                    temp=battery()
                    elapsed=time.monotonic()-started
                    print(round(elapsed,2),temp,sep=',',file=log,flush=True)
                    if temp>=40 or elapsed>150:
                        shell(f'for p in $(pidof runner); do [ "$(readlink /proc/$p/exe)" = "{root}/runner" ] && kill "$p"; done')
                        raise RuntimeError('stopped test')
                    try:
                        if process.wait(timeout=10):raise RuntimeError('device run failed')
                        break
                    except sp.TimeoutExpired:pass
        print(name,round(time.monotonic()-started,2),flush=True)
finally:
    shell(f'rm -f {root}/runner {root}/guest && rmdir {root}')
