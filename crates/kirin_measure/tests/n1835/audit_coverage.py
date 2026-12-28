"""Coverage by exact oracle identity, not pass-looking subsets. Missing never pass."""
import csv,sys,collections
from pathlib import Path
scope,src,root=sys.argv[1:];root=Path(root)
keys={
 'correlated':'rate recipe level noise metric truth tolerance state phase take',
 'level':'rate fixture block second role metric unit expected state pcm_sha',
 'time':'rate case channel quantity unit value low high tolerance state condition',
 'stereo':'rate case hz context metric value unit state qualification',
 'distortion':'rate level recipe oversample family freq harmonic_or_metric unit dense_unaliased sampled_folded product_expected_semantics state',
}[scope].split()
def key(row):return tuple(row[k] for k in keys)
want=collections.Counter(key(r) for r in csv.DictReader(open(src),delimiter='\t'))
got=collections.Counter();state=collections.Counter();bad_bits=0
for p in sorted(root.glob('*-1.tsv')):
 q=p.with_name(p.name.replace('-1.tsv','-2.tsv'))
 bad_bits+=not q.exists() or q.read_bytes()!=p.read_bytes()
 for row in csv.DictReader(open(p),delimiter='\t'):
  got[key(row)]+=1;state[row.get('result',row.get('status',row.get('pass','UNRESOLVED')))]+=1
missing=want-got;extra=got-want
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow(['status','count',*keys])
for k,v in sorted(missing.items()):w.writerow(['MISSING',v,*k])
for k,v in sorted(extra.items()):w.writerow(['EXTRA_OR_DUPLICATE',v,*k])
print(f'{scope}: expected={want.total()} observed={got.total()} missing={missing.total()} extra={extra.total()} bit_mismatch={bad_bits} {dict(state)}',file=sys.stderr)
raise SystemExit(bool(missing or extra or bad_bits or any(k!='PASS' for k in state)))
