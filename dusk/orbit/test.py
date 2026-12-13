from pathlib import Path
from hashlib import sha256
import lzma
import secrets
import subprocess as sp
import sys

offline = sys.argv[1] == "--offline"
if offline:
    data = lzma.decompress(Path("zenfone.xz").read_bytes())
else:
    adb = ['adb', '-s', sys.argv[1]]
    path = '/data/local/tmp/orbit-' + secrets.token_hex(8)
    try:
        sp.run(adb + ['push', 'build/orbit', path], check=True)
        sp.run(adb + ['shell', 'chmod', '700', path], check=True)
        data = sp.check_output(adb + ['exec-out', path], timeout=60)
    finally:
        sp.run(adb + ['shell', 'rm', '-f', path], check=True)
size = 960*540*4
frame_count = 7 + 16*2
if len(data) <= size*frame_count:
    sys.exit(repr(data[:200]) + ' incomplete frame stream')
frames = [data[i*size:(i+1)*size] for i in range(frame_count)]
trace = data[frame_count*size:]
import struct, math
if len(trace)!=434184 or trace[-8:]!=bytes.fromhex("0004180800000000"):
    sys.exit("unexpected trace size or termination")
for offset in range(16,len(trace)-8,60):
    for slot,method in enumerate((0x1c30,0x1c80,0x1c00)):
        header,*value=struct.unpack_from(">I4f",trace,offset+slot*20)
        if header!=0x100000+method or not all(map(math.isfinite,value)) or value[3]!=1:
            sys.exit(f"invalid vertex packet at {offset}")
red, green, blue, white, black = [bytes.fromhex(x+'ff') for x in
                                 ['ff0000','00ff00','0000ff','ffffff','000000']]
expected = (red*480+green*480)*270+(blue*480+white*480)*270
if frames[:3] != [expected,expected,black*(960*540)]:
    sys.exit('texture or depth mismatch '+str([x[:4] for x in frames[:3]]))
for i in range(3,frame_count,2):
    if frames[i] != frames[i+1]:
        diff = sum(a != b for a,b in zip(memoryview(frames[i]).cast('I'),
                                          memoryview(frames[i+1]).cast('I')))
        sys.exit(f'view {(i-3)//2}: {diff} mismatched pixels')
    if not offline and i in (3,5):
        Path(f'build/view{i}.rgba').write_bytes(frames[i])
if len(set(frames[3::2])) != 18:
    sys.exit('expected 18 distinct camera views')
print('18 distinct views, zero mismatched pixels')
changed = sum(a!=b for a,b in zip(frames[3][::4],frames[5][::4]))
if changed < 50000 or not trace.startswith(bytes.fromhex('00040a74000000010004180800000005')):
    sys.exit('camera or trace failed')
print('changed red pixels',changed,'trace bytes',len(trace))
result = ''.join(sha256(b).hexdigest()+'  '+name+'\n' for b,name in
                 zip(frames[:7]+[trace],['near','reverse','disabled','A','refA','B','refB','trace']))
result += ''.join(f'{sha256(b).hexdigest()}  sweep{i:02d}\n'
                  for i,b in enumerate(frames[7::2]))
print(result[:result.index('  trace')+7])
if not offline: Path('build/results.sha256').write_text(result)
if result != Path('golden.sha256').read_text():
    sys.exit('regression against Zenfone capture')
if not offline: Path("build/capture.xz").write_bytes(lzma.compress(data))
