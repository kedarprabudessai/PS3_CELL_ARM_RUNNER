import subprocess as sp,struct,statistics as st,csv,math,hashlib
from pathlib import Path
import lzma
raw=Path("scaling.bin").read_bytes() if Path("scaling.bin").exists() else lzma.open("scaling.bin.xz").read()
assert raw.endswith(b'verified')
n=640*360*4
assert len(raw)==120*n+544*96+8
hashes=[hashlib.sha256(raw[i*n:i*n+n]).hexdigest() for i in range(120)]
print('Distinct rendered frames:',len(set(hashes)))
Path('frames.sha256').write_text('\n'.join(hashes)+'\n')
rows=list(struct.iter_unpack('<12Q',raw[n*120:-8]))
with open('scaling.csv','w') as f:
 w=csv.writer(f);w.writerow('group index phase rounds width workers ppe_start_ns spu_ns ppe_fifo_ns decode_ns vulkan_wait_ns total_ns'.split());w.writerows(rows)
with open('workers.csv','w') as f:
 w=csv.writer(f);w.writerow('rounds workers median_ms p95_ms maximum_ms under_33.33ms out_of spu_ms vulkan_ms'.split())
 for load in [1,32,128,512]:
  for workers in [1,2,3,6]:
   a=[r for r in rows if r[3]==load and r[5]==workers and r[1]>=2]
   assert len(a)==32
   tt=sorted(r[-1] for r in a)
   def median(i):return round(st.median(r[i] for r in a)/1e6,3)
   result=[load,workers,median(-1),round(tt[30]/1e6,3),round(tt[-1]/1e6,3),sum(t<=1e9/30 for t in tt),len(a),median(7),median(10)]
   w.writerow(result);print(*result)
sp.run(['ffmpeg','-loglevel','error','-y','-f','rawvideo','-pix_fmt','rgba','-s','640x360','-framerate','30','-i','pipe:0','-c:v','libx264','-crf','14','-pix_fmt','yuv420p','-movflags','+faststart','Zenfone.mp4'],input=raw[:120*n],check=True)
