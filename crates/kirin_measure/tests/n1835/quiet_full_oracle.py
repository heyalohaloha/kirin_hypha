"""N1835 FULL NoiseFloor: fixed per-channel silent_rms (not sweep QuietInput).
For independent test-only input, separate each quarter/capture and 3-take gate.
No capture authentication or real host inference.
"""
import csv,sys,hashlib,pathlib,math
import numpy as np
from quiet_oracle import fixture,R,SC
Q=2**-24
def read(pre,post,fs):
 if len(pre)!=fs or pre.shape!=post.shape or np.any(pre!=0) or not np.isfinite(post).all():return 'not_measured',None,None
 if np.all(post[fs//2:]==0):return 'upper_bound',Q,Q
 vals=[]
 for x in np.split(post[fs//2:],2):
  if np.all(x==x[0]):return 'not_measured',None,None
  z=2*abs(np.fft.rfft(x.astype(float)))[5:5001]**2/len(x)**2
  if not np.sum(z)>0:return 'not_measured',None,None
  vals.append((np.sum(z),np.max(z)))
 if abs(10*np.log10(vals[0][0]/vals[1][0]))>1:return 'not_measured',None,None
 return 'measured',np.sqrt(max(v[0]for v in vals)),np.sqrt(max(v[1]for v in vals))
def db(x):return 20*math.log10(x)if x is not None and x>0 else None
def hashx(x):return hashlib.sha256(x.tobytes()).hexdigest()
if len(sys.argv)>1:
 p=pathlib.Path(sys.argv[1]);p.mkdir(parents=True,exist_ok=True);fs=int(sys.argv[2]);case=sys.argv[3]
 for take in range(3):
  a,b=fixture(fs,case,take)
  for role,v in [('pre',a),('post',b)]:
   (p/f'{role}-{take}.f32').write_bytes(v.tobytes())
else:
 w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow('rate case take channel state residual_dbfs bin_dbfs pre_sha post_sha'.split())
 for fs in R:
  for case in SC:
   groups=[[],[]]
   for take in range(3):
    a,b=fixture(fs,case,take);ha,hb=hashx(a),hashx(b)
    for lane,role in enumerate(('L','R')):
     s,v,k=read(a[:,lane],b[:,lane],fs);groups[lane].append((s,v,k));w.writerow([fs,case,take+1,role,s,db(v),db(k),ha,hb])
   for lane,role in enumerate(('L','R')):
    g=groups[lane];v=[db(x[1])for x in g];k=[db(x[2])for x in g]
    st='not_measured' if any(x is None for x in v) or max(v)-min(v)>1 else 'upper_bound' if all(x[0]=='upper_bound' for x in g)else 'measured'
    w.writerow([fs,case,'aggregate',role,st,sorted(v)[1] if st!='not_measured' else None,max(k)if st!='not_measured' else None,'',''])
   # Neither aggregate is called a live receipt; 3 distinct test-only captures
   # are different files, no fabricated VerifiedTake.
  print(fs,file=sys.stderr,flush=True)
