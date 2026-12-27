"""Independent N1831 transfer source; exact coherent 2s dwell, first4096 exported."""
import numpy as np,sys
from scipy.signal import butter,sosfreqz
from pathlib import Path
C=[('gain_r0',0),('gain_r0.1',.1),('gain_r1',1),('gain_r6',6),('delay0',0),('delay1',1),('delay_half',.5),('delay1ms','ms'),('right_invert',-1),('right_lowcut',100),('width0',0),('width50',.5),('width150',1.5),('right_silent',0),('left_silent',0),('both_silent',0),('delay_3s','long')]
def matrix(name,x,fs,f):
 a=1+0j; b=1+0j
 if name.startswith('gain'):b=10**(x/20)
 elif name.startswith('delay'):
  d=fs/1000 if x=='ms' else 3*fs if x=='long' else x
  b=np.exp(-2j*np.pi*f*d/fs)
 elif name=='right_invert':b=-1
 elif name=='right_lowcut':
  # known analog first order high-pass discretized by bilinear transform at this fs.
  sos=butter(1,x,btype='highpass',fs=fs,output='sos');_,h=sosfreqz(sos,worN=[f],fs=fs);b=h[0]
 elif name.startswith('width'):return np.array([[(1+x)/2,(1-x)/2],[(1-x)/2,(1+x)/2]],complex)
 elif name=='right_silent':b=0
 elif name=='left_silent':a=0
 elif name=='both_silent':a=b=0
 return np.array([[a,0],[0,b]],complex)
if __name__=='__main__':
 d=Path(sys.argv[1]);d.mkdir(parents=True,exist_ok=True);fs=int(sys.argv[2]);name=sys.argv[3];f=float(sys.argv[4]);v=dict(C)[name];H=matrix(name,v,fs,f)
 t=np.arange(4096)/fs; z=np.exp(2j*np.pi*f*t)
 for basis in ('LR','MS'):
  for j in range(2):
   inp=np.eye(2)[:,j] if basis=='LR' else np.array([1.,1. if j==0 else -1.])
   out=H@inp
   pcm=np.column_stack([.25*z.imag,.25*(out[0]*z).imag,.25*(out[1]*z).imag]).astype('<f4')
   (d/f'{basis}-{j}.f32').write_bytes(pcm.tobytes())
