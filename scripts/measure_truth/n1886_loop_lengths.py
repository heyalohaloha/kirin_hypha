"""Independent periodic fixture under counted audio, 1/8/200 occurrences.
K filter from BS.1770 independent coefficients; first three cycles run
sequentially and as one file, later cycles use converged last cycle with error
bound. The TP is analytic 1k carrier proxy, not a product/native measurement."""
import numpy as np,math,csv,sys
from scipy.signal import lfilter
from truth import coefficients,integrated,windowed,loudness_range
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n')
w.writerow(['rate','requested_sec','period_frames','loops','frames','I_math','LRA_raw','MAX_M','MAX_S','current_M','current_S','crest_sample_dB','TP_carrier_proxy','PSR_proxy','blank_S_ms','old_cut_blank_S_ms','stream_file_max_error','periodic_convergence','scope'])
def feed(x,coef,z):
 for j,(b,a) in enumerate(coef):
  x,z[j]=lfilter(b,a,x,zi=z[j])
 return x
def prefix_integral(prefix,period,n):
 full,rest=divmod(int(n),len(period)-1)
 return full*period[-1]+period[rest]
for sr in (44100,48000,88200,96000,176400,192000):
 for dur in (1.5,1.23,1.234567,3.0001):
  n=round(dur*sr);a=.2*np.sin(2*np.pi*1000*np.arange(n)/sr);coef=coefficients(sr)
  z=[np.zeros(max(len(b),len(c))-1) for b,c in coef]
  parts=[feed(a,coef,z) for _ in range(3)]
  z=[np.zeros(max(len(b),len(c))-1) for b,c in coef]
  contiguous=feed(np.tile(a,3),coef,z);err=float(np.max(np.abs(np.concatenate(parts)-contiguous)))
  conv=float(np.max(np.abs(parts[1]-parts[2])))
  assert err<1e-10 and conv<1e-8
  early=np.r_[0.,np.cumsum(np.concatenate(parts[:2])**2)]
  period=np.r_[0.,np.cumsum(parts[2]**2)]
  raw=np.r_[0.,np.cumsum(a*a)]
  def ks(i):
   if i<=2*n:return early[i]
   return early[-1]+prefix_integral(None,period,i-2*n)
  def rms(i,j):return math.sqrt(max(0,(prefix_integral(None,raw,j)-prefix_integral(None,raw,i))/(j-i)))
  for count in (1,8,200):
   total=n*count;hop=sr//10;ends=range(hop,total+1,hop)
   m=[(ks(j)-ks(j-4*hop))/(4*hop) for j in ends if j>=4*hop]
   s=[(ks(j)-ks(j-30*hop))/(30*hop) for j in ends if j>=30*hop]
   last=(total//hop)*hop
   lastm=windowed(m[-1]) if m else None; lasts=windowed(s[-1]) if s else None
   crest=20*math.log10(.2/rms(last-4*hop,last)) if last>=4*hop else None
   blank=sum(j<30*hop for j in ends)*100
   oldblank=sum(((j-1)%n+1)<30*hop for j in ends)*100
   w.writerow([sr,dur,n,count,total,integrated(np.array(m)),loudness_range(np.array(s)),windowed(max(m)) if m else None,windowed(max(s)) if s else None,lastm,lasts,crest,20*math.log10(.2),20*math.log10(.2)-lasts if lasts is not None else None,blank,oldblank,err,conv,'mono independent; matched stereo adds 3.0103 LU; native NOT_RUN'])
