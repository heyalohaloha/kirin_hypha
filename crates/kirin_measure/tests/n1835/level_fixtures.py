"""Original independent N1832 recipe, emit exact f32 bits on demand."""
import numpy as np,sys,hashlib
from common_noise import Noise
from pathlib import Path
def fixture(fs,name):
 x=np.arange(6*fs)/fs; a=.1*np.sin(2*np.pi*1000*x);b=a.copy()
 if name.startswith('sine'):a=.1*np.sin(2*np.pi*float(name[4:])*x);b=a.copy()
 elif name=='pink':
  n=len(x);rng=Noise(1832+fs);f=np.fft.rfftfreq(n,1/fs);re=np.fromiter((rng.gaussian() for _ in f),dtype=float,count=len(f));im=np.fromiter((rng.gaussian() for _ in f),dtype=float,count=len(f));z=re+1j*im;z[0]=0;z[1:]/=np.sqrt(f[1:]);a=np.fft.irfft(z,n=n);a*=.06/np.sqrt(np.mean(a*a));b=np.roll(a,37)
 elif name=='burst':a*=((x%1)>.8);b=a.copy()
 elif name=='silence_return':a[x<3]=0;b=a.copy()
 elif name=='left_only':b*=0
 elif name=='anti':b=-a
 elif name=='dc':a+=.01;b=a.copy()
 elif name=='very_quiet':a=10**(-70/20)*np.sin(2*np.pi*1000*x);b=a.copy()
 elif name=='clip':a=np.clip(1.4*np.sin(2*np.pi*997*x),-1,1);b=a.copy()
 elif name=='music_like':
  a=.04*np.sin(2*np.pi*83*x)*(1+.7*np.sin(2*np.pi*2*x))+.05*np.sin(2*np.pi*997*x)+.03*np.sin(2*np.pi*3200*x)*(1+np.sin(2*np.pi*.5*x));b=.9*a+.02*np.sin(2*np.pi*491*x)
 return np.column_stack([a,b]).astype('<f4')
if __name__=='__main__':
    target=Path(sys.argv[1]);target.mkdir(parents=True,exist_ok=True)
    rate=int(sys.argv[2]);recipe=sys.argv[3];pre=fixture(rate,recipe)
    post=(pre.astype(float)*10**(-6/20)).astype('<f4')
    for name,pcm in [('PRE',pre),('POST',post)]:
        raw=pcm.tobytes();(target/(name+'.f32')).write_bytes(raw)
        print(name,hashlib.sha256(raw).hexdigest())
