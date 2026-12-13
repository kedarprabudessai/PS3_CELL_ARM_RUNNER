"""Temporarily install the lab APK on a dedicated unlocked device."""
import re
import subprocess as sp
import sys
import time

tide = '--tide' in sys.argv
package = 'org.cellarmlab.tide' if tide else 'org.cellarmlab.orbit'
def adb(*args):
    return sp.check_output(['adb','-s',sys.argv[1],*args],text=True,timeout=45).strip()

def ready():
    policy = adb('shell','dumpsys','window','policy')
    return 'mScreenOnFully=true' in policy and 'showing=false' in policy

def focused():
    return any(package in line and 'mCurrentFocus=' in line
               for line in adb('shell','dumpsys','window','windows').splitlines())

if package in adb('shell','pm','list','packages','-u',package):
    sys.exit('Package already present, refusing to overwrite')
display_only = '--display-only' in sys.argv
if not display_only and not ready():
    sys.exit('Unlock the phone before testing')
if 'Success' not in adb('install','build/orbit.apk'):
    sys.exit('Installation failed')
try:
    adb('shell','am','start','-W','-n',package+'/android.app.NativeActivity')
    time.sleep(4)
    pid=adb('shell','pidof',package)
    if not pid.isdigit() or not focused():
        sys.exit('Demo not focused, skipping touch')
    if not display_only and ready() and focused():
        adb('shell','input','tap','400','350')
    if tide and not display_only:
        time.sleep(3)
        if not ready() or not focused():
            sys.exit('Skipping button event without focus')
        adb('shell','input','gamepad','keyevent','96')
    time.sleep(5)
    logs=adb('logcat','-d','--pid='+pid,'-v','raw','Orbit16:I','*:S')
    print(logs)
    samples=[tuple(map(int,m)) for m in re.findall(r'swaps=(\d+) ms=(\d+) direction=(-?\d+)',logs)]
    if not samples or 'FAIL' in logs or samples[-1][1]<=0:
        sys.exit('No valid swap interval')
    if not display_only:
        direction = 1
        taps = verified = 0
        previous = None
        for line in logs.splitlines():
            touch = re.fullmatch(r'(?:touch|button A) frame=(\d+) direction=(-?\d+)',line)
            if touch:
                taps += 1
                direction *= -1
                if int(touch[2]) != direction:
                    sys.exit('Touch failed to reverse direction')
                previous = None
            swap = re.fullmatch(r'swaps=(\d+) ms=\d+ direction=(-?\d+) angle=(-?[\d.]+)',line)
            if swap:
                angle = float(swap[3])
                if int(swap[2]) != direction:
                    sys.exit('Unexpected direction during rendering')
                if previous is not None and taps:
                    if direction * (angle - previous) <= 0:
                        sys.exit('Camera movement inconsistent with touch')
                    verified += 1
                previous = angle
        if not taps or not verified:
            sys.exit('Need a tap followed by two uninterrupted frame samples')
        print('Reversals',taps,'verified post-touch motion intervals',verified)
        if tide:
            required=['touch frame=', 'button A frame=', 'guest mode=1 pitch=660', 'guest mode=0 pitch=440']
            if not all(token in logs for token in required) or logs.count('PCM submitted=4800')<2:
                sys.exit('Missing guest input or PCM submission')
            reads = [int(x) for x in re.findall(r'audio frames read=(\d+)',logs)]
            if not reads or max(reads)<9600:
                sys.exit('Insufficient audio stream progress')
    n,ms,_=samples[-1]
    print('Successful swaps per second',round((n-1)*1000/ms,2))
    layers=adb('shell','dumpsys','SurfaceFlinger','--list').splitlines()
    layer=next(x for x in layers if x.startswith(package+"/android.app.NativeActivity#"))
    if not re.fullmatch(r'[a-zA-Z0-9_./ #:-]+',layer):
        sys.exit('Unexpected layer name')
    timings=adb('shell',"dumpsys SurfaceFlinger --latency '"+layer+"'")
    times=[int(s.split()[1]) for s in timings.splitlines()[1:] if len(s.split())==3 and 0<int(s.split()[1])<2**63-1]
    print('Compositor timestamps',len(set(times)))
    if len(set(times))<30:
        sys.exit('Insufficient compositor evidence')
    print('Last window presented fps',round((len(set(times))-1)*1e9/(max(times)-min(times)),2))
finally:
    print('Uninstall',adb('uninstall',package))
