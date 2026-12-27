"""Never skip missing partitions. Exact expected TSV identities, all bad sorted."""
import csv,math,sys
from pathlib import Path
root=Path(sys.argv[1])
expected=list(csv.DictReader(open(Path(__file__).with_name('correlated.tsv')),delimiter='\t'))
keys=('rate','recipe','level','noise','metric','truth','tolerance','state','phase','take')
def key(row):return tuple(row[k] for k in keys)
want={key(r):r for r in expected}; assert len(want)==len(expected)
actual={}; duplicate=[]; extras=[]
for p in sorted(root.glob('*-1.tsv')):
 for r in csv.DictReader(open(p),delimiter='\t'):
  k=key(r)
  if k in actual: duplicate.append(k)
  if k not in want: extras.append(k)
  actual[k]=r
missing=set(want)-actual.keys()
bad=[r for r in actual.values() if r['pass']!='PASS']
for k in sorted(missing):print('MISSING',*k,sep='\t')
for k in duplicate:print('DUPLICATE',*k,sep='\t')
for k in extras:print('EXTRA',*k,sep='\t')
for r in bad:print('FAIL',*[r[k] for k in keys],r['actual_state'],sep='\t')
for p in sorted(root.glob('*-1.tsv')):
 q=p.with_name(p.name.replace('-1.tsv','-2.tsv'))
 if not q.exists() or p.read_bytes()!=q.read_bytes():print('BIT_MISMATCH',p.name);missing.add((p.name,))
print(f'expected={len(want)} actual={len(actual)} missing_or_bit={len(missing)} failures={len(bad)} duplicate={len(duplicate)} extra={len(extras)}',file=sys.stderr)
raise SystemExit(bool(missing or bad or duplicate or extras))
