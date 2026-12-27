"""Independent physical-delay fixture oracle. A declared DAW delay is metadata,
never used as the measured shift. No DAW or product invocation."""
import math,cmath,csv,pathlib,random,sys
R=48000; p=pathlib.Path(sys.argv[1]);p.mkdir(exist_ok=True,parents=True)
rng=random.Random(1876); marker=[rng.choice((-1.,1.)) for _ in range(4096)]
def actual_peak(k):
 x=[0.]*k+marker+[0.]*16
 # exact observed onsets of independent coded test signal, not product FFT
 i=next(i for i,v in enumerate(x) if v!=0)
 assert x[i:i+len(marker)]==marker
 return i
with (p/'condition.tsv').open('w',newline='') as f:
 w=csv.writer(f,delimiter='\t');w.writerow(['physical_samples','declared_kind','declared_samples','independent_observed','physical_ms','mode','expected','condition'])
 for d in (0,1,480,4800,48000,144000):
  got=actual_peak(d)
  for name,v in [('none',0),('equal',d),('half',d//2),('double',d*2)]:
   for mode in ('SOUND','AUTO','SIGNAL'):
    if mode=='SOUND':
     value='conditional paired 400ms LUFS only';condition='same proven physical content window, no delay value claimed'
    elif d>=2*R:
     value='no measured delay';condition='return outside existing two-second observation, no guessed latency'
    else:
     value='conditional measured '+str(d);condition='exact verified pilot return, 3 independent same-route captures, complete tail; independent DAW declaration not proof'
    w.writerow([d,name,v,got,d*1000/R,mode,value,condition])
with (p/'change.tsv').open('w',newline='') as f:
 w=csv.writer(f,delimiter='\t');w.writerow(['a','b','c','spread','single_expected','same_path_expected','reason'])
 for a in (0,1,480,4800,48000):
  for diff in (0,.25,.99,1,1.001,95.99,96,480):
   row=[a,a+diff,a];spread=max(row)-min(row)
   w.writerow([*row,spread,spread<1,spread<96,'single' if spread<1 else ('no scalar; same path possible' if spread<96 else 'changed path; no mixed result')])
with (p/'allpass.tsv').open('w',newline='') as f:
 w=csv.writer(f,delimiter='\t');w.writerow(['a','hz','analytic_group_samples','numeric_phase_derivative','abs_error'])
 for a in (0.,.25,.5,.8,-.5):
  def h(om):
   z=cmath.exp(-1j*om);return (a+z)/(1+a*z)
  for hz in (20,100,200,1000,5000,10000,20000):
   om=2*math.pi*hz/R;truth=(1-a*a)/(1+a*a+2*a*math.cos(om))
   eps=1e-6;num=-cmath.phase(h(om+eps)/h(om-eps))/(2*eps)
   assert abs(truth-num)<1e-7
   w.writerow([a,hz,truth,num,abs(truth-num)])
with (p/'fraction.tsv').open('w',newline='') as f:
 w=csv.writer(f,delimiter='\t');w.writerow(['physical','hz','phase_radians','independent_recovered','error'])
 for d in (0,.25,.5,.75,1.25,480.25,4800.25):
  for hz in (20,50,200,1000,5000,10000,20000):
   om=2*math.pi*hz/R
   # use known integer shift only to unwrap independent phase
   q=cmath.phase(cmath.exp(-1j*om*(d-math.floor(d))));got=math.floor(d)-q/om
   assert abs(d-got)<1e-9
   w.writerow([d,hz,q,got,abs(d-got)])
print('72 mode/metadata rows,40 change,35 allpass,49 fractional; independent math only')
# Synthetic clock-coordinate counterexample using the existing time_pair_latency_tests
# topology: PRE raw receive+d minus declaration r, POST raw receive-d.
# 400ms varying-amplitude physical aperture, RMS proxy only, not LUFS.
def energy(start):
 return sum((.025+.15*((i//2053)%7)/6)**2*math.sin(2*math.pi*997*i/R)**2 for i in range(start,start+19200))
with (p/'sound_clock.tsv').open('w',newline='') as f:
 w=csv.writer(f,delimiter='\t');w.writerow(['physical','declaration','declared_samples','same_clock_coordinate','pre_actual_start','post_actual_start','actual_offset','rms_delta_db','true_attenuation_db'])
 for d in (0,1,480,4800,48000,144000):
  for name,v in [('absent',0),('equal',d),('half',d//2),('double',d*2)]:
   q=288000;pre=q-d+v;post=q
   delta=10*math.log10(.25*energy(post)/energy(pre))
   if d==v:assert abs(delta-20*math.log10(.5))<1e-12
   w.writerow([d,name,v,q,pre,post,pre-post,delta,20*math.log10(.5)])
