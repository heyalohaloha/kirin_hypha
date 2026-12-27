"""TEST ONLY real file-I/O model; not Rust/FFI/JUCE execution.
One stable same-host project, all exact current-owner claims, no cap retries.
"""
import collections,fcntl,json,pathlib,tempfile,time,uuid
class Scan:
    def __init__(self,root): self.root=root;self.c=collections.Counter()
    def read(self,p):
        self.c["open_attempts"]+=1
        try: body=p.read_bytes()
        except FileNotFoundError: return None
        self.c["reads"]+=1
        return json.loads(body)
    def live(self,p,obj):
        self.c["owner_checks"]+=1
        with (p.parent/(obj['owner']+'.lease')).open('r+b') as f:
            try: fcntl.flock(f,fcntl.LOCK_EX|fcntl.LOCK_NB)
            except BlockingIOError:return True
            fcntl.flock(f,fcntl.LOCK_UN)
        return False
    def role(self,role,once):
        rows=[]
        self.c['dir_lists']+=1
        for d in self.root.iterdir():
            p=d/(role+'.json')
            if once:
                self.c['metadata_probes']+=1
                try:p.stat()
                except FileNotFoundError:continue
            obj=self.read(p)
            if obj and self.live(p,obj): rows.append((p,obj))
        rows.sort(key=lambda pr:pr[1]['id'])
        if once:return [obj for _,obj in rows]
        result=[]
        for p,_ in rows:
            obj=self.read(p)
            if obj and self.live(p,obj):result.append(obj)
        return result
    def menu(self,n,once):
        standalone=self.role('pre',once)
        visible=self.role('pre',once)
        claims=self.role('post',once)
        if not once:self.role('post',False)
        expected=[]
        for claim in claims:
            pool=visible if once else self.role('pre',False)
            picked=next((p['id'] for p in pool if p['id']==claim['pre']),None)
            expected.append(picked)
        assert len(standalone)==len(claims)==n and all(expected)
        return expected
for n in (1,10,40,100):
    with tempfile.TemporaryDirectory(prefix='H752_TEST_ONLY_B_') as t:
        root=pathlib.Path(t); leases=[]
        for i in range(n):
            for role in ('pre','post'):
                d=root/f'{role}-{i:04}';d.mkdir()
                owner=str(uuid.uuid4())
                lock=(d/(owner+'.lease')).open('w+b');fcntl.flock(lock,fcntl.LOCK_EX);leases.append(lock)
                obj=dict(id=f'{role}-{i:04}',owner=owner,pre=f'pre-{i:04}',name='same')
                (d/(role+'.json')).write_text(json.dumps(obj))
        outcomes=[]
        for once in (False,True):
            scan=Scan(root);start=time.perf_counter()
            ids=scan.menu(n,once); elapsed=(time.perf_counter()-start)*1000
            assert scan.c['reads']==(3*n if once else 2*n*(n+4))
            assert scan.c['owner_checks']==scan.c['reads']
            if once:assert scan.c['open_attempts']==3*n
            outcomes.append(ids)
            print(json.dumps(dict(n=n,once=once,**scan.c,ms=round(elapsed,3))),flush=True)
        assert outcomes[0]==outcomes[1]
        for f in leases:f.close()
# Same stable ordered inventory and fresh click, explicit same-host rule only.
# The Rust native fixture has the full original scope predicate; it has not run here.
rows=[('a','p1','same',1),('b','p1','same',1),('a','p2','same',1),
      ('other-song','p2','same',1),('foreign','p3','same',2)]
visible=lambda r:r[3]==1
def old(rows,id):return next((r for r in list(filter(visible,rows)) if r[0]==id),None)
def new(rows,id):return next((r for r in rows if r[0]==id and visible(r)),None)
for scene,id in [('same name','b'),('duplicate exact ID','a'),('removed','removed'),
                 ('other song same host','other-song'),('other DAW','foreign')]:
    assert old(rows,id)==new(rows,id)
    print(json.dumps(dict(scene=scene,old=old(rows,id),new=new(rows,id))),flush=True)
fresh=[r for r in rows if r[0]!='b']; assert new(fresh,'b') is None
# Legacy name-only same-project Arm lookup preserves freshness assumption and
# uniqueness, but old scans discover/read/filter/read each named claim. A fixed
# model snapshot represents fresh observations; native timestamp/scope tests are separate.
def legacy_resolve(scan,name):
    paths=[]
    scan.c['dir_lists']+=1
    for d in scan.root.iterdir():
        p=d/'pre.json';scan.c['metadata_probes']+=1
        try:p.stat()
        except FileNotFoundError:continue
        obj=scan.read(p)
        if obj and scan.live(p,obj):paths.append(p)
    scan.c['dir_lists']+=1
    named=[]
    for d in scan.root.iterdir():
        p=d/'pre.json';obj=scan.read(p)
        if obj and scan.live(p,obj) and obj['name']==name:named.append(p)
    rows=[scan.read(p) for p in named]
    return rows[0]['id'] if len(rows)==1 else None
for n in (1,10,40,100):
  for same in (False,True):
    with tempfile.TemporaryDirectory(prefix='H752_TEST_ONLY_B_LEGACY_') as t:
      root=pathlib.Path(t);leases=[]
      for i in range(n):
        for role in ('pre','post'):
          d=root/f'{role}-{i:04}';d.mkdir();owner=str(uuid.uuid4())
          lock=(d/(owner+'.lease')).open('w+b');fcntl.flock(lock,fcntl.LOCK_EX);leases.append(lock)
          obj=dict(id=f'{role}-{i:04}',owner=owner,pre='',name='same' if same else f'track-{i:04}')
          (d/(role+'.json')).write_text(json.dumps(obj))
      outcomes=[]
      for once in (False,True):
        scan=Scan(root);start=time.perf_counter()
        standalone=scan.role('pre',once); visible=scan.role('pre',once); claims=scan.role('post',once)
        if once:
          def resolve(name):
            named=[r['id'] for r in visible if r['name']==name]
            return named[0] if len(named)==1 else None
        else:
          scan.role('post',False)
          resolve=lambda name:legacy_resolve(scan,name)
        ids=[resolve(c['name']) for c in claims]; elapsed=(time.perf_counter()-start)*1000
        k=n if same else 1
        assert scan.c['reads']==(3*n if once else 8*n+n*(2*n+k))
        if once:assert scan.c['open_attempts']==scan.c['owner_checks']==3*n
        outcomes.append(ids)
        print(json.dumps(dict(n=n,legacy=True,same_name=same,once=once,resolved=sum(x is not None for x in ids),**scan.c,ms=round(elapsed,3))),flush=True)
      assert outcomes[0]==outcomes[1]
      for f in leases:f.close()
