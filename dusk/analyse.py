import struct,csv,statistics as st,math,subprocess as sp,pathlib
from pathlib import Path
raw=Path('raw.bin').read_bytes()
assert raw.endswith(b'verified')
pos=0;world=Path('world.bin').read_bytes()
for i in range(3):
 fifo=raw[pos:pos+120992];pos+=120992
 assert struct.unpack_from('>6I',fifo)==(0x41d90,0xffffffff,0x41d94,240,0x41808,5)
 assert struct.unpack_from('>2I',fifo,len(fifo)-8)==(0x41808,0)
 tris=[]
 for layer in range(6):
  dx,dy=struct.unpack_from('>ff',world,98304+48*i*37+layer*8)
  for j in range(504):
   values=struct.unpack_from('>8f',world,layer*16384+16+j*32)
   x,y,z,w=values[:4];colors=values[4:]
   idx=24+40*(layer*504+j)
   assert fifo[idx:idx+40]==struct.pack('>I4fI4f',0x101c30,*colors,0x101c00,x+dx,y+dy,z,w)
   if j%3==0:tris.append([])
   tris[-1].append(((x+dx+1)*640,(y+dy+1)*360,colors))
 pixels=raw[pos:pos+1280*720*4];pos+=1280*720*4
 sp.run(['ffmpeg','-loglevel','error','-y','-f','rawvideo','-pix_fmt','rgba','-s','1280x720','-i','pipe:0','-frames:v','1',f'frame{i}.png'],input=pixels,check=True)
 tested=0;err=[]
 for yy in range(9,720,31):
  for xx in range(13,1280,37):
   for (ax,ay,a),(bx,by,b),(cx,cy,c) in reversed(tris):
    den=(by-cy)*(ax-cx)+(cx-bx)*(ay-cy)
    if abs(den)<1e-6:continue
    u=((by-cy)*(xx+.5-cx)+(cx-bx)*(yy+.5-cy))/den
    v=((cy-ay)*(xx+.5-cx)+(ax-cx)*(yy+.5-cy))/den
    t=1-u-v
    if min(u,v,t)<0:continue
    if min(u,v,t)<.01:break
    tested+=1
    e=max(abs(pixels[(yy*1280+xx)*4+k]-round(255*(a[k]*u+b[k]*v+c[k]*t))) for k in range(4))
    if e>2:err.append((xx,yy,e))
    break
 print('Frame',i,'FIFO exact, interior pixels',tested,'outliers',len(err),err[:3])
rows=list(struct.iter_unpack('<12Q',raw[pos:-8]))
with open('timings.csv','w') as f:
 w=csv.writer(f);w.writerow('group index phase rounds width serial ppe_start_ns spu_ns ppe_fifo_ns decode_ns vulkan_wait_ns total_ns'.split());w.writerows(rows)
with open('summary.csv','w') as f:
 w=csv.writer(f);w.writerow('group width rounds serial frames median_ms p95_ms percent_under_33ms spu_ms ppe_fifo_ms decode_ms vulkan_wait_ms'.split())
 for g in range(9):
  a=[r for r in rows if r[0]==g and (r[1]>=5 or g==8)]
  assert len(a)==60 or g==8
  def med(j):return round(st.median(r[j] for r in a)/1e6,3)
  tt=sorted(r[-1] for r in a)
  result=[g,a[0][4],a[0][3],a[0][5],len(a),med(-1),round(tt[math.ceil(.95*len(a))-1]/1e6,3),round(100*sum(t<=1e9/30 for t in tt)/len(tt),2),*[med(j) for j in [7,8,9,10]]]
  print(*result);w.writerow(result)
 print('sustained seconds',sum(tt)/1e9)
