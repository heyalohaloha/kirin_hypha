import csv,math,sys
from pathlib import Path
root=Path(sys.argv[1]); rows=[]; bit_mismatches=[]
for p in sorted(root.rglob('*-1.tsv')):
 q=p.with_name(p.name.replace('-1.tsv','-2.tsv'))
 if not q.exists() or p.read_bytes()!=q.read_bytes():bit_mismatches.append(str(p))
 for n,r in enumerate(csv.DictReader(open(p),delimiter='\t'),2):
  state=r.get('result',r.get('status',r.get('pass','UNRESOLVED')))
  if state=='PASS':continue
  try:
   error=abs(float(r.get('actual',''))-float(r.get('expected',r.get('value',''))))
   if not math.isfinite(error):raise ValueError('nonfinite')
  except (ValueError,TypeError):error=None
  rows.append((error,p.name,n,state,r.get('metric',r.get('quantity','')),str(r.get('actual','')),str(r.get('expected',r.get('value','')))))
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n')
w.writerow('absolute_error file source_row state metric actual expected'.split())
for v in sorted(rows,key=lambda r:(r[0] is None,-(r[0] or 0),r[1],r[2])):w.writerow(v)
for p in bit_mismatches:w.writerow(['',p,'','BIT_MISMATCH','','',''])
print(f'failed_or_unresolved={len(rows)} bit_mismatch={len(bit_mismatches)}',file=sys.stderr)
raise SystemExit(bool(rows or bit_mismatches))
