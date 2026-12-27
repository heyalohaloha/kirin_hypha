"""N1835 FOLD: one second of coherent tone plus explicit silent margins."""
import hashlib,csv,sys,math,collections
from pathlib import Path
import numpy as np
rates=(44100,48000,88200,96000,176400,192000)
recipes=('identity','gain6','polarity','tanh','asym','clip','half','quant16','quant12','quant3','H2','H3')
def fn(name,x):
 if name=='identity':return x
 if name=='gain6':return x*10**(-6/20)
 if name=='polarity':return -x
 if name=='tanh':return np.tanh(3*x)/3
 if name=='asym':return (np.tanh(4*(x+.12))-np.tanh(.48))/4
 if name=='clip':return np.clip(x,-.15,.15)
 if name=='half':return np.maximum(x,0)
 if name.startswith('quant'):
  q=2**(int(name[5:])-1);return np.round(q*x)/q
 if name=='H2':return x+.2*x*x
 if name=='H3':return x+.6*x*x*x
 raise ValueError(name)
def fixture(rate,level,name,hz):
 n=rate;a=round(rate*.15);b=round(rate*.1)
 x=(10**(level/20)*np.sin(2*np.pi*hz*np.arange(n)/rate));y=fn(name,x)
 return np.pad(np.column_stack([x,y]).astype('<f4'),((a,b),(0,0))),a,b
def rows(rate,lev,name,hz):
 x,a,b=fixture(rate,lev,name,hz);body=x[a:a+rate].astype(float)
 assert np.all(x[:a]==0) and np.all(x[-b:]==0)
 z=2*abs(np.fft.rfft(body,axis=0))/rate
 fx=lambda h:min((h*hz)%rate,rate-(h*hz)%rate)
 occ=collections.Counter(fx(h) for h in range(1,11))
 for h in range(2,11):
  k=fx(h);v=None;why=''
  if 2*h*hz<=rate:state='not_fold'
  elif k==0 or 2*k==rate or occ[k]>1:state='nonunique'
  elif z[hz,1]<=1e-12:state='missing_fundamental'
  elif z[k,1]<=z[hz,1]*2**-22:state='below_floor'
  else:
   state='independent_value';v=20*np.log10(z[k,1]/z[hz,1])
  yield [rate,lev,name,hz,h,k,a,rate,b,occ[k],state,v,hashlib.sha256(x.tobytes()).hexdigest()]
if __name__=='__main__':
 if len(sys.argv)>1:
  d=Path(sys.argv[1]);d.mkdir(parents=True,exist_ok=True);r,l,h=map(int,[sys.argv[2],sys.argv[3],sys.argv[5]]);x,_,_=fixture(r,l,sys.argv[4],h);(d/'fold.f32').write_bytes(x.tobytes())
 else:
  w=csv.writer(sys.stdout,delimiter='	',lineterminator='\n');w.writerow('rate level recipe frequency order fold_hz before_frames body_frames after_frames occupants state value_dbc pcm_sha'.split())
  for r in rates:
   for l in (-6,-18,-30):
    for n in recipes:
     for f in (round(.2*r),round(.2*r)+1):
      w.writerows(rows(r,l,n,f))
