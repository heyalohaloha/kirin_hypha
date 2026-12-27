import sys,csv,itertools
from fractions import Fraction as F
p=sys.argv[1];d={};exec(open(p+'.py').read().split("if __name__=='__main__':")[0],d)
S,A,E=[d[x] for x in ('State','apply','event')]
rows=[]
def note(name,result):rows.append((name,result,'pass'))
# 7 rates + unknown rate0: first observation clears, exactly last sample
# clears, next nonempty passes; owner command stays physically muted.
for r in [44100,48000,88200,96000,176400,192000,384000,0]:
 rr=r or 384000
 for delta in [-1,0,1]:
  s=S();A(s,E('create',0));A(s,E('block',0,1,r,1,1,1,-1,0));A(s,E('create',1));A(s,E('prove',take=0))
  assert A(s,E('block',1,1,r))=='clear'
  rem=4*rr+delta-1
  while rem:
   frames=min(rem,8192);rem-=frames;assert A(s,E('block',1,frames,r))=='clear'
  fin=A(s,E('block',1,1,r));nxt=A(s,E('block',1,1,r))
  assert fin==('clear' if delta<=0 else 'pass') and nxt==('clear' if delta<0 else 'pass')
  assert A(s,E('block',0,1,r,1,1,1,-1,0))=='clear'
  note(f'boundary-{r}-{delta}',fin+'/'+nxt+'/owner-clear')
# L=0 and empty callback does not consume state, physical owner mute.
s=S();A(s,E('create',0));A(s,E('block',0,1,48000,1,1,1,-1,0));A(s,E('create',1))
assert A(s,E('block',0,1,48000,1,1,0,0,0))=='clear'
assert A(s,E('block',1,1))=='clear';assert A(s,E('block',1,0))=='empty';assert A(s,E('block',1,1))=='pass'
note('L=0','clear/empty/pass')
# exactly wall clock boundary; create 10s inclusive vs one ns greater.
for wall in [9_999_999_999,10_000_000_000,10_000_000_001]:
 s=S();A(s,E('create',0));A(s,E('block',0,1,48000,1,1,1,-1,0));A(s,E('drop',0));A(s,E('create',1));A(s,E('press',1))
 A(s,E('create',2,wall_ns=wall));v=A(s,E('block',2,1,wall_ns=wall))
 assert v==('rise' if wall<=10_000_000_000 else 'pass');note('wall '+str(wall),v)
# Bridge: owner sees STOPPED and counts 1.0s, next take begins and
# predecessor receives remaining L-1.0. No reverse transition.
s=S();A(s,E('create',0));A(s,E('block',0,1,48000,1,1,1,-1,0));A(s,E('block',0,1,48000,1,1,0,144000,0,0,1))
for _ in range(100):A(s,E('block',0,480,48000))
assert s.intervals[0].bridge_count==F(1)
A(s,E('block',0,1,48000,1,1,1,-1,1));assert s.intervals[0].tag==3 and s.intervals[0].left==F(2)
note('bridge continuation L3-count1','ending L2')
# 32 shared slots + 33rd local-only. Separate model widening only bound,
# original exhaustive/random state-space remains 3.
d2={};exec(open(p+'.py').read().split("if __name__=='__main__':")[0].replace('len(s.intervals)<3','len(s.intervals)<33'),d2)
s=d2['State']();a=d2['apply'];e=d2['event'];a(s,e('create',0))
for i in range(33):
 a(s,e('block',0,1,48000,1,1,1,-1,i))
 if i<32:a(s,e('block',0,1,48000,1,1,0,192000,i,0,1))
assert sum(x.local_only for x in s.intervals)==1 and s.intervals[32].local_only
a(s,e('create',1));assert a(s,e('block',1,1))=='clear';a(s,e('press',1));assert a(s,e('block',1,1))=='pass'
assert a(s,e('block',0,1,48000,1,1,1,-1,32))=='clear'
note('32 full + local owner33','unpressed blocked old32 then press pass, owner command clear')
# Distinct three POSTs, same-round differing orders, exact clock-rate change.
for a,b in itertools.product(itertools.permutations(range(3)),repeat=2):
 s=S();A(s,E('create',0));A(s,E('block',0,1,44100,1,1,1,-1,0));A(s,E('create',1));A(s,E('create',2));A(s,E('prove',take=0))
 for i in a:assert A(s,E('block',i,1,44100))=='clear'
 for t in range(40):
  r=44100 if t<20 else 96000;order=a if t%2==0 else b
  for i in order:
   rem=r//10
   while rem:
    n=min(8192,rem);rem-=n;assert A(s,E('block',i,n,r))=='clear'
 assert [A(s,E('block',i,1,96000)) for i in b]==['pass']*3
 note(f'permutation {a}/{b}','all pass')
with open(p+'.supplement.tsv','w') as f:
 w=csv.writer(f,delimiter='\t');w.writerow(['case','expected','status']);w.writerows(rows)
print(len(rows),'supplemental cases')
