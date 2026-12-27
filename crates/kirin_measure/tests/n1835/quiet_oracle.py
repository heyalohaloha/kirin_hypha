"""N1827 independent TEST ONLY noise fixtures. No playback.
The 12 scenarios are the 10 enumerated plus literal digital zero and 10dB/s decay
from supervisor full34-fix B. All numeric facts computed from float32 samples.
"""
import numpy as np,csv,sys,math,hashlib,argparse,pathlib
from common_noise import Noise
from scipy.io import wavfile
from scipy.stats import gamma
from scipy.integrate import quad
R=[44100,48000,88200,96000,176400,192000]
SC=['white_-120','white_-100','white_-85','white_-60','hum60_5','hum50_5','left_only','gate_stops','signal_only','dc_-60','digital_zero','decay_10dB_s']
Q=[(3,'Sweep','dB/rad/s'),(25,'HarmonicSweep','dBc'),(28,'Left','dB/rad'),(29,'Right','dB/rad'),(30,'Mid','dB/rad'),(31,'Side','dB/rad'),('FULL','NoiseFloor','dBFS')]
def db(r):return 20*math.log10(r) if r>0 else None
def fixture(rate,case,take):
 t=np.arange(rate)/rate; rng=Noise(1827+rate*100+SC.index(case)*13+take)
 a=np.zeros((rate,2));b=np.zeros_like(a)
 if case.startswith('white'):b=np.array(rng.samples(b.size,10**(float(case.split('_')[1])/20))).reshape(b.shape)
 elif case.startswith('hum'):
  f=60 if case.startswith('hum60') else 50
  b[:]=sum(np.sqrt(2)*10**((-70-6*(i-1))/20)*np.sin(2*np.pi*i*f*t+.17*i) for i in range(1,6))[:,None]
 elif case=='left_only':b[:,0]=np.array(rng.samples(rate,10**(-85/20)))
 elif case=='gate_stops':
  b[:rate*3//4]=np.array(rng.samples((rate*3//4)*2,10**(-85/20))).reshape(rate*3//4,2)
 elif case=='signal_only':
  # Independent quiet receipt is silent; separate tone + noise after receipt.
  a[rate//4:rate//2]=(.01*np.sin(2*np.pi*997*t[rate//4:rate//2]))[:,None]
  b[:]=a;b[rate//4:rate//2]+=np.array(rng.samples((rate//4)*2,10**(-85/20))).reshape(rate//4,2)
 elif case=='dc_-60':b[:]=.001
 elif case=='decay_10dB_s':b=np.array(rng.samples(b.size,10**(-85/20))).reshape(b.shape)*10**(-t[:,None]/2)
 return a.astype('<f4'),b.astype('<f4')
def weight(f):
 f2=f*f
 # Analog A-weighting magnitude (IEC curve); 1k normalized ~0dB.
 z=(12200.**2*f2*f2)/((f2+20.6**2)*np.sqrt((f2+107.7**2)*(f2+737.9**2))*(f2+12200.**2))
 return z*10**(.2/2)
def energies(x,rate):
 # Independent Parseval / exact digital power. A weighting is a frequency-domain reference, not product filter.
 n=len(x);hz=np.fft.rfftfreq(n,1/rate);power=abs(np.fft.rfft(x,axis=0))**2/n**2; power[1:-1]*=2
 # A constant sequence has mathematically exact zero non-DC bins. Round-off in FFT is not energy.
 constant=np.all(x==x[0],axis=0); power[1:,constant]=0.
 b=(hz>=20)&(hz<=20000);p=power[b].sum(axis=0);aw=(power[b]*weight(hz[b,None])**2).sum(axis=0)
 return np.sqrt(np.mean(x.astype(float)**2,axis=0)),np.sqrt(p),np.sqrt(aw),np.sqrt(power[b].max(axis=0))
def evaluate():
 w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow('rate scenario take id family outcome_unit broadband_L broadband_R band20k_L band20k_R Aweighted_L Aweighted_R max_line_L max_line_R quiet_bin_upper_dbfs expected_value_or_upper_dbfs state why tolerance_db pre_sha post_sha native_actual'.split())
 for fs in R:
  for case in SC:
   for take in range(3):
    a,b=fixture(fs,case,take);ha=hashlib.sha256(a.tobytes()).hexdigest();hb=hashlib.sha256(b.tobytes()).hexdigest()
    x=b[-fs*4//10:];broad,band,aw,line=energies(x,fs)
    win=x.reshape(4,fs//10,2).astype(float);powers=np.mean(win*win,axis=1)
    active=np.any(powers>0,axis=0);stable=all(not ac or (np.all(powers[:,i]>0) and 10*np.log10(powers[:,i].max()/powers[:,i].min())<=1) for i,ac in enumerate(active))
    pre_ok=not np.any(abs(a[-fs*4//10:])>=1e-6)
    quiet_bin=float(np.sqrt(np.max(powers[-2:])/2**17)) if active.any() else 2**-24/np.sqrt(2**17)
    state='quiet_reference_candidate' if pre_ok and stable else 'not_measured';why='four 100ms windows qualify; independent PRE/POST callbacks still required' if state!='not_measured' else 'PRE not silent or POST nonstationary'
    for id,family,unit in Q:
     exp=None;thisstate=state;reason=why
     if id=='FULL':
      # FULL is separate one-second silent PRE; quarters 0.5-.75/.75-1s.
      q1=energies(b[fs//2:3*fs//4],fs)[1];q2=energies(b[3*fs//4:],fs)[1]
      if np.any(a!=0):thisstate='not_measured';reason='FULL PRE nonzero; gate/signal-dependent noise not inferred'
      elif np.all(b[fs//2:]==0):exp=db(2**-24);thisstate='upper_bound';reason='literal digital zero in both quarters; independent bound not measured'
      elif np.max(q1)<=0 or np.max(q2)<=0 or abs(db(float(np.max(q1)))-db(float(np.max(q2))))>1:
       thisstate='not_measured';reason='20Hz–20k quarter energies absent or disagree >1dB (DC excluded)'
      else:exp=db(float(max(np.max(q1),np.max(q2))));thisstate='independent_candidate';reason='physical three takes and route still needed; max of both quarter RMS, strongest lane candidate'
     else:
      reason+='; no excitation, transfer/harmonic scalar unobservable until separate same-owner sweep is measured'
     w.writerow([fs,case,take+1,id,family,unit,*[db(float(v)) for z in (broad,band,aw,line) for v in z],db(quiet_bin),exp,thisstate,reason,.1,ha,hb,''])
def probability():
 w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow(['bandwidth_Hz','dof','single_four_window_false','two_minute_disjoint_300_false','method'])
 # Gaussian independent rectangular band, 2BT effective dof (ideal independent modes).
 for B in [10,20,50,100,200,500,1000,2000,4000,8000,10000,19980,22050,48000,96000]:
  k=B*.1;ratio=10**.1
  # survival integration in standardized energy coordinate, bounds 14 sd.
  lo=max(0,k-14*np.sqrt(k));hi=k+14*np.sqrt(k)
  # Compute false directly: P(min at x and at least one >rx) given others >=x; stable tail subtraction.
  def integrand(x):
   s=gamma.sf(x,k);t=gamma.sf(ratio*x,k)
   return 4*gamma.pdf(x,k)*t*(3*s*s-3*s*t+t*t)
  prob=quad(integrand,lo,hi,epsabs=1e-13,limit=300)[0]; p120=-math.expm1(300*math.log1p(-min(prob,1-1e-15)))
  w.writerow([B,2*k,prob,p120,'independent Gaussian band modes; sliding/dependent windows not modeled'])
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('--probability',action='store_true');p.add_argument('--export');p.add_argument('--rate',type=int,choices=R);p.add_argument('--case',choices=SC);p.add_argument('--take',type=int,choices=[1,2,3],default=1);a=p.parse_args()
 if a.probability:probability()
 elif a.export:
  d=pathlib.Path(a.export);assert d.name.startswith('TEST_ONLY') and not d.exists() and a.rate and a.case
  d.mkdir(parents=False); x,y=fixture(a.rate,a.case,a.take-1)
  for name,z in [('PRE',x),('POST',y)]:
   path=d/(name+'.wav');wavfile.write(path,a.rate,z);r,reread=wavfile.read(path);assert r==a.rate and reread.dtype==np.float32 and np.array_equal(z,reread)
   print(name,hashlib.sha256(z.tobytes()).hexdigest(),hashlib.sha256(path.read_bytes()).hexdigest(),path.stat().st_size)
 else:evaluate()
