"""Independent accepted windows: unequal cumulative support is not a matched delta."""
import numpy as np,csv,sys,math
from truth import k_weight,window_power,integrated,windowed
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n')
w.writerow(['rate','channels','pre_total_frames','post_total_frames','shared_frames','pre_I','post_I','unmatched_I_difference_not_delta','shared_pre_I','shared_post_I','shared_I_difference','expected_gain','early_delta_state'])
def metric(x,sr):
    return integrated(window_power(np.sum(k_weight(x,sr)**2,axis=1),sr,.4))
for sr in (44100,48000,88200,96000,176400,192000):
 for ch in (1,2):
  t=np.arange(4*sr)/sr
  a=np.repeat((.2*np.sin(2*np.pi*1000*t))[:,None],ch,axis=1)
  b=a*.25;post=b*10**(-6/20)
  full=metric(np.concatenate([a,b]),sr); late=metric(post,sr); bp=metric(b,sr)
  actual=late-bp
  assert abs(actual+6)<1e-9
  assert abs((late-full)-actual)>0.1
  w.writerow([sr,ch,8*sr,4*sr,4*sr,full,late,late-full,bp,late,actual,-6,'missing until common-window proof'])
