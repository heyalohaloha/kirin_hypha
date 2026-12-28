"""N1778 product pilot correlation mirror vs direct synthetic lag, scipy filter
response group delay independently. No host/native execution."""
import numpy as np, math,csv,sys
from scipy.signal import fftconvolve,lfilter,butter,sosfilt,group_delay,sos2tf
w=csv.writer(sys.stdout,delimiter='\t');w.writerow(['rate','case','lag_truth','estimate','score','result','error_samples','dispersion'])
N=4096;MAX=8001
def chirp(fs,t):
 k=np.log(.45*fs/100)*fs/(N-1);edge=np.minimum(t,N-1-t);fade=min(.005*fs,(N-1)/2)
 return np.sin(2*np.pi*100*np.expm1(k*np.clip(t,0,N-1)/fs)/k)*(.5-.5*np.cos(np.pi*np.clip(edge/fade,0,1)))
def estimate(p,c,fs):
 n=len(p);c=np.r_[np.zeros(8),c];r=np.dot(p,p);dots=fftconvolve(c,p[::-1],mode='valid');P=np.r_[0.,np.cumsum(c*c)];power=P[n:]-P[:-n];floor=max(power.max()*1e-12,np.finfo(float).eps)
 a=np.divide(abs(dots),np.sqrt(np.maximum(power,0)*r),out=np.zeros_like(power),where=power>floor);a=np.minimum(a,1)
 z=int(np.argmax(a));peak=a[z];near=int(fs*.005);alone=not np.any((np.abs(np.arange(len(a))-z)>near)&(2*a>peak));need=.25 if peak<.8 and alone else .8;blur=near if peak<.8 and alone else 2
 if peak<need:return None,peak,'NO_PROOF'
 d=abs(np.arange(len(a))-z)
 if np.any(((d>max(1,blur//2))&(peak-a<=8*np.finfo(float).eps))|((d>blur)&(a>=peak-.01))):return None,peak,'AMBIGUOUS'
 if z==0 or z==len(a)-1:return max(0.,float(z-8)),peak,'MEASURED'
 own=c[z:z+n];norm=np.sqrt(r*np.dot(own,own))
 left=abs(np.dot(p[1:],own[:-1]))/norm;right=abs(np.dot(p[:-1],own[1:]))/norm
 cur=left-2*peak+right;f=np.clip(.5*(left-right)/cur,-.5,.5) if cur< -1e-12 else 0.
 # Phase-refine only for a coherent single linear-phase delay.
 R=np.fft.rfft(p);C=np.fft.rfft(own);k=np.arange(len(R));sel=(k>=max(1,round(n*.02)))&(k<=round(n*.4))&(abs(R)>abs(R).max()*.075)&(abs(C)>abs(C).max()*.075)
 om=2*np.pi*k[sel]/n;ph=np.unwrap(np.angle(C[sel]*np.conj(R[sel])));weights=abs(R[sel])*abs(C[sel])
 if len(ph)>=8:
  centre=np.average(om,weights=weights);avg=np.average(ph,weights=weights)
  slope=np.sum(weights*(om-centre)*(ph-avg))/np.sum(weights*(om-centre)**2)
  residual=np.sqrt(np.average((ph-avg-slope*(om-centre))**2,weights=weights))
  if residual<.01 and abs(slope)<=.55:f=-slope
 return (None,peak,'OUT_OF_RANGE') if z-8+f<-.5 else (max(0.,z-8+f),peak,'MEASURED')
for fs in [44100,48000,88200,96000,176400,192000]:
 t=np.arange(N);p=chirp(fs,t);scale=.001/max(abs(p));p=(p*scale).astype(np.float32).astype(float);q=np.arange(N+MAX+1)
 for lag in [round(i*.05,2)+base for base in [0,1,63,999,2047,4095,3000,1234,5,123] for i in range(20)]:
  c=(chirp(fs,q-lag)*scale).astype(np.float32).astype(float);g,s,state=estimate(p,c,fs);err=None if g is None else g-lag
  w.writerow([fs,'delay',lag,g,s,state,err,0])
