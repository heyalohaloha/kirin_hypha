"""Independent local chirp harmonic regression, same sweep length, diagnosis only.
Use simultaneous 24-order sin/cos + DC to expose unmodelled residual and short-window drift.
No product modification or native measurement. Define conservative 0.1 dB magnitude band before test:
deviation <= 0.05dB across windows; residual upper bound via inverse Gram norm <= 0.005 amplitude.
"""
import numpy as np,csv,sys,importlib.util,math,time
from scipy.signal import sosfilt,butter,sosfreqz,resample_poly,firwin,freqz
spec=importlib.util.spec_from_file_location('suite',sys.argv[1]); s=importlib.util.module_from_spec(spec);spec.loader.exec_module(s)
want={(int(r['rate']),int(r['level']),r['recipe'],float(r['freq']),int(r['harmonic'])):r['true_dbc'] for r in csv.DictReader(open(sys.argv[2]),delimiter='\t')}
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow('rate level recipe kind freq harmonic truth_dbc state local_dbc error width_oct narrow_width_oct drift_dB residual_bound_ratio cycles condition original_truth'.split())
for fs in s.R:
 N=s.N;t=np.arange(N);lim=.45*fs;L=(N-1)/np.log(lim/10); f=10*np.exp(t/L); th=2*np.pi*10*L/fs*np.expm1(t/L)
 fade=np.minimum(np.minimum(t,N-1-t)/(.01*fs),1);win=(1-np.cos(np.pi*fade))/2;ref=win*np.sin(th)
 cases=[(level,name) for level in (-6,-18,-30) for name in ['release50','release1000','os4_clip','preEQ_clip_hidden','preHP30_tanh','left_distort','right_distort','delay_half','dc40_tanh','gain_step1dB']]
 actual=[];truth=[]
 zphase=np.sin(2*np.pi*np.arange(65536)/65536)
 for level,name in cases:
  A=10**(level/20); x=A*ref; coeff=np.zeros((5,len(s.F)));coeff[0]=A
  if name=='release50' or name=='release1000':
   tau=50 if name=='release50' else 1000;y=x*(1-.5*np.exp(-t/fs/(tau/1000)))
  elif name=='gain_step1dB':y=x*10**(np.floor(t/fs)/20)
  elif name=='delay_half':
   th2=2*np.pi*10*L/fs*np.expm1((t-.5)/L);fade2=np.minimum(np.maximum(0,np.minimum(t-.5,N-1-(t-.5)))/(.01*fs),1)
   y=A*np.sin(th2)*(1-np.cos(np.pi*fade2))/2
  else:
   if name=='os4_clip':
    t4=np.arange(4*N)/4;th4=2*np.pi*10*L/fs*np.expm1(t4/L);fade4=np.minimum(np.maximum(0,np.minimum(t4,N-1-t4))/(.01*fs),1)
    y4=np.clip(A*np.sin(th4)*(1-np.cos(np.pi*fade4))/2,-.15,.15)
    taps=firwin(321,1/4,window=('kaiser',12));y=resample_poly(y4,1,4,window=taps)[:N]
   elif name=='preEQ_clip_hidden':
    sos=butter(2,2600,fs=fs,output='sos');y=np.clip(sosfilt(sos,x),-.15,.15)
   elif name=='preHP30_tanh':
    sos=butter(1,30,fs=fs,btype='highpass',output='sos');y=np.tanh(4*sosfilt(sos,x))/4
   elif name=='left_distort':y=np.clip(x,-.15,.15)
   elif name=='right_distort':y=np.tanh(2*(x+.12))/2-np.tanh(.24)/2
   else:y=np.tanh(3*(x+.01))/3-np.tanh(.03)/3
   for j,hz in enumerate(s.F):
    a=A
    if name in ('preEQ_clip_hidden','preHP30_tanh'):
     _,resp=sosfreqz(sos,worN=[hz],fs=fs);a*=abs(resp[0])
    sample=a*zphase
    if name in ('os4_clip','preEQ_clip_hidden','left_distort'):step=np.clip(sample,-.15,.15)
    elif name=='preHP30_tanh':step=np.tanh(4*sample)/4
    elif name=='right_distort':step=np.tanh(2*(sample+.12))/2-np.tanh(.24)/2
    else:step=np.tanh(3*(sample+.01))/3-np.tanh(.03)/3
    c=2*abs(np.fft.rfft(step)[1:6])/len(step)
    if name=='os4_clip':
     _,resp=freqz(taps,worN=np.minimum(np.arange(1,6)*hz,fs*2),fs=4*fs);c*=abs(resp)
    coeff[:,j]=c
  actual.append(y);truth.append(coeff)
 Y=np.asarray(actual).T;truth=np.array(truth)
 def fit(f0,width):
  idx=np.flatnonzero((f>=f0*2**(-width))&(f<=f0*2**width)&(win==1))
  cycles=(th[idx[-1]]-th[idx[0]])/(2*np.pi) if len(idx)>1 else 0
  if len(idx)<240 or cycles<3:return None
  angle=th[idx,None]*np.arange(1,97)[None,:];co=np.cos(angle);si=np.sin(angle);u=(np.log2(f[idx]/f0)/width)[:,None]
  X=np.column_stack((np.ones(len(idx)),co,si,co[:,:8]*u,si[:,:8]*u));del co,si,angle
  G=X.T@X;ev=np.linalg.eigvalsh(G)
  if ev[0]<=ev[-1]*1e-8:return None
  inv=np.linalg.solve(G,np.eye(len(G)));cf=inv@(X.T@Y[idx]);a=np.hypot(cf[1:97],cf[97:193]);e=Y[idx]-X@cf
  gain=np.sqrt(np.maximum(0,np.diag(inv)[1:97]+np.diag(inv)[97:193]));bound=gain[:,None]*np.linalg.norm(e,axis=0)
  return a,bound,math.sqrt(ev[-1]/ev[0]),cycles
 for j,f0 in enumerate(s.F):
  fits={v:fit(f0,v)for v in (.06,.12,.24,.5)}
  for i,(level,name) in enumerate(cases):
   for m in range(2,6):
    dtrue=want[(fs,level,name,float(f0),m)];rd=err=drift=bound=cond=cycles=wide=narrow=None;state='out_of_range'
    for w1,w2 in ((.12,.06),(.24,.12),(.5,.24)):
     a,b=fits[w1],fits[w2]
     if a is None or b is None or m*f0*2**w1>=fs/2:continue
     av,ab,ac,aa=a;bv,bb,bc,ba=b;cond=max(ac,bc);v=av[m-1,i];rd=float(s.db(v/max(av[0,i],s.eps)));rb=float(s.db(bv[m-1,i]/max(bv[0,i],s.eps)));drift=abs(rd-rb)
     bound=max(ab[m-1,i]/max(v,s.eps),ab[0,i]/max(av[0,i],s.eps),bb[m-1,i]/max(bv[m-1,i],s.eps),bb[0,i]/max(bv[0,i],s.eps));err=abs(rd-float(dtrue)) if dtrue else None;wide=w1;narrow=w2;cycles=min(aa,ba)
     if v<=2**-25:state='below_floor';break
     if drift<=.1 and bound<=.02:state='value';break
    w.writerow([fs,level,name,'hidden',f0,m,dtrue,state,rd,err,wide,narrow,drift,bound,cycles,cond,dtrue])
  print(fs,f0,file=sys.stderr,flush=True)
