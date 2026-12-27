"""Independent half-open record/snapshot interval truth; no audio player.
An ideal single sample marker has a sinc reconstruction whose maximum equals
the sample. K weighting uses independently derived impulse response.
Long sessions use exact repeated 100 ms *energy* cells, never allocate audio.
"""
import csv,math,sys
import numpy as np
from truth import RATES,impulse,integrated,loudness,loudness_range,k_weight
def run(path):
 with open(path,'w') as f:
  w=csv.writer(f,delimiter='\t',lineterminator='\n')
  w.writerow(['metric','fixture','rate','block','expected','product','tolerance','status','scope'])
  for rate in RATES:
   hop=round(rate*.1)
   h=impulse(rate)
   # Channel weight 1 each; identical stereo isolated sample at 0.9 FS.
   p=np.r_[0.,np.cumsum(h*h)*2*.9**2]
   for duration in [.4,10.]:
    n=round(rate*duration)
    for name,marker in [('before',-1),('first',0),('last',n-1),('after',n)]:
     within=0<=marker<n
     gains=[]
     for start in range(0,n-4*hop+1,hop):
      if not within:energy=0.
      else:
       lo=max(0,min(len(h),start-marker));hi=max(0,min(len(h),start+4*hop-marker))
       energy=p[hi]-p[lo]
      gains.append(energy/(4*hop))
     lufs=integrated(np.asarray(gains))
     for metric,want,tol in [
      ('sample_peak',20*math.log10(.9) if within else None,.01),
      ('true_peak',20*math.log10(.9) if within else None,.2),
      ('lufs_i',lufs,.1),
      ('rms',20*math.log10(.9/math.sqrt(n)) if within else None,.01),
      ('frame_count',n,0)]:
      w.writerow([metric,f'{duration}s-{name}',rate,'half-open',want if want is not None else 'missing','未実行',tol,'UNVERIFIED','independent analytic raw PCM selected interval, actual native/Rust needed'])
   # Actual independent 400ms sine aperture from zero-state input; not a 10s plot value.
   n=4*hop
   src=.1*np.sin(2*np.pi*997*np.arange(n)/rate)
   pre=loudness(np.mean(k_weight(src[:,None],rate)**2))
   post=loudness(np.mean(k_weight((src*10**(-3.7/20))[:,None],rate)**2))
   for key,val,tol in [("SOUND PRE M",pre,.1),("SOUND POST M",post,.1),("SOUND Delta",post-pre,1e-9)]:
    w.writerow([key,"997Hz mono 400ms exact",rate,"400ms",val,"未実行",tol,"UNVERIFIED","independent K-weighted PCM; native join/save not measured"])
   # Use periodic cell energies, not meter energy arrays. Constant amplitude
   # two-region distribution gives known LRA (10 LU) and gate behavior.
   for sec in [600,3600,10800]:
    count=sec*10
    # first/second half -20/-30 LUFS; 100 ms cells are stationary energy.
    e=np.r_[np.full(count//2,10**((-20+.691)/10)),np.full(count-count//2,10**((-30+.691)/10))]
    sumvec=np.r_[0.,np.cumsum(e)]
    mom=(sumvec[4:]-sumvec[:-4])/4
    short=(sumvec[30:]-sumvec[:-30])/30
    i=integrated(mom);lra=loudness_range(short)
    w.writerow(['lufs_i',f'{sec}s energy accumulation',rate,'100ms',i,'未実行',.1,'UNVERIFIED','analytic energy cells/gating, not actual long PCM run'])
    w.writerow(['lra',f'{sec}s energy accumulation',rate,'3sec',lra,'未実行',1.,'UNVERIFIED','independent EBU percentile, real product long run not executed'])
if __name__=='__main__':run(sys.argv[1])
