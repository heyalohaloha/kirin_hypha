"""Independent 1ms overlap error model; synthetic signals only, not audio captured from users."""
import numpy as np, math,csv,sys
rng=np.random.default_rng(18860747);rates=(44100,48000,88200,96000,176400,192000)
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n')
w.writerow(['case','rate','family','overhang_frames','overhang_ms','true_peak_proxy','overlap_peak_proxy','PSR_error_dB','max_remaining_seconds','max_100ms_display_count'])
signals={}
for sr in rates:
 t=np.arange(5*sr)/sr
 for family in ('drum','voice','mix'):
  if family=='drum': x=(np.sin(2*np.pi*57*t)+.25*np.sin(2*np.pi*1751*t))*np.exp(-50*np.mod(t,.375))
  elif family=='voice': x=(.8*np.sin(2*np.pi*151*t)+.25*np.sin(2*np.pi*302*t+.2)+.1*np.sin(2*np.pi*907*t))*np.maximum(0,np.sin(2*np.pi*.8*t))**.6
  else: x=.3*np.sin(2*np.pi*213*t)+.2*np.sin(2*np.pi*1703*t)+.12*np.sin(2*np.pi*79*t)+.07*rng.standard_normal(len(t))
  signals[sr,family]=np.abs(x)
for i in range(1000):
 sr=rates[i%6];family=('artificial','drum','voice','mix')[(i//6)%4];cap=math.ceil(sr/1000);spill=int(rng.integers(0,cap))
 if family=='artificial':
  true=10**(-rng.uniform(0,70)/20);outside=10**(-rng.uniform(0,70)/20) if spill else 0.
 else:
  v=signals[sr,family];a=int(rng.integers(cap,2*sr));true=float(v[a:a+3*sr].max());outside=float(v[a-spill:a].max()) if spill else 0.
 peak=max(true,outside);diff=20*math.log10(peak/true);assert spill/sr<.001
 remaining=(cap-spill)/sr if diff>0 else 0.
 assert remaining<=.001023
 w.writerow([i,sr,family,spill,spill*1000/sr,true,peak,diff,remaining,int(diff>0)])
