import csv,statistics as st
a=list(csv.DictReader(open('runs.csv')))
assert len(a)==90 and '# verified' in open('log.txt').read()
with open('summary.csv','w') as f:
 w=csv.writer(f);w.writerow(['rounds','engine','median_input_ms','median_execution_ms','median_output_ms','median_gpu_timestamp_ms','median_total_ms','min_total_ms','max_total_ms'])
 for n in ['8','32','128']:
  for k in ['interp','arm1','arm6','gpu','ring6']:
   rows=[r for r in a if r['rounds']==n and r['engine']==k and r['rep']!='0']
   assert sorted(r['rep'] for r in rows)==list('12345')
   def vals(key):return [int(r[key])/1e6 for r in rows]
   t=vals('total_ns')
   w.writerow([n,k]+[round(v,3) for v in [*[st.median(vals(x)) for x in ['in_ns','execute_ns','out_ns','gpu_ns','total_ns']],min(t),max(t)]])
