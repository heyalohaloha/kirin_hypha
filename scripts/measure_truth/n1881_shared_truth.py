"""N1881 independent programme geometry + six-processing oracle. Product sources
are not imported. Physical capture, independent floor and native value absent.
"""
import pathlib,csv,sys,math,itertools
import numpy as np
R=(44100,48000,96000,192000); PROCS=('gain','EQ','static_compression','distortion','delay','noise_minus80')
root=pathlib.Path(sys.argv[1]);out=pathlib.Path(sys.argv[2]);a=list(csv.DictReader(root.open(),delimiter='\t'))
key=lambda x:(x['recipe'],x['nominal_hz_not_actual'],x['input_cdbfs'])
quick={key(x):x for x in a if x['plan']=='QUICK'};full={key(x):x for x in a if x['plan']=='FULL'};shared=[(k,quick[k],full[k]) for k in quick if k in full];assert len(shared)==33
def shape(f,r,lev):
 if f=='Cpu':return 0,0,'passive CPU'
 if f=='Safety':return r//5,r//5,'pilot control'
 if f=='Sync':return 4096,4096,'chirp'
 if f=='Alias':return 16*(8192+(3*r+19)//20+(r+9)//10),16*8192,'16 settled windows; margins excluded'
 if f in ('Sweep','HarmonicSweep','Left','Right','Mid','Side'):return 131072,131072,'log sweep (axis basis retained)'
 if f=='Harmonics18':
  n=262144 if r>96000 else 131072 if r>48000 else 65536
  return n,n,'coherent harmonic dwell'
 if f in ('Pink','Loudness'):return 4*r,4*r,'seeded pink; each run seed independent'
 if f=='AttackRelease':return 6*r,6*r,'three cycles −30/−6'
 if f=='Static':
  n=(2 if int(lev)>=-1500 else 1)*r;return n,n,'1 or 2 coherent seconds by cell'
 if f=='TruePeak':return 10*((r+5)//10),10*((r+5)//10),'Fs/4 peak source'
 if f in ('Gain','Step','Smpte'):return r,r,'one second'
 raise ValueError(f)
def stimulus(f,r,n,lev,hz,seed):
 t=np.arange(n,dtype=np.float64)/r
 p=10**(float(lev)/2000) if lev else 10**(-18/20)
 if f in ('Pink','Loudness'):
  rng=np.random.default_rng(seed); z=np.fft.rfft(rng.normal(size=n));z[0]=0.;z[1:]/=np.sqrt(np.arange(1,len(z)));x=np.fft.irfft(z,n);return x*(p/np.max(abs(x)))
 if f in ('Sweep','HarmonicSweep','Left','Right','Mid','Side','Sync'):
  top=min(.45*r,20000);f0=20 if f!='Sync' else 80
  return p*np.sin(2*np.pi*f0*(n/r)/np.log(top/f0)*(np.exp(t/(n/r)*np.log(top/f0))-1))
 if f=='Alias':
  bins=np.linspace(257,int(.45*8192),16).round().astype(int)
  return np.concatenate([p*np.sin(2*np.pi*k*np.arange(8192)/8192) for k in bins])
 if f=='Smpte':return p*(.8*np.sin(2*np.pi*60*t)+.2*np.sin(2*np.pi*7000*t))
 if f=='AttackRelease':return np.where((t%2)<1,10**(-30/20),10**(-6/20))*np.sin(2*np.pi*1000*t)
 if f=='Step':return np.where(t<.5,0,10**(-12/20))
 if f=='TruePeak':return np.sin(2*np.pi*r/4*t + np.pi/4)
 if f=='Harmonics18':hz=round(1000*n/r)*r/n
 return p*np.sin(2*np.pi*float(hz or 1000)*t)
def processing(x,proc,r,seed):
 if proc=='gain':return .5*x
 if proc=='EQ':
  f=np.fft.rfftfreq(len(x),1/r); H=1+(.6/(1+((f-1000)/700)**2));return np.fft.irfft(np.fft.rfft(x)*H,len(x))
 if proc=='static_compression':
  peak=10**(-18/20);a=np.abs(x);return np.sign(x)*np.where(a>peak,peak*(a/peak)**.25,a)
 if proc=='distortion':return x+.2*x**3
 if proc=='delay':return np.roll(x,1)
 if proc=='noise_minus80':return x+np.random.default_rng(seed).normal(0,10**(-80/20),len(x))
 raise ValueError(proc)
def value(x,y,proc,r,f):
 if proc=='delay': y=np.roll(y,-1)
 # One independent scalar, not claimed equivalent to product composite metric.
 if f=='Sync': return float(np.argmax([abs(np.dot(x,np.roll(y,k))) for k in (0,1)])) if proc!='delay' else 1.0
 if f=='TruePeak':return 20*math.log10(float(np.max(abs(y))/np.max(abs(x))))
 return 10*math.log10(float(np.mean(y*y)/np.mean(x*x)))
def row_tol(f):
 return 0.05 if f=='Sync' else .2 if f=='TruePeak' else .1 if f=='Loudness' else .05
with (out/'shared.tsv').open('w') as t, (out/'model.tsv').open('w') as m:
 w=csv.writer(t,delimiter='\t',lineterminator='\n'); w.writerow(['family','nominal_hz','level_cdbfs','quick_initial_ordinal','full_initial_ordinal','rate','quick_source_frames','full_source_frames','reading_frames','repeats','window_note','same_cell','expected_difference_basis','actual_native'])
 v=csv.writer(m,delimiter='\t',lineterminator='\n');v.writerow(['family','nominal_hz','level','rate','processor','quick_median','full_median','delta','limit','within_limit','quick_repeat_width','full_repeat_width','within_quick_width','basis'])
 N=0;bad=0;width_good=0
 for i,(k,q,ff) in enumerate(shared):
  f,hz,lev=k
  for r in R:
   frames,n,note=shape(f,r,lev)
   w.writerow([*k,q['ordinal_0based'],ff['ordinal_0based'],r,frames,frames,n,q['repeats'],note,'yes','same cell/geometry; independent seeds and earlier contexts may differ','not run'])
   if f in ('Safety','Cpu'):
    for proc in PROCS:v.writerow([*k,r,proc,'','','','','','','','','control only'])
    continue
   # distinct pink seed each plan, one waveform within its plan repeated.
   xs=[stimulus(f,r,n,lev,hz,188100+i+pi*10000) for pi in range(2)]
   for proc in PROCS:
    obs=[]
    for pi,x in enumerate(xs):
     readings=[]
     for krep in range(3):
      y=processing(x,proc,r,1881000+i*100+pi*10+krep)
      readings.append(value(x,y,proc,r,f))
     obs.append(readings)
    med=[float(np.median(o)) for o in obs];width=[max(abs(v-x) for v in o) for x,o in zip(med,obs)]
    delta=med[1]-med[0];tol=row_tol(f);ok=abs(delta)<=tol;in_width=abs(delta)<=width[0]+1e-12
    bad+=not ok;N+=1;width_good+=in_width
    v.writerow([*k,r,proc,*med,delta,tol,int(ok),*width,int(in_width),'independent RMS transfer / sample peak / SYNC model; not product metric'])
 print('paired models',N,'outliers',bad,'within quick width',width_good,flush=True)
