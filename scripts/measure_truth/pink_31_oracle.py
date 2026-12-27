"""Independent illustrative 1s periodic Hann H1, seeded 4s pink input.
No native product or generated product probe accessed."""
import csv,sys,numpy as np
from scipy.signal import lfilter,freqz
rates=[44100,48000,88200,96000,176400,192000]; F=[20,25,32,40,50,63,80,100,125,160,200,250,315,400,500,630,800,1000,1250,1600,2000,2500,3150,4000,5000,6300,8000,10000,12500,16000,20000]
w=csv.writer(sys.stdout,delimiter='\t');w.writerow(['rate','chain','hz','true_db','pink_H1_db','coherence','error_db'])
for rate in rates:
 n=4*rate;rng=np.random.default_rng(12345);a=rng.standard_normal(n);f=np.fft.rfftfreq(n,1/rate);a=np.fft.irfft(np.fft.rfft(a)/np.sqrt(np.maximum(f,1)),n)
 win=np.hanning(rate+1)[:-1];xs=np.array([np.fft.rfft(a[j*rate//2:j*rate//2+rate]*win) for j in range(7)])
 def ba(kind,q,db):
  om=2*np.pi*1000/rate;c=np.cos(om);al=np.sin(om)/(2*q);A=10**(db/40)
  if kind=='peak':return [1+al*A,-2*c,1-al*A],[1+al/A,-2*c,1-al/A]
  if kind=='low':return [(1-c)/2,1-c,(1-c)/2],[1+al,-2*c,1-al]
  if kind=='high':return [(1+c)/2,-(1+c),(1+c)/2],[1+al,-2*c,1-al]
  if kind=='notch':return [1,-2*c,1],[1+al,-2*c,1-al]
  if kind=='delay':return [0]*13+[1],[1]
  return [1],[1]
 for kind,q,db in [('identity',.707,0),('delay',.707,0),('low',.707,0),('high',.707,0),('notch',8,0)]+[('peak',q,d) for q in (.7,2,8,30) for d in (6,-12)]:
  b,d=ba(kind,q,db); y=lfilter(b,d,a);ys=np.array([np.fft.rfft(y[j*rate//2:j*rate//2+rate]*win) for j in range(7)])
  xx=np.sum(np.abs(xs)**2,axis=0); yy=np.sum(np.abs(ys)**2,axis=0);xy=np.sum(np.conj(xs)*ys,axis=0)
  for hz in F:
   if hz>=.45*rate:continue
   true=freqz(b,d,worN=[hz],fs=rate)[1][0];h=xy[hz]/xx[hz];coh=abs(xy[hz])**2/(xx[hz]*yy[hz])
   td=20*np.log10(max(abs(true),1e-300));hd=20*np.log10(max(abs(h),1e-300))
   w.writerow([rate,f'{kind}:{q}:{db}',hz,td,hd,coh,hd-td])
