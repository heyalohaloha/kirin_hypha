"""N1863 independent oracle from 0345 nine written rules only.
No soundback source read. Rational audio time. Explicit unresolved ambiguities
are listed in companion report, not silently selected as product contract."""
from dataclasses import dataclass,field
from fractions import Fraction as F
import random,csv,sys,itertools,copy,collections
RATES=[44100,48000,88200,96000,176400,192000,384000]
@dataclass
class Interval:
 id:int;owner:int;start:int;tag:int=0;left:F=F(0);opened:F|None=None;busy:bool=True;local_only:bool=False;bridge:F|None=None;bridge_count:F=F(0)
@dataclass
class Post:
 born:int;seen:dict=field(default_factory=dict);remain:dict=field(default_factory=dict);skip:set=field(default_factory=set);first:bool=True;fade:F=F(0);clock:F=F(0)
@dataclass
class State:
 serial:int=0; posts:dict=field(default_factory=dict); intervals:list=field(default_factory=list);now:F=F(0)
def event(kind,p=0,n=480,r=48000,play=1,quiet=1,mute=0,end=-1,take=0,wall_ns=0,bridge=0):
 return kind,p,n,r,play,quiet,mute,end,take,wall_ns,bridge
def apply(s,e,broken=0):
 kind,p,n,r,play,quiet,mute,end,take,wall_ns,bridge=e
 if kind=="block" and n==0 and broken!=7:return "empty"
 s.now=max(s.now,F(wall_ns,10**9))
 r=r or 384000
 if kind=='create':
  if p in s.posts:return 'invalid'
  s.serial+=1;new=Post(s.serial,clock=s.now)
  if any(i.opened is not None and F(0)<=s.now-i.opened<=10 for i in s.intervals) and broken!=9:new.fade=F(1,50)
  s.posts[p]=new;return 'control'
 if kind=='drop':
  if p not in s.posts:return 'invalid'
  birth=s.posts[p].born;del s.posts[p]
  for i in s.intervals:
   if i.owner==birth:
    i.busy=False
    if i.tag==0 and broken!=8:i.tag=1
  return 'control'
 if kind=='prove':
  if not 0<=take<len(s.intervals):return 'invalid'
  i=s.intervals[take]
  if i.tag<2:i.tag=2;i.left=F(4)
  elif broken==2 and i.tag==4:i.tag=2;i.left=F(4)
  return 'control'
 if p not in s.posts:return 'invalid'
 a=s.posts[p]
 if kind.startswith('press'):
  for i in s.intervals:
   follows=i.owner==a.born or (not i.local_only and a.born>i.start)
   if not follows:continue
   a.skip.add(i.id)
   if i.tag!=4 and (not i.busy or kind=="press-own" and i.owner==a.born or broken==6):i.tag=4;i.opened=s.now
  return 'control'
 if kind!='block':return 'invalid'
 if n==0 and broken!=7:return 'empty'
 dt=F(n,r);a.clock+=dt
 # take begins only on nonempty command. Use take=0..2 identities directly,
 # legal generator only creates a new take with next sequential id.
 if mute and n and take==len(s.intervals) and len(s.intervals)<3:
  for older in s.intervals:
   if older.owner==a.born and older.bridge is not None and older.tag<3:
    older.tag=3;older.left=max(F(0),older.bridge-older.bridge_count);older.bridge=None
  s.serial+=1;s.intervals.append(Interval(take,a.born,s.serial,local_only=sum(i.tag!=4 and not i.local_only for i in s.intervals)>=32))
 if mute and n==0 and broken==7 and take==len(s.intervals) and len(s.intervals)<3:
  s.serial+=1;s.intervals.append(Interval(take,a.born,s.serial))
 if end>=0 and 0<=take<len(s.intervals):
  i=s.intervals[take]
  if i.owner==a.born and i.tag<3:
   i.busy=False
   if bridge:i.tag=2;i.left=F(4);i.bridge=F(end,r);i.bridge_count=F(0)
   else:i.tag=3;i.left=max(F(0),i.bridge-i.bridge_count) if i.bridge is not None else F(end,r);i.bridge=None
 clear=False
 for i in s.intervals:
  if i.owner!=a.born and (i.local_only or a.born<=i.start) and broken!=1:continue
  if i.id in a.skip:continue
  if i.tag==4:
   if broken==5:clear=True
   continue
  previous=a.seen.get(i.id,-1)
  if previous!=i.tag:
   a.seen[i.id]=i.tag;a.remain[i.id]=i.left
   if broken!=3:clear=True;continue
  if i.tag<2:clear=True;continue
  left=a.remain[i.id]
  if left<=0:
   i.tag=4;i.opened=s.now
   continue
  # Count on this POST only, never in a different POST's private clock.
  if i.tag==2:
   if play:
    left-=dt
    if i.bridge is not None and i.owner==a.born:i.bridge_count+=dt
  else:
   left-=dt
   if not play and not quiet and not mute:left=max(left,F(1))
  a.remain[i.id]=max(F(0),left)
  clear|=not (broken==4 and left<=0)
 # A current measuring command is independently mute, unless the owner
 # accepted a press-own in which case the interval/command contract opened.
 if mute:clear=True
 if clear:a.first=False;a.fade=F(0);return "clear"
 a.first=False
 if a.fade>0:
  a.fade=F(0);return "rise"
 return 'pass'
