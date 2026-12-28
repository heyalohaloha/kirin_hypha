"""Preserve R2 identity, update only three supervisor-selected metric meanings.
TP-based PSR, S startup zero pad, M/MAX_M down to -100. I stays unchanged
pending N1843 adjudication. All previous values retained in companion diff.
"""
import csv,sys,collections
r2,vendor,out,diff=sys.argv[1:]
v={ (r['rate'],r['recipe'],r['role'],r['second'],r['metric']):r for r in csv.DictReader(open(vendor),delimiter='\t')}
rows=list(csv.DictReader(open(r2),delimiter='\t'));names=rows[0].keys();o=csv.DictWriter(open(out,'w'),fieldnames=names,delimiter='\t',lineterminator='\n');o.writeheader()
d=csv.writer(open(diff,'w'),delimiter='\t',lineterminator='\n');d.writerow(['rate','fixture','block','second','role','metric','r2_expected','r3_expected','r2_state','r3_state','basis'])
counts=collections.Counter()
for r in rows:
 m=r['metric'];old=r.copy()
 if m in ('LUFS_S','LUFS_M','MAX_M','PSR'):
  t='PSR_CONTRACT3S' if m=='PSR' else m
  def value(role):
   vr=v[r['rate'],r['fixture'],role,r['second'],t]
   if role==r['role']:assert vr['pcm_sha']==r['pcm_sha']
   return float(vr['value']) if vr['value'] else None
  if r['role']=='DELTA':
   a,b=value('PRE'),value('POST');val=b-a if a is not None and b is not None else None
  else:val=value(r['role'])
  r['expected']='' if val is None else str(val);r['state']='independent expected' if val is not None else 'withhold'
  counts[m]+=1
  d.writerow([r[k] for k in ('rate','fixture','block','second','role','metric')]+[old['expected'],r['expected'],old['state'],r['state'],'3s matched4x true peak minus S' if m=='PSR' else '3s padded by silence' if m=='LUFS_S' else '400ms -100 floor; MAX 10ms steps'])
 o.writerow(r)
assert len(rows)==73872 and sum(counts.values())==15552
print(counts)
