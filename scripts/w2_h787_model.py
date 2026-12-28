#!/usr/bin/env python3
"""Self-generated source-level model; no product/DAW/temporary runtime path touched."""
import csv,json,sys,pathlib,bisect,collections
root=pathlib.Path(sys.argv[1]);out=pathlib.Path(sys.argv[2])
def base(row):
 label=row['hostName'].strip()
 if row['position']>=0:label+=(' / ' if label else '')+'FX '+str(row['position']+1)
 name=row['name'].strip() if row['name'] is not None else ''
 if name and name!=row['hostName'].strip():label+=(' / ' if label else '')+name
 return label or 'Unnamed candidate'
def label_old(rows,row,stats):
 raw=base(row);num=0;equal=0
 for other in rows:
  stats['old_base']+=1
  if base(other).casefold()==raw.casefold():
   equal+=1
   if other['id']==row['id']:num=equal
 numbered=equal>1 and num>0
 lbl=raw+(' (#'+str(num)+')' if numbered else '')
 full=lbl+' / ID '+row['id'] if row['id'] else lbl
 id=row['id']
 if numbered or not row['hostName'].strip() or row['position']<0:
  length=min(8,len(id))
  while length<len(id):
   collision=False
   for other in rows:
    stats['old_prefix']+=1
    if other['id']!=id and other['id'].startswith(id[:length]):
     collision=True;break
   if not collision:break
   length+=1
  if id:lbl+=' / ID '+id[:length]
 return lbl,full
def index_labels(rows,stats):
 groups={};ids=sorted({r['id'] for r in rows});short={}
 for r in rows:
  stats['new_base']+=1
  group=groups.setdefault(base(r).casefold(),[0,{}]);group[0]+=1;group[1][r['id']]=group[0]
 for i,id in enumerate(ids):
  length=min(8,len(id));prev=ids[i-1] if i else None;nxt=ids[i+1] if i+1<len(ids) else None
  while length<len(id):
   stats['new_neighbor']+=int(prev is not None)+int(nxt is not None)
   if not ((prev and prev.startswith(id[:length])) or (nxt and nxt.startswith(id[:length]))):break
   length+=1
  short[id]=length
 def get(r):
  raw=base(r);stats['new_base']+=1
  equal,nums=groups[raw.casefold()];num=nums.get(r['id'],0);numbered=equal>1 and num>0
  lbl=raw+(' (#'+str(num)+')' if numbered else '')
  full=lbl+' / ID '+r['id'] if r['id'] else lbl
  if (numbered or not r['hostName'].strip() or r['position']<0) and r['id']:lbl+=' / ID '+r['id'][:short[r['id']]]
  return lbl,full
 return get
def claim_old(r,claims,stats):
 for c in claims:
  stats['old_claim']+=1
  if c['post']!='own' and (c['id'] is not None and c['id']==r['id'] or c['id'] is None and c['name'] is not None and r['name'] and c['name']==r['name']):return True
 return False
def host_old(r,names,stats):
 hits=[]
 for x in names:
  stats['old_host']+=1
  if x['id']==r['id']:hits.append(x)
 if len(hits)==1:return hits[0]['name'],hits[0]['position']
 return '',-1
