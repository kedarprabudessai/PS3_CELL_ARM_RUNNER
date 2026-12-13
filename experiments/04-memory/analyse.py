import csv,statistics as st,collections
names={'00':'Integer','11':'Vertex','22':'Skinning','33':'Matrix','44':'Physics','55':'Collision','12':'Vertex+skin','45':'Physics+collision'}
out=open('summary.csv','w')
w=csv.writer(out);w.writerow(['pass','vectors','task','engine','n','median_ms','min_ms','max_ms','input_ms','execute_ms','output_ms','gpu_timestamp_ms'])
for p,folder in enumerate(['pass1/','pass2/',''],1):
 log=open(folder+'log.txt').read()
 assert '# verified' in log
 rows=list(csv.DictReader(open(folder+'runs.csv')))
 print(p,len(rows))
 picks={(int(s),a+b):m for line in log.splitlines() if line.startswith('# pick') for _,_,s,a,b,m in [line.split()]}
 groups=collections.defaultdict(lambda:collections.defaultdict(list))
 for r in rows[8:]:
  if 1<=int(r['rep'])<=10:groups[int(r['vectors']),r['first']+r['last']][r['engine']].append(r)
 hits=0;tot=base=six=best=0
 for key,g in groups.items():
  size,k=key
  vals={}
  for m,b in g.items():
   assert len(b)==10
   def med(col):return st.median(int(r[col])/1e6 for r in b)
   t=[int(r['total_ns'])/1e6 for r in b]
   w.writerow([p,size,names[k],m,len(b)]+[round(v,4) for v in [med('total_ns'),min(t),max(t),*map(med,['in_ns','execution_ns','out_ns','gpu_ns'])]])
   vals[m]=st.median(t[5:])
  pick=picks[key];win=min(['arm1','arm6','gpu']+(['gpu6copy'] if p>=2 else []),key=vals.get)
  hits+=pick==win;tot+=vals[pick];base+=vals['arm1'];six+=vals['arm6'];best+=vals[win]
  print(size,names[k],pick,win,' '.join(f'{m}={st.median(int(r["total_ns"]) for r in b)/1e6:.3f}' for m,b in g.items()))
 print('hits,selected,one,six,best',hits,tot,base,six,best)
