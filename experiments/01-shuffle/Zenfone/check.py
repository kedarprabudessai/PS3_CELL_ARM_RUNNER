import os,sys,subprocess as sp,struct,statistics,pathlib,secrets
os.chdir(pathlib.Path(__file__).resolve().parent)
def run(*args):
    return sp.check_output(args,timeout=30)
def report(cmd,n):
    rows=[]
    for i in range(n):
        buf=run(*cmd)
        if len(buf)!=48: sys.exit('No valid timing packet. Check device permissions and architecture.')
        vals=struct.unpack('<6q',buf)
        t=[a*10**9+b for a,b in zip(vals[::2],vals[1::2])]
        if not t[2]>t[1]>t[0]: sys.exit('Invalid clock readings')
        rows.append([(b-a)/2**24 for a,b in zip(t,t[1:])])
        print('PASS 4096 vectors per path. Bounded %.2f, general %.2f ns/vector'%tuple(rows[-1]))
    print('Median (ns/vector): bounded %.2f, general %.2f'%tuple(map(statistics.median,zip(*rows))))
if '--simulate' in sys.argv:
    print('QEMU harness check only. Disregard simulated timings.')
    report(['qemu-aarch64','-cpu','cortex-a53','./cell-test'],1)
else:
    devices=[s.split()[0] for s in run('adb','devices').decode().splitlines()[1:] if s.endswith('\tdevice')]
    if len(devices)!=1: sys.exit('Connect exactly one authorized phone via USB debugging.')
    adb=['adb','-s',devices[0]]
    def prop(k):return run(*adb,'shell','getprop',k).decode().strip()
    print(prop('ro.product.model'),prop('ro.build.version.release'),prop('ro.product.cpu.abilist'))
    if 'arm64-v8a' not in prop('ro.product.cpu.abilist'): sys.exit('64-bit Android userspace not confirmed.')
    if input('Run temporary CPU test on this device? [y/N] ').lower()!='y': sys.exit()
    path='/data/local/tmp/cell-'+secrets.token_hex(8)
    try:
        run(*adb,'push','cell-test',path)
        run(*adb,'shell','chmod','700',path)
        report(adb+['exec-out',path],5)
    finally:
        run(*adb,'shell','rm','-f',path)