def choices(s):
 # Complete legal finite short alphabet: 3 identities, each take, all block
 # booleans (playing, quiet, mute/end) with 480 samples, empty block also.
 E=[]
 for p in range(3):
  if p not in s.posts:E.append(event('create',p));continue
  E.extend([event('drop',p),event('press',p),event('press-own',p)])
  E.extend(event('block',p,0,48000,1,1,mute, -1,len(s.intervals)) for mute in (0,1))
  for play,quiet in itertools.product((0,1),repeat=2):
   E.append(event('block',p,480,48000,play,quiet))
   if len(s.intervals)<3:E.append(event('block',p,480,48000,play,quiet,1,-1,len(s.intervals)))
   for i in s.intervals:
    if i.owner==s.posts[p].born and i.tag<3:
     E.append(event('block',p,480,48000,play,quiet,0,480,i.id))
 for i in s.intervals:
  if i.tag<2:E.append(event('prove',take=i.id))
 return E
def key(s):
 return repr((s.serial,s.now,sorted(s.posts.items()),s.intervals))
def row(trial,k,e,result):
 return [trial,k,*e,result]
def mutation_test():
 C=event
 # Distinct 9 minimal witnesses. Each compares full oracle state and outputs.
 base=[C('create',0),C('block',0,mute=1,take=0),C('create',1)]
 cases={
 1:[C('create',1),C('create',0),C('block',0,mute=1,take=0),C('block',1)],
 2:base+[C('press',1),C('drop',0),C('press',1),C('prove',take=0)],
 3:base+[C('prove',take=0),C('block',1,n=480)],
 4:base+[C('prove',take=0),C('block',1,n=480),C('block',1,n=192000)],
 5:base+[C('drop',0),C('press',1),C('create',2),C('block',2)],
 6:base+[C('press',1),C('create',2),C('block',2)],
 7:[C('create',0),C('block',0,n=0,mute=1,take=0)],
 8:base+[C('drop',0)],
 9:base+[C('drop',0),C('press',1),C('create',2),C('block',2)]}
 for n,seq in cases.items():
  a,b=State(),State();ra=[];rb=[]
  for e in seq:ra.append(apply(a,e));rb.append(apply(b,e,n))
  assert ra!=rb or key(a)!=key(b),(n,ra,rb)
 return len(cases)
def random_event(s,rng):
 e=rng.choice(choices(s))
 if e[0]=='block':
  kind,p,n,r,play,quiet,mute,end,take,wall_ns,bridge=e;r=rng.choice(RATES+[0]);n=0 if n==0 else rng.randint(1,8192)
  rr=r or 384000;end=rng.choice([0,1,rr//100,rr//2,rr*3]) if end>=0 else -1
  e=event(kind,p,n,r,play,quiet,mute,end,take,int(s.now*10**9)+rng.randint(0,500000000),rng.randint(0,1) if end>=0 else 0)
 else:e=e[:9]+(int(s.now*10**9)+rng.randint(0,500000000),0)
 return e
if __name__=='__main__':
 print('mutation witnesses',mutation_test(),flush=True)
 # Weighted unique states enumerate every legal short sequence without retaining
 # duplicate traces. The TSV holds one representative full state per transition
 # only as long as the 30MB cap permits, plus exact counts at each depth.
 states={key(State()):(State(),1,())};counts=[]
 with open(sys.argv[1],'w') as f:
  w=csv.writer(f,delimiter='\t');w.writerow(['trial','event_no','event','post','frames','rate','playing','quiet','command_muted','end_remaining_frames','take','wall_ns','bridge','expected'])
  for depth in range(1,7):
   nxt={};i=0
   for st,weight,path in states.values():
    for e in choices(st):
     x=copy.deepcopy(st);v=apply(x,e);k=key(x);old=nxt.get(k)
     if old:nxt[k]=(old[0],old[1]+weight,old[2])
     else:
      nxt[k]=(x,weight,path+(e,));i+=1
      if depth<=6:
       tr=State()
       for j,ev in enumerate(path+(e,)):w.writerow(row(f'short-d{depth}-{i}',j,ev,apply(tr,ev)))
   states=nxt;counts.append((depth,len(states),sum(z[1] for z in states.values())))
   print('short',counts[-1],flush=True)
  rng=random.Random(18630345)
  for t in range(20000):
   s=State()
   for k in range(60):
    e=random_event(s,rng); before=key(s) if e[0]=='block' and e[2]==0 else None; v=apply(s,e)
    if before is not None:assert key(s)==before, 'empty callback changed state'
    if t<2000:w.writerow(row(t,k,e,v))
 print('random 20000 x60; retained 2000; short counts',counts,flush=True)
