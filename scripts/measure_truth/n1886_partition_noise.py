"""Independent K-filter partition model; NOT vendor EBU/TP, no native timing claim."""
import numpy as np,csv,sys,time
from scipy.signal import lfilter
from truth import coefficients,integrated,windowed,loudness_range
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n')
w.writerow(['rate','ch','duration','max_sample_diff','bit_mismatch_samples','old_K_seconds_per_audio_second','new_K_seconds_per_audio_second','ratio','M_S_I_LRA_model_equal','scope'])
for sr in (44100,48000,88200,96000,176400,192000):
 for ch in (1,2):
  co=coefficients(sr);old=[np.zeros((2,ch)) for _ in co];new=[np.zeros((2,ch)) for _ in co]
  rng=np.random.default_rng(18860747);a=[];b=[];err=0.;bad=0;ot=nt=0.
  def filt(x,z):
   for j,(bb,aa) in enumerate(co):x,z[j]=lfilter(bb,aa,x,axis=0,zi=z[j])
   return x
  for k in range(3000):
   n=(k+1)*sr//100-k*sr//100
   x=rng.uniform(-.15,.15,(n,ch))
   st=time.perf_counter();y=filt(x,old);ot+=time.perf_counter()-st
   st=time.perf_counter()
   z=np.concatenate([filt(x[(10*k+i)*sr//1000-k*sr//100:(10*k+i+1)*sr//1000-k*sr//100],new) for i in range(10)])
   nt+=time.perf_counter()-st
   err=max(err,float(np.max(np.abs(y-z))));bad+=int(np.count_nonzero(y.view('uint64')!=z.view('uint64')))
   a.append(float(np.sum(y*y)));b.append(float(np.sum(z*z)))
  m=lambda p:np.convolve(p,np.ones(40),'valid')/(.4*sr)
  s=lambda p:np.convolve(p,np.ones(300),'valid')/(3*sr)
  ma,mb=m(a),m(b);sa,sb=s(a),s(b)
  va=(windowed(max(ma)),windowed(max(sa)),integrated(ma),loudness_range(sa))
  vb=(windowed(max(mb)),windowed(max(sb)),integrated(mb),loudness_range(sb))
  w.writerow([sr,ch,30,err,bad,ot/30,nt/30,nt/ot,va==vb,'independent bs1770 coefficient K only; native EBU/TP not run'])
