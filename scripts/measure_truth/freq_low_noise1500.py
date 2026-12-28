"""Independent exact time-domain Gaussian Hann FFT vs final LOW dB readout mirror."""
import numpy as np,sys
rng=np.random.default_rng(1223)
for fs in [44100,48000,88200,96000,176400,192000]:
 n=(fs*16384+24000)//48000;m=1<<(2*n-1).bit_length();df=fs/m
 t=n/fs; win=np.hanning(n);c=np.sqrt(np.geomspace(20,300,257)[1:]*np.geomspace(20,300,257)[:-1])
 k=(c/df).astype(int);u=c/df-k
 sm=np.zeros(256);raw=np.zeros(256)
 for offset in range(0,1500,20):
  x=rng.standard_normal((min(20,1500-offset),n))*win
  p=abs(np.fft.rfft(x,n=m,axis=1)[:,:int(340/df)+4])**2/np.sum(win**2)
  d=10*np.log10(np.maximum(p,1e-20))
  a,b,v,z=(d[:,k+j] for j in [-1,0,1,2]);out=np.clip(b+.5*u*(v-a+u*(2*a-5*b+4*v-z+u*(3*(b-v)+z-a))),np.minimum(b,v),np.maximum(b,v)+1.5)
  for j,q in enumerate(d):
   i=np.arange(1,len(q)-1);i=i[(q[i-1]<q[i])&(q[i]>=q[i+1])]
   aa,bb,cc=(q[i+u] for u in [-1,0,1]);cu=aa-2*bb+cc;off=np.divide(.5*(aa-cc),cu,out=np.zeros_like(cu),where=cu<0);f=(i+off)*df;L=bb-.25*(aa-cc)*off
   D=np.abs(c[:,None]-f[None,:])*t;M=np.maximum(D,1.5)
   if len(i):out[j]=np.maximum(out[j],np.where((D>1.5)&(f<=340),L-20*np.log10(np.pi*M*(M*M-1)),-300).max(1))
  sm+=np.sum(10**(out/10),axis=0);raw+=np.sum(p[:,k]*(1-u)+p[:,k+1]*u,axis=0)
 for j in range(256):print(fs,j,c[j],10*np.log10(sm[j]/1500),10*np.log10(raw[j]/1500),sep='\t',flush=True)
