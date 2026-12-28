"""N1826 source from independent analytic definition; exact f32 capture for product."""
import numpy as np,sys,math
from pathlib import Path
from common_noise import Noise
from scipy.signal import butter,sosfilt,resample_poly,firwin
N=1<<17
CASES=['tanh1','tanh3','tanh12','asym1','asym3','asym12','clip','oneclip','half','q16','q12','preEQ_clip','postEQ_clip','preHP_clip','postHP_clip','q3','h2_70','h3_80','delay512','polarity','gain6','identity','cubic','softclip']
def transform(name,x,A):
 if name.startswith('tanh'):return np.tanh(float(name[4:])*x)/float(name[4:])
 if name.startswith('asym'):
  k=float(name[4:]);return (np.tanh(k*(x+.15))-np.tanh(k*.15))/k
 if 'clip' in name and name!='softclip':return np.clip(x,-.15,.15) if name!='oneclip' else np.minimum(x,.15)
 if name=='half':return np.maximum(x,0.)
 if name in ('q16','q12','q3'):
  bits=int(name[1:]); return np.round(x*2**(bits-1))/2**(bits-1)
 if name=='h2_70':return x+2*10**(-70/20)/A*x*x
 if name=='h3_80':return x+4*10**(-80/20)/(A*A)*x*x*x
 if name=='polarity':return -x
 if name=='gain6':return 10**(-6/20)*x
 if name=='cubic':return x+.3*x*x*x
 if name=='softclip':return x/(1+abs(x))
 return x
def filt(name,fs):
 return butter(1,500 if 'HP' in name else 2500,fs=fs,btype='highpass' if 'HP' in name else 'lowpass',output='sos') if ('EQ' in name or 'HP' in name) else None
d=Path(sys.argv[1]);d.mkdir(parents=True,exist_ok=True);fs=int(sys.argv[2]);level=int(sys.argv[3]);name=sys.argv[4];kind=sys.argv[5];delay=float(sys.argv[6]);A=10**(level/20)
t=np.arange(N);L=(N-1)/np.log(.45*fs/10)
def sweep(t):
 fade=np.minimum(np.maximum(0,np.minimum(t,N-1-t))/(.01*fs),1)
 return A*(1-np.cos(np.pi*fade))/2*np.sin(2*np.pi*10*L/fs*np.expm1(t/L))
x=sweep(t);after=np.array([],dtype=np.float64)
if kind in ('hidden','phase'):
 # Product-geometry source normalized by its f32 sampled peak; preserve original physical oracle separately.
 unit=(x/A).astype(np.float32);normal=float(np.max(abs(unit)));issued=(unit.astype(float)*(A/normal)).astype(np.float32)
 (d/'issued-body.f32').write_bytes(issued.tobytes())
 scale=1/normal
else:scale=1.

if kind in ('hidden','phase'):
 lag=128.+(delay if kind=='phase' else .5 if name=='delay_half' else 0.)
 tail_frames=fs//10+256
 tt=np.arange(N+tail_frames)-lag;xx=sweep(tt)*scale
 if kind=='phase':whole=transform(name,xx,A)
 elif name in ('release50','release1000'):whole=xx*(1-.5*np.exp(-np.maximum(tt,0)/fs/(.05 if name=='release50' else 1.)))
 elif name=='gain_step1dB':whole=xx*10**(np.floor(np.maximum(tt,0)/fs)/20)
 elif name=='delay_half':whole=xx
 elif name=='os4_clip':whole=resample_poly(np.clip(sweep(np.arange(4*(N+tail_frames))/4-lag)*scale,-.15,.15),1,4,window=firwin(321,1/4,window=('kaiser',12)))[:N+tail_frames]
 elif name=='preEQ_clip_hidden':whole=np.clip(sosfilt(butter(2,2600,fs=fs,output='sos'),xx),-.15,.15)
 elif name=='preHP30_tanh':whole=np.tanh(4*sosfilt(butter(1,30,fs=fs,btype='highpass',output='sos'),xx))/4
 elif name=='left_distort':whole=np.clip(xx,-.15,.15)
 elif name=='right_distort':whole=np.tanh(2*(xx+.12))/2-np.tanh(.24)/2
 elif name=='dc40_tanh':whole=np.tanh(3*(xx+.01))/3-np.tanh(.03)/3
 else:raise ValueError(name)
 (d/'raw_post.f32').write_bytes(whole.astype('<f4').tobytes())
 k=math.floor(lag+.5)
 y=whole[k:k+N];after=whole[k+N:k+N+fs//10]
else:
 src=x;sos=filt(name,fs)
 if sos is not None and name.startswith('pre'):
  src,zf=sosfilt(sos,src,zi=np.zeros((len(sos),2)))
  after=transform(name,sosfilt(sos,np.zeros(fs//10),zi=zf)[0],A)
 y=transform(name,src,A)
 if sos is not None and name.startswith('post'):
  y,zf=sosfilt(sos,y,zi=np.zeros((len(sos),2)))
  after=sosfilt(sos,np.zeros(fs//10),zi=zf)[0]
# Exact R2 noisy capture sequence: advance all previous cases before the three draws.
if kind in ('-100','-80'):
 noise=int(kind)
 idx=[(lev,r) for lev in (-6,-18,-30) for r in CASES].index((level,name))
 ys=[y+np.array(Noise(1946000+fs*7+take*17-noise).samples(N,10**(noise/20))) for take in range(3)]
 # Three independently generated, separate quiet observations, no fabricated
 # evidence for real hardware. Known stationary synthetic background only.
 quiet=[np.array(Noise(222900+fs+idx+noise+take*37).samples(fs//2,10**(noise/20))) for take in range(3)]
else:
 ys=[y]*3;quiet=[np.zeros(fs//2)]*3
(d/'pre.f32').write_bytes(x.astype('<f4').tobytes());(d/'after.f32').write_bytes(after.astype('<f4').tobytes())
for i,(post,q) in enumerate(zip(ys,quiet),1):
 (d/f'post{i}.f32').write_bytes(post.astype('<f4').tobytes())
 (d/f'quiet{i}.f32').write_bytes(q.astype('<f4').tobytes())
