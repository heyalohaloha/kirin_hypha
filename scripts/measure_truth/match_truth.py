"""N1751: analytic gain and independent BS.1770 loudness, not product facts.
Generate only synthetic PCM; compare lower-A/ceiling and output gain separately.
"""
import csv,math,sys
from pathlib import Path
import numpy as np
from truth import k_weight,window_power,integrated,loudness
def i_lufs(x,r):
 q=window_power((k_weight(x,r)**2).sum(axis=1),r,.4)
 accepted=q[q>10**((-70+.691)/10)]
 if len(accepted):
  accepted=accepted[accepted>accepted.mean()/10]
 return integrated(q),len(accepted)
def stereo(x,y=None):return np.stack([x,x if y is None else y],axis=1).astype('<f4')
def db_peak(x):return 20*math.log10(float(np.max(np.abs(x))))
def main(path,retain=None):
 if retain:retain.mkdir(parents=True,exist_ok=True)
 with open(path,'w') as f:
  w=csv.writer(f,delimiter='\t',lineterminator='\n')
  w.writerow(['rate','name','requested','a_lufs','b_lufs','a_peak','b_peak','ticks','a_gates','b_gates','physical_ratio'])
  for rate in (44100,48000,96000):
   for label in ('steady','sparse','quiet','mono_playback','crest','start3'):
    sec=3 if label=='start3' else 10
    t=np.arange(rate*sec)/rate
    # All components below 20 kHz. Cosine includes t=0 peak; taper envelope
    # preserves a known analytic amplitude; gain ratio is exact (before f32).
    wave=.1*np.cos(2*np.pi*1000*t)
    if label=='sparse':
     phase=t%2;wave*=np.clip(np.minimum(phase,1.1-phase)/.02,0,1)
    if label=='quiet':wave*=.0003
    if label=='crest':
     # Strong B-only peak, a short burst; A's steady loudness can require
     # positive B gain even though B peak has little room.
     wave+=.72*np.exp(-((t-.35)/.0004)**2)*np.cos(2*np.pi*1000*(t-.35))
    edge=np.clip(np.minimum(t,sec-t)/.02,0,1)
    wave*=edge
    b=stereo(wave)
    if label=='mono_playback':b=stereo(wave,wave*.4)
    for offset in [-3.7,3.7]:
     a=(b.astype(float)*10**(offset/20)).astype('<f4')
     if label=='crest':
      a=stereo(.1*np.cos(2*np.pi*1000*t)*edge*10**(offset/20))
     al,ag=i_lufs(a,rate);bl,bg=i_lufs(b,rate)
     if retain:
      key=f"{rate}-{label}-{offset:+.1f}"
      (retain/(key+"-a.f32")).write_bytes(a.tobytes())
      (retain/(key+"-b.f32")).write_bytes(b.tobytes())
     w.writerow([rate,label,offset,al if al is not None else 'nan',bl if bl is not None else 'nan',20*math.log10(.1*(.0003 if label=='quiet' else 1)*10**(offset/20)) if label=='crest' else db_peak(a),20*math.log10(.82) if label=='crest' else db_peak(b),sec*10,ag,bg,10**(offset/20)])
if __name__=='__main__':main(sys.argv[1],Path(sys.argv[2]) if len(sys.argv)>2 else None)
