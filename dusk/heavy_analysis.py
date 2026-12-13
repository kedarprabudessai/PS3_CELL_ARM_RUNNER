import struct,statistics as st,csv,math
from pathlib import Path
raw=Path('heavy.bin').read_bytes()
assert raw.endswith(b'verified') and len(raw)<2000000
rows=list(struct.iter_unpack('<12Q',raw[:-8]))
assert len(rows)%36==0 and all(r[3]==512 and r[4]==1280 for r in rows)
with open('heavy.csv','w') as f:
 w=csv.writer(f);w.writerow('group index phase rounds width workers ppe_start_ns spu_ns ppe_fifo_ns decode_ns vulkan_wait_ns total_ns'.split());w.writerows(rows)
with open('heavy-summary.csv','w') as f:
 w=csv.writer(f);w.writerow('workers frames median_ms p95_ms p99_ms max_ms over_33.33_ms first_100_median last_100_median'.split())
 for j in (2,3,6):
  t=[r[-1]/1e6 for r in rows if r[5]==j]
  assert len(t)==len(rows)//3
  q=sorted(t);v=[j,len(t),st.median(t),q[math.ceil(.95*len(t))-1],q[math.ceil(.99*len(t))-1],max(t),sum(x>1000/30 for x in t),st.median(t[:100]),st.median(t[-100:])]
  v=[round(x,3) for x in v];print(*v);w.writerow(v)
print('timed seconds',sum(r[-1] for r in rows)*1e-9)
