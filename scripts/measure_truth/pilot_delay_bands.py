"""N1778 product pilot correlation mirror vs direct synthetic lag, scipy filter
response group delay independently. No host/native execution."""
import numpy as np, math,csv,sys
from scipy.signal import fftconvolve,lfilter,butter,sosfilt,group_delay,sos2tf
w=csv.writer(sys.stdout,delimiter='\t');w.writerow(['rate','case','lag_truth','estimate','score','result','error_samples','dispersion','valid_bands','band_lo','band_hi','band_spread','new_state'])
N=4096;MAX=8001
def chirp(fs,t):
 k=np.log(.45*fs/100)*fs/(N-1);edge=np.minimum(t,N-1-t);fade=min(.005*fs,(N-1)/2)
 return np.sin(2*np.pi*100*np.expm1(k*np.clip(t,0,N-1)/fs)/k)*(.5-.5*np.cos(np.pi*np.clip(edge/fade,0,1)))
def estimate(p,c,fs):
 n=len(p);r=np.dot(p,p);dots=fftconvolve(c,p[::-1],mode='valid');P=np.r_[0.,np.cumsum(c*c)];power=P[n:]-P[:-n];floor=max(power.max()*1e-12,np.finfo(float).eps)
 a=np.divide(abs(dots),np.sqrt(np.maximum(power,0)*r),out=np.zeros_like(power),where=power>floor);a=np.minimum(a,1)
 z=int(np.argmax(a));peak=a[z];near=int(fs*.005);alone=not np.any((np.abs(np.arange(len(a))-z)>near)&(2*a>peak));need=.25 if peak<.8 and alone else .8;blur=near if peak<.8 and alone else 2
 if peak<need:return None,peak,'NO_PROOF'
 d=abs(np.arange(len(a))-z)
 if np.any(((d>max(1,blur//2))&(peak-a<=8*np.finfo(float).eps))|((d>blur)&(a>=peak-.01))):return None,peak,'AMBIGUOUS'
 if z==0 or z==len(a)-1:return float(z),peak,'MEASURED'
 cur=a[z-1]-2*a[z]+a[z+1];f=np.clip(.5*(a[z-1]-a[z+1])/cur,-.5,.5) if cur< -1e-12 else 0.
 return z+f,peak,'MEASURED'
for fs in [44100,48000,88200,96000,176400,192000]:
 t=np.arange(N);p=chirp(fs,t);scale=.001/max(abs(p));p=(p*scale).astype(np.float32).astype(float);q=np.arange(N+MAX+1)
 for freq in [120,500,1000,2000,6000,10000]:
  for family in ['allpass','minEQ','linearEQ']:
   lag=300;c=(chirp(fs,q-lag)*scale).astype(np.float32).astype(float);omega=2*np.pi*freq/fs;alpha=np.sin(omega)/np.sqrt(2);aa=[1.,-2*np.cos(omega)/(1+alpha),(1-alpha)/(1+alpha)]
   if family=='allpass':bb=aa[::-1]
   elif family=='minEQ':bb,aa=sos2tf(butter(2,freq,fs=fs,output='sos'))
   else:bb=np.hanning(33);bb/=bb.sum();aa=[1.]
   y=lfilter(bb,aa,c).astype(np.float32).astype(float);g,s,state=estimate(p,y,fs);_,gd=group_delay((bb,aa),w=np.geomspace(100,min(.449*fs,18000),100),fs=fs)
   disp=np.ptp(gd)
   ranges=[]
   if g is not None:
    chosen=round(g);own=y[chosen:chosen+N];R=np.fft.rfft(p);C=np.fft.rfft(own);k=np.arange(len(R));
    for fl,fh in [(200,800),(800,3200),(3200,12800)]:
     choose=(k>=np.ceil(fl*N/fs))&(k<=np.floor(fh*N/fs))&(abs(R)>abs(R).max()*.075)&(abs(C)>abs(C).max()*.075)
     x=2*np.pi*k[choose]/N;ph=np.unwrap(np.angle(C[choose]*np.conj(R[choose])));wei=abs(R[choose])*abs(C[choose])
     if len(x)<3:continue
     mx=np.average(x,weights=wei);my=np.average(ph,weights=wei);slope=np.sum(wei*(x-mx)*(ph-my))/np.sum(wei*(x-mx)**2)
     coh=np.average(np.cos(ph-my-slope*(x-mx)),weights=wei)
     if coh>=.8:ranges.append(chosen-slope)
   span=max(ranges)-min(ranges) if len(ranges)>=2 else None
   new='INSUFFICIENT' if len(ranges)<2 else 'FREQ_VARYING' if span>.5 else 'ONE'
   w.writerow([fs,family,lag+(16 if family=='linearEQ' else 0),g,s,state,None if g is None else g-lag-(16 if family=='linearEQ' else 0),disp,len(ranges),min(ranges) if ranges else None,max(ranges) if ranges else None,span,new])
