from pathlib import Path
import csv,struct,statistics as st
b=Path('repeated.bin').read_bytes()
a=Path('scaling.bin').read_bytes()
size=120*640*360*4
assert len(a)==len(b) and a.endswith(b'verified') and b.endswith(b'verified')
print('All 120 frames identical across runs:',a[:size]==b[:size])
Path('repeat-timing.bin').write_bytes(b[size:])
rows=list(struct.iter_unpack('<12Q',b[size:-8]))
with open('repeat.csv','w') as f:
 w=csv.writer(f);w.writerow('group index phase rounds width workers ppe_start_ns spu_ns ppe_fifo_ns decode_ns vulkan_wait_ns total_ns'.split());w.writerows(rows)
 for j in [1,2,3,6]:print(j,st.median(r[-1]/1e6 for r in rows if r[5]==j and r[3]==512 and r[1]>=2))
