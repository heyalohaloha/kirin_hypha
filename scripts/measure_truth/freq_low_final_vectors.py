"""Independent analytic DFT; compressed binary test vectors on temp path."""
import numpy as np
from pathlib import Path
rates=[44100,48000,88200,96000,176400,192000]
def g(x,n):return np.exp(-1j*np.pi*(n-1)*x)*n*np.sinc(n*x)/np.sinc(x)
with open('/tmp/hn1773-final.bin','wb') as out:
 for fs in rates:
  n=(fs*16384+24000)//48000;N=1<<(2*n-1).bit_length();df=fs/N;k=np.arange(0,int(340/df)+4)
  edges=np.geomspace(20,300,257);centers=np.sqrt(edges[1:]*edges[:-1]);lo=np.ceil(edges[:-1]/df).astype(int);hi=np.floor(edges[1:]/df).astype(int)
  def hann(x):return .5*g(x,n)-.25*g(x-1/(n-1),n)-.25*g(x+1/(n-1),n)
  def sine(tones,phase,amp):
   f=k[None,:]*df
   return amp*(np.exp(1j*phase)*hann((f-tones)/fs)-np.exp(-1j*phase)*hann((f+tones)/fs))/1j/((n-1)/2)
  def band(p):
   db=10*np.log10(np.maximum(p,10**-14.4));vals=np.empty((len(p),256))
   for i in range(256):
    l=int(centers[i]/df);u=centers[i]/df-l
    a,b,c,d=(db[:,l+j] for j in [-1,0,1,2])
    v=b+.5*u*(c-a+u*(2*a-5*b+4*c-d+u*(3*(b-c)+d-a)))
    vals[:,i]=np.clip(v,np.minimum(b,c),np.maximum(b,c)+1.5)
   for row in range(len(p)):
    d=db[row];k=np.arange(1,len(d)-1);k=k[(d[k-1]<d[k])&(d[k]>=d[k+1])]
    a,b,c=(d[k+j] for j in [-1,0,1]);cu=a-2*b+c;u=np.divide(.5*(a-c),cu,out=np.zeros_like(cu),where=cu<0)
    f=(k+u)*df;L=b-.25*(a-c)*u;D=np.abs(centers[:,None]-f[None,:])*n/fs
    z=np.maximum(D,1.5);envelope=np.where((D>1.5)&(f[None,:]<=340),L-20*np.log10(np.pi*z*(z*z-1)),-300)
    if len(k):vals[row]=np.maximum(vals[row],envelope.max(axis=1))
   return vals
  for phase in [0,.7]:
   for base in range(80,3201,100):
    tones=np.arange(base,min(3201,base+100))[:,None]/10
    vals=band(np.abs(sine(tones,phase,.25))**2)
    arr=np.concatenate((np.full((len(tones),1),fs),tones,np.zeros_like(tones),np.full_like(tones,phase),np.zeros_like(tones),np.broadcast_to(centers,(len(tones),256)),vals),axis=1).astype('<f4');out.write(arr.tobytes())
  for spacing in [6,12,24]:
   for weakness in [0,10,20]:
    tones=np.array([30.,50.,80.,120.,180.,240.])[:,None];pairs=tones+spacing
    vals=band(np.abs(sine(tones,0,.25)+sine(pairs,.4,.25*10**(-weakness/20)))**2)
    arr=np.concatenate((np.full((len(tones),1),fs),tones,pairs,np.zeros_like(tones),np.full_like(tones,weakness),np.broadcast_to(centers,(len(tones),256)),vals),axis=1).astype('<f4');out.write(arr.tobytes())
