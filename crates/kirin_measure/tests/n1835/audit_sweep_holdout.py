import collections,csv,sys
from pathlib import Path
kind,source,root=sys.argv[1:];root=Path(root)
def num(s):return format(float(s),'.10g')
def source_key(r):
 if kind=='quiet':return (r['rate'],r['scenario'],r['take'],r['id'],r['family'])
 if kind=='holdout':return (r['rate'],r['case'],r['phase'],r['level_shift_dB'],r['take'])
 return (r['rate'],r['recipe'],r['level'],num(r.get('actual_delay_samples','0')),num(r['freq']),r['harmonic'])
def result_key(r):
 if kind in ('holdout','quiet'):return source_key(r)
 return (r['rate'],r['recipe'],r['level'],num(r['delay']),num(r['freq']),r['harmonic'])
want=collections.Counter(source_key(r) for r in csv.DictReader(open(source),delimiter='\t') if not r.get('kind') or r['kind']==kind);got=collections.Counter();states=collections.Counter();bad_bits=0
for p in sorted(root.glob('*-1.tsv')):
 q=p.with_name(p.name.replace('-1.tsv','-2.tsv'));bad_bits+=not q.exists() or p.read_bytes()!=q.read_bytes()
 for r in csv.DictReader(open(p),delimiter='\t'):
  got[result_key(r)]+=1;states[r['status']]+=1
miss=want-got;extra=got-want
for k,v in sorted(miss.items()):print('MISSING',v,*k,sep='\t')
for k,v in sorted(extra.items()):print('EXTRA_OR_DUPLICATE',v,*k,sep='\t')
print(kind,want.total(),got.total(),miss.total(),extra.total(),bad_bits,dict(states),file=sys.stderr)
raise SystemExit(bool(miss or extra or bad_bits or any(k!='PASS' for k in states)))
