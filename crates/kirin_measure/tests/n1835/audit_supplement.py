"""Exact two-receipt identity audit for additional FOLD, independent LEVEL, detuned R4."""
import csv,sys,collections
from pathlib import Path
kind,source,root=sys.argv[1:];root=Path(root)
keys={'fold':('rate','level','recipe','frequency','order'),'level-independent':('rate','recipe','role','second','metric'),'detuned':('rate','case','frequency','harmonics','take')}[kind]
def identity(r):return tuple(r[k] for k in keys)
want=collections.Counter(identity(r) for r in csv.DictReader(open(source),delimiter='\t'));got=collections.Counter();states=collections.Counter();bit=0
for p in sorted(root.glob('*-1.tsv')):
 q=p.with_name(p.name.replace('-1.tsv','-2.tsv'))
 bit+=not q.exists() or p.read_bytes()!=q.read_bytes()
 for r in csv.DictReader(open(p),delimiter='\t'):
  got[identity(r)]+=1;states[r['status']]+=1
miss=want-got;extra=got-want
for k,v in sorted(miss.items()):print('MISSING',v,*k,sep='\t')
for k,v in sorted(extra.items()):print('EXTRA_OR_DUPLICATE',v,*k,sep='\t')
print(kind,want.total(),got.total(),miss.total(),extra.total(),bit,dict(states),file=sys.stderr)
raise SystemExit(bool(miss or extra or bit or any(k!='PASS' for k in states)))