def model(n,mode):
 # current lease and fresh legacy are visible; known other DAW excluded; closed owner rejected
 rows=[];names=[];claims=[]
 for i in range(n):
  id=f'PRE{i:05d}-SELF' if mode!=1 else f'SAME0000-{i:04d}-SELF'
  name=f'音{i:02d}' if mode!=1 else '同名'
  r={'id':id,'name':name,'hostName':'','position':-1,'host':100 if mode!=3 or i<n//2 else 200,'owner':'live','age':0}
  if mode==2:
   if i%4==0:r['owner']='crashed'
   if i%4==1:r['age']=60
   if i%4==2:r['owner']='legacy';r['age']=31
  rows.append(r)
  names.append({'id':id,'name':'Track '+str(i if mode!=1 else 0),'position':i if mode!=1 else 0})
  if mode==1 and i%2==0:names.append({'id':id,'name':'Duplicate track','position':9})
  claims.append({'post':'own' if i==0 else f'POST{i:02d}','id':id if mode!=1 or i%2==0 else None,'name':name if mode==1 else None})
 # others/uncertain legacy are explicitly separated, no claim mutation
 visible=[r for r in rows if r['host']==100 and (r['owner']=='live' or r['owner']=='legacy' and r['age']<=30)]
 raw_claims=[c for c,r in zip(claims,rows) if r['host']==100 and r['owner']!='crashed']
 # Exact known-host, visible PRE claim projection; ambiguous legacy names do not
 # appear in the current owner FFI. Separately exercise raw legacy DTO fallback.
 ids={r['id'] for r in visible}
 names_seen=collections.Counter(r['name'] for r in visible)
 claims=[]
 for c in raw_claims:
  if c['id'] is not None and c['id'] in ids:claims.append(c)
  elif c['id'] is None and names_seen[c['name']]==1:
   only=next(r for r in visible if r['name']==c['name'])
   claims.append(dict(post=c['post'],id=only['id'],name=c['name']))
 stats=collections.Counter();host_index={}
 for h in names:
  stats['new_host_build']+=1
  host_index[h['id']]=None if h['id'] in host_index else h
 for r in visible:
  old=host_old(r,names,stats);stats['new_host_lookup']+=1;h=host_index.get(r['id'])
  new=(h['name'],h['position']) if h is not None else ('',-1)
  assert old==new
  r['hostName'],r['position']=new
 visible.sort(key=lambda r:(not bool(r['hostName']),r['hostName'].casefold(),r['position']<0,r['position'] if r['position']>=0 else 0,(r['name'] or '').casefold(),r['id']))
 idx=index_labels(visible,stats)
 ix_ids={c['id'] for c in claims if c['post']!='own' and c['id'] is not None}
 ix_names={c['name'] for c in claims if c['post']!='own' and c['id'] is None and c['name'] is not None}
 outputs=[];available=[]
 for r in visible:
  old=label_old(visible,r,stats);new=idx(r);assert old==new,(n,mode,r,old,new)
  o=bool(claim_old(r,claims,stats));stats['new_claim_lookup']+=1
  v=r['id'] in ix_ids or bool(r['name'] and r['name'] in ix_names)
  assert o==v
  outputs.append(r['id']+'='+new[0]+(' [occupied]' if v else ' [free]'))
  if not v:available.append(r['id'])
 # Raw legacy DTO fallback equivalence, even though current Rust may refuse the ambiguous name.
 raw_ids={c['id'] for c in raw_claims if c['post']!='own' and c['id'] is not None}
 raw_names={c['name'] for c in raw_claims if c['post']!='own' and c['id'] is None and c['name'] is not None}
 for r in visible:assert bool(claim_old(r,raw_claims,collections.Counter()))==(r['id'] in raw_ids or bool(r['name'] and r['name'] in raw_names))
 # Rust membership: exact ID outranks name; row-count uniqueness, not distinct IDs
 counts=collections.Counter(r['name'] for r in visible if r['name'] is not None)
 ids={r['id'] for r in visible}
 for c in raw_claims:
  old=(any(r['id']==c['id'] for r in visible) if c['id'] is not None else sum(r['name']==c['name'] for r in visible)==1 if c['name'] is not None else False)
  new=(c['id'] in ids if c['id'] is not None else counts[c['name']]==1 if c['name'] is not None else False)
  assert old==new
 return [n,mode,['same host unique','same name/duplicate track evidence','live stale + crash + old legacy','two independent DAW hosts'][mode],len(visible),len(available),'no automatic select: legacy scope makes preview incomplete' if any(r['owner']=='legacy' for r in rows) else 'only one available in complete preview; commit recheck still required' if len(available)==1 else 'no automatic select',' / '.join(outputs),*map(lambda k:stats[k],['old_base','old_prefix','old_claim','old_host','new_base','new_neighbor','new_claim_lookup','new_host_build','new_host_lookup']),'expected same-host fully defined model; current FFI resolved exact owner projection; raw legacy DTO fallback tested separately; native and actual preview guards separate']
def write(name,header,rows):
 with (out/name).open('w',newline='') as f:
  w=csv.writer(f,delimiter='\t',lineterminator='\n');w.writerow(header);w.writerows(rows)
write('H787-scenes.tsv',['pairs','scene','condition','visible','free','auto advisory','expected exact row labels/order','old_label_comparisons','old_prefix_checks','old_claim_checks','old_host_checks','new_base_build_lookup','new_neighbor_checks','new_claim_lookup','new_host_build','new_host_lookup','evidence'],[model(n,m) for n in (2,8,32) for m in range(4)])
# Adversarial synthetic identity cases: a short distinct ID is a prefix of a long
# one, same full identity may appear as a duplicate row (same or different label),
# and case-sensitive opaque identity must not alias case-insensitive menu names.
import random
rng=random.Random(787)
for case in range(512):
 n=2+case%31
 pool=['ABCDEFGH','abcdefgh','abcdefghA','abcdefghB','abcdefghAA','abcdefghAAX','sameID00','sameID00']
 rows=[{'id':rng.choice(pool) if i%3 else 'TEST%04d-%03d'%(case,i),'name':rng.choice(['Kick','KICK','音','',None]),'hostName':rng.choice(['Track','TRACK','']), 'position':rng.choice([-1,0,1])} for i in range(n)]
 stats=collections.Counter();get=index_labels(rows,stats)
 for row in rows:assert label_old(rows,row,stats)==get(row),(case,row)
print('512 seeded mixed identity/labels sets: same row/full-detail outputs')
# Sizes: stopped minimal schema only; not actual active product payload, no filesystem allocation claim.
caps=(2048,2048,16384,4096,196608,4096,2048)
mapping=sum((4+x+63)//64*64 for x in caps)
mac_payload=sum(caps)-196608+262144
attack_worst=92+1200*12+600*24+240*460+4+240*(20+8+8+8+20+2*(96+64))+(160+240*(48+20))
assert attack_worst<=262144 and attack_worst>196608
def payload(n):
 b=0
 for i in range(n):
  pre=dict(v=2,role='PRE',instance_id=f'PRE{i:05d}-SELF',name=f'音{i:02d}',daw_session_id='TEST-ONLY',host_process_id=100,watch_owner_id='0'*36,signal_state='inactive',t='2026-12-24T00:00:00.000Z')
  post=dict(v=2,role='POST',instance_id=f'POST{i:05d}-SELF',daw_session_id='TEST-ONLY',host_process_id=100,watch_owner_id='1'*36,signal_state='inactive',t='2026-12-24T00:00:00.000Z',pair_pre_name=pre['name'],paired_pre_instance_id=pre['instance_id'],pair_claimed_at=1)
  b+=sum(len(json.dumps(x,ensure_ascii=False,separators=(',',':')).encode()) for x in (pre,post))
 return b
rows=[]
for n in (2,8,32):
 rows.append([n,2*n,payload(n),payload(n)*10,mapping,n*mapping,2*n*mapping,sum(caps),n*mac_payload,3*n,6*n,3*n*n,6*n*n,20*n,min(n,12),min(n,12),60*n,60*n,30*n,2*n,attack_worst,196608,'normal same-host menu only; 2 PRE role reads + 1 POST role read; fallback extra POST inventory possible; per second role JSON max nominal; optional exact analysis active 30Hz conditions, no native or measured syscall rates; red Attack encoder worst exceeds Windows slot'])
write('H787-work.tsv',['pairs','role files','minimal synthetic JSON bytes','nominal synthetic bytes/sec 10Hz','win mapping bytes per endpoint','N endpoint bytes','2N endpoint bytes if all roles allocate','win slot payload capacity','Mac decoder maximum N endpoint payload envelope not physical allocation','one menu successful role JSON reads normal','one menu role file attempts normal','N menus simultaneous successful reads','N menus simultaneous file attempts','role JSON writes/sec nominal <=','record liveness metadata reads/sec nominal <= (conditional)','record simultaneous slots reserved bound','active analysis worker nominal ticks/sec both roles','one request + selected snapshot nominal reads/sec','extra Perceptual ready nominal read/sec','request renew nominal/sec','Attack encoder worst bytes incl observation','Windows Attack slot capacity bytes','limits'],rows)
print('12/12 source-model scenes exact labels/claims/host/membership equivalent; Windows repr(C align64) per endpoint',mapping,'bytes; Mac actual native and shared-memory reads unmeasured')
