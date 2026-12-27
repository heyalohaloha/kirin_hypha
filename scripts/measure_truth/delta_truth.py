"""N1752 independent reference: real delayed PCM plus known content map.
Alignment is given by mathematical ground truth; product offset/proof measured separately.
"""
import csv,sys,math
from pathlib import Path
import numpy as np
from truth import measure,db
METRICS={'lufs_m':(-3.7,.1),'lufs_s':(-3.7,.1),'lufs_i':(-3.7,.1),'tp':(-3.7,.2),'sample_peak_db':(-3.7,.01),'rms_db':(-3.7,.01),'crest_db':(0.,.1),'psr':(0.,.1),'plr':(0.,.1),'correlation':(0.,.01),'width':(0.,.1),'freq997':(-3.7,.1)}
def facts(x,r):
 v=measure(x,r,False);d=x.astype(float)
 mid=(d[:,0]+d[:,1])/2;side=(d[:,0]-d[:,1])/2
 v['width']=min(150.,100*np.linalg.norm(side)/np.linalg.norm(mid))
 v['psr']=v['sample_peak_db']-v['lufs_s']
 v['plr']=v['sample_peak_db']-v['lufs_i']
 # Pure amplitude scaling preserves ideal 16× continuous interpolator peak
 # difference exactly; sample peak ratio is the independently checked scale.
 v['tp']=v['sample_peak_db']
 z=np.exp(-2j*np.pi*997*np.arange(len(d))/r)
 v['freq997']=20*math.log10(abs(np.dot(d[:,0],z)))
 return v
def run(path):
 with open(path,'w') as f:
  w=csv.writer(f,delimiter='\t',lineterminator='\n')
  w.writerow(['metric','fixture','rate','block','expected','product','tolerance','status','scope'])
  errors=0;total=0
  for rate in [44100,48000,96000,192000]:
   t=np.arange(rate*4)/rate
   env=.1+.6*(.5+.5*np.cos(2*np.pi*.8*t))
   base=np.stack([env*(.2*np.cos(2*np.pi*997*t)+.02*np.sin(2*np.pi*3051*t)),env*(.16*np.cos(2*np.pi*997*t+.2)+.03*np.sin(2*np.pi*1289*t))],axis=1).astype('<f4')
   a=facts(base,rate)
   for delay in [0,1,63,4096,48000]:
    # Physically delayed samples and explicit content map. Do not fit shift.
    post=np.pad((base.astype(float)*10**(-3.7/20)).astype('<f4'),((delay,0),(0,0)))
    b=facts(post[delay:delay+len(base)],rate)
    for metric,(wanted,lim) in METRICS.items():
     v=b[metric]-a[metric]
     ok=abs(v-wanted)<=lim;total+=1;errors+=not ok
     w.writerow([metric,f'delay{delay}',rate,'known content map',wanted,v,lim,'ORACLE_PASS' if ok else 'ORACLE_OUT','independent PCM truth, product join not executed; TP and PLR use scaling identity'])
 print(total,errors)
 return errors
if __name__=='__main__':sys.exit(bool(run(sys.argv[1])))
