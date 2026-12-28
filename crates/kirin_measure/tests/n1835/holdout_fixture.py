import numpy as np,sys
from pathlib import Path
from scipy.signal import butter,sosfreqz
from common_noise import Noise
p=Path(sys.argv[1]);p.mkdir(parents=True,exist_ok=True);fs=int(sys.argv[2]);case=sys.argv[3];pi=int(sys.argv[4]);lev=int(sys.argv[5]);t=np.arange(fs)/fs
a=10**(lev/20);phase=2*np.pi*60*t+pi*np.pi/4;car=2*np.pi*7000*t+.13*pi
x=a*(.25*np.sin(phase)+.0625*np.sin(car))
for take in range(3):
 if case.startswith('move_'):
  hz,d=map(float,case.split('_')[1:]);depth=.03*10**(d/20*np.sin(2*np.pi*hz*t+pi*np.pi/4));y=a*(.25*np.sin(phase)+.0625*(1+depth*np.sin(phase))*np.sin(car))
 elif case=='clip_fixed':y=np.clip(x,-.22,.22)
 elif case=='clip_hard':y=np.clip(x,-.1,.1)
 elif case=='quant16':y=np.round(x*32768)/32768
 elif case.startswith('white_'):y=x+np.array(Noise(1928+fs+take+pi*10).samples(fs,10**(float(case.split('_')[1])/20)))
 elif case=='delay512':y=np.roll(x,512)
 elif case=='eq_fixed':
  sos=butter(1,2500,fs=fs,output='sos');_,z=sosfreqz(sos,worN=[60,7000],fs=fs);y=a*(.25*abs(z[0])*np.sin(phase+np.angle(z[0]))+.0625*abs(z[1])*np.sin(car+np.angle(z[1])))
 else:y=x
 (p/f'post{take+1}.f32').write_bytes(y.astype('<f4').tobytes())
