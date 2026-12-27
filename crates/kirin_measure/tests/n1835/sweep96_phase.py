"""N1826 exact known-delay independent 96-order witness; host alignment is not established."""
import numpy as np,csv,sys,importlib.util,math
sp=importlib.util.spec_from_file_location('truth',sys.argv[1]);s=importlib.util.module_from_spec(sp);sp.loader.exec_module(s)
old={(int(r['rate']),int(r['level']),r['recipe'],float(r['actual_delay_samples']),float(r['freq']),int(r['harmonic'])):r for r in csv.DictReader(open(sys.argv[2]),delimiter='\t')}
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow('rate level recipe actual_delay_samples freq harmonic truth_dbc uncorr old_state estimated_delay new_dbc new_state old_error new_error phase_witness'.split())
for fs in s.R:
 N=s.N;t=np.arange(N);lim=.45*fs;L=(N-1)/np.log(lim/10);f=10*np.exp(t/L);th=lambda n:2*np.pi*10*L/fs*np.expm1(n/L)
 fade=lambda n:(1-np.cos(np.pi*np.minimum(np.maximum(0,np.minimum(n,N-1-n))/(.01*fs),1)))/2
 cases=[(lev,name)for lev in (-6,-18,-30)for name in ('tanh3','asym3')]
 for delay in (-.5,.5,2.,4.5):
  td=t-delay;y=np.stack([s.transform(name,10**(lev/20)*fade(td)*np.sin(th(td)),10**(lev/20))for lev,name in cases],axis=1)
  def fit(hz,width):
   idx=np.flatnonzero((f>=hz*2**(-width))&(f<=hz*2**width)&(fade(td)==1))
   if len(idx)<240 or (th(td[idx[-1]])-th(td[idx[0]]))/(2*np.pi)<3:return None
   ang=th(td[idx])[:,None]*np.arange(1,97)[None,:];co=np.cos(ang);si=np.sin(ang);u=(np.log2(f[idx]/hz)/width)[:,None]
   X=np.column_stack((np.ones(len(idx)),co,si,co[:,:8]*u,si[:,:8]*u));del ang,co,si
   G=X.T@X;e=np.linalg.eigvalsh(G)
   if e[0]<=e[-1]*1e-8:return None
   inv=np.linalg.solve(G,np.eye(len(G)));cf=inv@(X.T@y[idx]);err=y[idx]-X@cf
   a=np.hypot(cf[1:97],cf[97:193]);bound=np.sqrt(np.maximum(0,np.diag(inv)[1:97]+np.diag(inv)[97:193]))[:,None]*np.linalg.norm(err,axis=0)
   return a,bound
  for hz in s.F:
   fits={a:fit(hz,a)for a in(.06,.12,.24,.5)}
   for i,(level,name) in enumerate(cases):
    for h in (2,3,4,5):
     r=old[(fs,level,name,delay,float(hz),h)];truth=r['truth_dbc'];read=err=None;state='out_of_range'
     for a,b in ((.12,.06),(.24,.12),(.5,.24)):
      v,u=fits[a],fits[b]
      if v is None or u is None or h*hz*2**a>=fs/2:continue
      va,vb=v;ua,ub=u;q=va[h-1,i];read=float(s.db(q/max(va[0,i],s.eps)));r2=float(s.db(ua[h-1,i]/max(ua[0,i],s.eps)))
      bd=max(vb[h-1,i]/max(q,s.eps),vb[0,i]/max(va[0,i],s.eps),ub[h-1,i]/max(ua[h-1,i],s.eps),ub[0,i]/max(ua[0,i],s.eps))
      err=abs(read-float(truth))if truth else None
      if q<=2**-25:state='below_floor';break
      if abs(read-r2)<=.1 and bd<=.02:state='value';break
     w.writerow([fs,level,name,delay,hz,h,truth,r['uncorrected_dbc'],r['old_state'],r['estimated_delay'],read,state,r['old_error'],err,'known synthetic delay (not estimated); product alignment still unresolved'])
   print(fs,delay,hz,file=sys.stderr,flush=True)
