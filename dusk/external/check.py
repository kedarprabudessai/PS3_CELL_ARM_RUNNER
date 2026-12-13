import csv,lzma,statistics,struct,sys
from pathlib import Path

def digest(data):
    h=14695981039346656037
    for (w,) in struct.iter_unpack('<I',data):
        h=((h^w)*1099511628211)&0xffffffffffffffff
    return h
gold=[]
with lzma.open('../tide/zenfone.xz') as f:
    for mode in range(2):
        for phase in range(120):
            gold.append((digest(f.read(181464)),digest(f.read(960*540*4)) if phase%30==0 else 0))
        f.read(9600)
folder=Path(sys.argv[1] if len(sys.argv)>1 else 'results')
runs=[('compare',4),('stress',20)]
if (folder/'startup.csv').exists():runs.append(('startup',4))
for kind,count in runs:
    with (folder/(kind+'.csv')).open() as f: rows=list(csv.reader(f))
    if len(rows)!=count*240: raise ValueError('frame count')
    samples={i:[] for i in [1,2,3,6]}
    for index,row in enumerate(rows):
        block,n,j,mid,end=map(int,row[:5])
        if (block,j)!=divmod(index,240) or n!=[1,2,3,6][(block+block//4)%4] or not 0<mid<=end:
            raise ValueError(row)
        expected,img=gold[j]
        if kind=='stress' and j%30: expected=0
        if tuple(int(x,16) for x in row[5:])!=(expected,img):raise ValueError((row,hex(expected),hex(img)))
        samples[n].append(end/1e6)
    print(kind,'workers, median ms, p95 ms, frames over 16.67ms')
    for n,v in samples.items():
        print(n,round(statistics.median(v),3),round(sorted(v)[len(v)*95//100-1],3),sum(x>1000/60 for x in v))
if (folder/'bench.csv').exists():
    with (folder/'bench.csv').open() as f: rows=list(csv.reader(f))
    if len(rows)!=1920:raise ValueError("incomplete benchmark")
    for index,row in enumerate(rows):
        block,n,j,mid,end=map(int,row[:5])
        if (block,j)!=divmod(index,240) or n!=1 or not 0<mid<=end:raise ValueError(row)
        if tuple(int(x,16) for x in row[5:])!=gold[j]:raise ValueError(row)
    for fast in (False,True):
        part=[r for r in rows if (int(r[0])%4 in (1,2))==fast]
        print("cached" if fast else "interpreter","median tick and render ms",
              *(round(statistics.median(int(r[k]) for r in part)/1e6,3) for k in (3,4)))
