import csv,statistics as st
rows=[]
for m,i,k,s,e,c,cpu in list(csv.reader(open('samples.csv')))[1:]:
 rows.append((int(m),int(i),k,int(s),int(e),int(c),int(cpu)))
for m in [1,6]:
 print('Workers',m)
 for key in ['add','mul','fmla','bank2K','store256K']:
  a=[(e-s)/c for n,i,k,s,e,c,p in rows if n==m and key==k]
  print(key,len(a),round(st.median(a),3),'ns per vector')
 a=[[r for r in rows if r[0]==m and r[1]==i and r[2]=='mixed'] for i in range(m)]
 def rate(b):return sum(r[5] for r in b)*1000/(b[-1][4]-b[0][3])
 for b in a:print(b[0][1],round(rate(b),2),sorted(set(r[6] for r in b)))
 total=sum(r[5] for b in a for r in b)*1000/(max(b[-1][4] for b in a)-min(b[0][3] for b in a))
 if m==1:base=total
 print('Aggregate M vectors/s',round(total,2),'speedup',round(total/base,2))
 if m==6:
  x=sum(rate(b[:10]) for b in a);y=sum(rate(b[-10:]) for b in a)
  print('First/last ten samples per worker',round(x,2),round(y,2),round(100*(y/x-1),2),'%')
  print('Overlap (s)',(min(b[-1][4] for b in a)-max(b[0][3] for b in a))/1e9)
