"""Replay captured results in temporary folders. No ADB or compiler required."""
import lzma, pathlib, shutil, subprocess, sys, tempfile
P=pathlib.Path
root=P(__file__).resolve().parents[1]
def run(folder,script):
    return subprocess.check_output([sys.executable,script],cwd=folder,text=True)
def require(result,message):
    if not result: raise SystemExit(message)
require(__debug__,'Use Python without -O')
with tempfile.TemporaryDirectory() as tmp:
    d=P(tmp)/'dusk'
    shutil.copytree(root/'dusk',d)
    with lzma.open(d/'scaling.bin.xz') as src,(d/'scaling.bin').open('wb') as dst:
        shutil.copyfileobj(src,dst)
    for path,script in [('experiments/05-runtime','compare.py'),('experiments/06-recompiler','sustained_check.py')]:
        folder=P(tmp)/P(path).name
        shutil.copytree(root/path,folder)
        run(folder,script)
        print('Passed',path)
    print(run(d,'tests/test_elf.py').strip())
    print(run(d,'tests/test_decode.py').strip())
    run(d/"orbit","translate.py")
    subprocess.run([sys.executable,"test.py","--offline"],cwd=d/"orbit",check=True)
    print("Passed Orbit shader checks and captured graphics regression")
    run(d/"tide","assets.py")
    for script in ("check.py","test_disc.py"):
        print(run(d/"external",script).strip())
    subprocess.run([sys.executable,"check.py","--offline"],cwd=d/"tide",check=True)
    subprocess.run([sys.executable,'tests/check.py','tests/zenfone.bin'],cwd=d,check=True)
    for script in ['ppe.py','translate.py','analyse.py','scaling_analysis.py','heavy_analysis.py']:
        output=run(d,script)
        if script=='analyse.py':
            require(output.count('outliers 0 ')==3,'Pixel check failed')
        for line in output.splitlines():
            if line.startswith(('Frame ','Distinct ')):print(line)
    for name in ['ppe.h','blocks.h','frames.sha256','summary.csv','heavy-summary.csv','workers.csv']:
        require((d/name).read_bytes()==(root/'dusk'/name).read_bytes(),name+' differs from baseline')
    print('Passed guest regeneration, command streams, frames and timing summaries')
