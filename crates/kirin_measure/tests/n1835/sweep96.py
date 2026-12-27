"""N1826 new independent polynomial nuisance fit: DC, orders1..96, slope1..8.
Four widths .06 witness, .12/.24/.5 selection. True dBc strings retained from
the original independent oracle. New noise xorshift64/Box-Muller same controlled
three takes shared across treatments at each rate/level (not shared between takes).
"""
import numpy as np,csv,sys,importlib.util,math,time
from scipy.signal import sosfilt
from pathlib import Path
sys.path.insert(0,str(Path(sys.argv[1]).parent));from common_noise import Noise
sp=importlib.util.spec_from_file_location('truth',sys.argv[2]);s=importlib.util.module_from_spec(sp);sp.loader.exec_module(s)
inputs={'base':sys.argv[3],'-100':sys.argv[4],'-80':sys.argv[5]}
want={}
for kind,path in inputs.items():
 for r in csv.DictReader(open(path),delimiter='\t'):
  key=(kind,int(r['rate']),int(r['level']),r['recipe'],float(r['freq']),int(r['harmonic']))
  want[key]=r['true_dbc']
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow('rate level recipe kind freq harmonic truth_dbc state local_dbc error width_oct narrow_width_oct drift_dB residual_bound_ratio cycles condition original_truth'.split())
for fs in s.R:
 N=s.N;t=np.arange(N);L=(N-1)/np.log(.45*fs/10);f=10*np.exp(t/L);th=2*np.pi*10*L/fs*np.expm1(t/L)
 fade=np.minimum(np.minimum(t,N-1-t)/(.01*fs),1);win=(1-np.cos(np.pi*fade))/2;ref=win*np.sin(th)
 cases=[(lev,name) for lev in (-6,-18,-30) for name in s.CASES];p=len(cases);arr=[]
 for lev,name in cases:
  A=10**(lev/20);x=A*ref;filt=s.filt(name,fs)
  if filt is not None and name.startswith('pre'):x=sosfilt(filt,x)
  y=s.transform(name,x,A)
  if filt is not None and name.startswith('post'):y=sosfilt(filt,y)
  arr.append(y)
 for noise in (-100,-80):
  for take in range(3):arr.append(np.array(Noise(1946000+fs*7+take*17-noise).samples(N,10**(noise/20))))
 Y=np.stack(arr,axis=1);del arr
 def fit(hz,width):
  idx=np.flatnonzero((f>=hz*2**(-width))&(f<=hz*2**width)&(win==1))
  if len(idx)<240:return None
  cycles=(th[idx[-1]]-th[idx[0]])/(2*np.pi)
  if cycles<3:return None
  ang=th[idx,None]*np.arange(1,97)[None,:]
  cos=np.cos(ang);sin=np.sin(ang);u=(np.log2(f[idx]/hz)/width)[:,None]
  X=np.column_stack([np.ones(len(idx)),cos,sin,cos[:,:8]*u,sin[:,:8]*u]);del cos,sin,ang
  G=X.T@X;eig=np.linalg.eigvalsh(G)
  if eig[0]<=eig[-1]*1e-8:return None
  try:inv=np.linalg.solve(G,np.eye(len(G)));cf=inv@(X.T@Y[idx])
  except np.linalg.LinAlgError:return None
  err=Y[idx]-X@cf;gain=np.sqrt(np.maximum(0,np.diag(inv)[1:97]+np.diag(inv)[97:193]))
  base=np.hypot(cf[1:97,:p],cf[97:193,:p]);base_bound=gain[:,None]*np.linalg.norm(err[:,:p],axis=0)
  data={'base':(base[:,None,:],base_bound[:,None,:])}
  e0=err[:,:p];e0power=np.sum(e0*e0,axis=0)
  for ni,kind in enumerate(('-100','-80')):
   ns=cf[:,p+ni*3:p+ni*3+3];e=err[:,p+ni*3:p+ni*3+3]
   coeff=cf[:,:p,None]+ns[:,None,:]
   amps=np.hypot(coeff[1:97],coeff[97:193]).transpose(0,2,1)
   nv=sum(np.sum((e[:,a]-e[:,b])**2) for a,b in [(0,1),(0,2),(1,2)])/(6*max(len(idx)-X.shape[1],1))
   nv*=1+6.4*np.sqrt(2/max(len(idx)-X.shape[1],1))
   cross=np.mean([e0power+e0.T@(e[:,a]+e[:,b])+float(e[:,a]@e[:,b]) for a,b in [(0,1),(0,2),(1,2)]],axis=0)
   common=np.maximum(0,cross);upper=np.sqrt(common+4.2*np.sqrt((2/3)*nv*common+(2/9)*len(idx)*nv**2))
   bound=gain[:,None,None]*(upper+4.2*np.sqrt(nv))[None,None,:]
   bound=np.broadcast_to(bound,amps.shape)
   data[kind]=(amps,bound)
  return data,cycles,math.sqrt(eig[-1]/eig[0])
 for hz in s.F:
  fits={a:fit(hz,a) for a in (.06,.12,.24,.5)}
  for ci,(lev,name) in enumerate(cases):
   for kind in inputs:
    for h in (2,3,4,5):
     truth=want[(kind,fs,lev,name,float(hz),h)];read=err=width=narrow=drift=bound=cycles=cond=None;state='out_of_range'
     for a,b in [(.12,.06),(.24,.12),(.5,.24)]:
      if h*hz*2**a>=fs/2:continue
      wide,short=fits[a],fits[b]
      if wide is None or short is None:continue
      wa,wb=wide[0][kind];sa,sb=short[0][kind];v=wa[h-1,:,ci];ref=wa[0,:,ci];v2=sa[h-1,:,ci];ref2=sa[0,:,ci]
      d=s.db(v/np.maximum(ref,s.eps));d2=s.db(v2/np.maximum(ref2,s.eps))
      r=float(max(np.max(abs(d-d2)),np.ptp(d)));bd=float(max(np.max(wb[h-1,:,ci]/np.maximum(v,s.eps)),np.max(wb[0,:,ci]/np.maximum(ref,s.eps)),np.max(sb[h-1,:,ci]/np.maximum(v2,s.eps)),np.max(sb[0,:,ci]/np.maximum(ref2,s.eps))))
      read=float(np.median(d));err=abs(read-float(truth)) if truth else None;width=a;narrow=b;drift=r;bound=bd;cycles=min(wide[1],short[1]);cond=max(wide[2],short[2])
      if np.max(v)<=2**-25:state='below_floor';break
      if r<=.1 and bd<=.02:state='value';break
     w.writerow([fs,lev,name,kind,hz,h,truth,state,read,err,width,narrow,drift,bound,cycles,cond,truth])
  print(fs,hz,file=sys.stderr,flush=True)
 del Y
