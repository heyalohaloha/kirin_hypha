"""Independent N1832 secondary oracle: shared pink, 8x finite FIR, 10ms MAX M."""
from pathlib import Path
import numpy as np,csv,sys,hashlib,importlib.util
from scipy.signal import lfilter,resample_poly
from common_noise import Noise
from level_fixtures import fixture
sp=importlib.util.spec_from_file_location('reference',sys.argv[1]);t=importlib.util.module_from_spec(sp);sp.loader.exec_module(t)
out=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');out.writerow('rate recipe role second metric value pcm_sha'.split())
coeff=csv.writer(open(sys.argv[2],'w'),delimiter='\t',lineterminator='\n');coeff.writerow('rate stage b0 b1 b2 a0 a1 a2'.split())
def pink(fs):
 n=fs*6;r=Noise(1832+fs);a=np.fromiter((r.gaussian() for _ in range(n//2+1)),dtype=float,count=n//2+1);b=np.fromiter((r.gaussian() for _ in range(n//2+1)),dtype=float,count=n//2+1)
 z=a+1j*b;z[0]=0;z[1:]/=np.sqrt(np.fft.rfftfreq(n,1/fs)[1:]);x=np.fft.irfft(z,n=n);x*=.06/np.sqrt(np.mean(x*x));return np.column_stack([x,np.roll(x,37)]).astype('<f4')
for fs in t.RATES:
 for stage,(b,a) in enumerate(t.coefficients(fs)):coeff.writerow([fs,stage,*b,*a])
 for name in ('sine100','sine1000','sine10000','pink','burst','silence_return','left_only','anti','dc','very_quiet','clip','music_like'):
  pre=pink(fs) if name=='pink' else fixture(fs,name)
  post=(pre.astype(float)*10**(-6/20)).astype('<f4')
  for role,x in [('PRE',pre),('POST',post)]:
   pcmhash=hashlib.sha256(x.tobytes()).hexdigest()
   y=x.astype(float)
   for b,a in t.coefficients(fs):y=lfilter(b,a,y,axis=0)
   p=np.sum(y*y,axis=1);power=np.array([np.mean(p[k:k+round(.4*fs)]) for k in range(0,len(p)-round(.4*fs)+1,round(.01*fs))])
   peak=abs(resample_poly(x.astype(float),8,1,axis=0,window=('kaiser',12)))
   for sec in range(1,7):
    n=sec*fs;count=1+(n-round(.4*fs))//round(.01*fs)
    values={'MAX_M10':t.windowed(power[:count].max()),'TP8_M400':20*np.log10(peak[8*(n-round(.4*fs)):8*n].max()) if peak[8*(n-round(.4*fs)):8*n].max()>0 else None,'TP8_MAX':20*np.log10(peak[:8*n].max()) if peak[:8*n].max()>0 else None}
    for k,v in values.items():out.writerow([fs,name,role,sec,k,v,pcmhash])
 print(fs,file=sys.stderr,flush=True)
