"""Independent 1000 three-capture experiments per estimator. No product code.
Empirical range is min/max, not a confidence interval nor a ± tolerance.
"""
import numpy as np,sys,pathlib,csv,math
p=pathlib.Path(sys.argv[1]);rng=np.random.default_rng(1882)
rows=[];summary=[]
for fs in [44100,48000,96000,192000]:
 # coherent 1024-frame model, driven by known analytic sine and harmonic;
 # sample aperture is controlled and not the product's full windows.
 n=2048;k=43;t=2*np.pi*k*np.arange(n)/n
 src=.125*np.sin(t);base=.5*src
 noise=10**(-80/20)
 x=base[None,None,:]+rng.normal(0,noise,(1000,3,n))
 z=np.exp(-1j*t); ref=np.dot(src,z)
 gain=20*np.log10(np.abs(x@z/ref))
 phase=np.angle(x@z/ref,deg=True)
 rms=20*np.log10(np.sqrt(np.mean(x*x,axis=2)/np.mean(src*src)))
 sp=20*np.log10(np.max(np.abs(x),axis=2)/np.max(np.abs(src)))
 # Distortion model: injected second harmonic, analytic known ratio; recover
 # actual fundamental and harmonic from disjoint orthogonal complex projections.
 h=.001*np.sin(2*t); y=base[None,None,:]+h[None,None,:]+rng.normal(0,noise,(1000,3,n))
 thd=20*np.log10(np.abs(y@(z*z))/np.abs(y@z))
 del y
 # independent timing via known delayed aperiodic waveform, parabolic local peak.
 seq=rng.normal(0,.06,1024);base2=np.roll(seq,1)
 a=base2[None,None,:]+rng.normal(0,noise,(1000,3,len(seq)))
 cor=np.stack([a@np.roll(seq,k) for k in (0,1,2)],axis=2)
 delay=1+.5*(cor[:,:,0]-cor[:,:,2])/(cor[:,:,0]-2*cor[:,:,1]+cor[:,:,2])
 del a
 # Independent -80dBFS noise magnitude; finite-window RMS distribution.
 q=rng.normal(0,noise,(1000,3,n)); floor_db=20*np.log10(np.sqrt(np.mean(q*q,axis=2)));del q
 # 10–90 timing via a known linear 100ms envelope sampled at 1ms with additive noise.
 env=np.linspace(0,1,101);a=env[None,None,:]+rng.normal(0,noise,(1000,3,101))
 def crossing(v):
  k=np.argmax(a>=v,axis=2);lo=np.take_along_axis(a,(k-1)[...,None],axis=2)[...,0];hi=np.take_along_axis(a,k[...,None],axis=2)[...,0]
  return k-1+(v-lo)/(hi-lo)
 timing=crossing(.9)-crossing(.1);del a
 for name,observed,truth,limit in [('amplitude_db',gain,20*math.log10(.5),.05),('phase_deg',phase,0,.5),('rms_transfer_db',rms,20*math.log10(.5),.05),('sample_peak_db',sp,20*math.log10(.5),.05),('harmonic_db',thd,20*math.log10(.001/.0625),.05),('lag_samples',delay,1,1.),('noise_rms_dbfs',floor_db,-80,.05),('crossing_10_90_ms',timing,80,1.)]:
  low=np.min(observed,axis=1);mid=np.median(observed,axis=1);hi=np.max(observed,axis=1);spread=hi-low;meas=spread<=limit
  inside=(low<=truth)&(truth<=hi);half=(mid-spread/2<=truth)&(truth<=mid+spread/2);full=(mid-spread<=truth)&(truth<=mid+spread)
  for i in range(1000):rows.append((fs,name,i+1,*observed[i],truth,low[i],mid[i],hi[i],spread[i],limit,int(meas[i]),int(inside[i]),int(half[i]),int(full[i])))
  summary.append((fs,name,1000,int(np.sum(meas)),int(np.sum(inside)),int(np.sum(inside&meas)),int(np.sum(half)),int(np.sum(full)),float(np.max(spread)),float(np.max(spread[spread<.005],initial=0.)),float(np.max(spread[spread<.05],initial=0.))))
with (p/'trials.tsv').open('w') as f:
 w=csv.writer(f,delimiter='\t',lineterminator='\n');w.writerow('rate metric trial take1 take2 take3 truth min median max spread limit measured_model truth_within_observed_range truth_within_median_plusminus_halfspread truth_within_median_plusminus_fullspread'.split());w.writerows(rows)
with (p/'summary.tsv').open('w') as f:
 w=csv.writer(f,delimiter='\t',lineterminator='\n');w.writerow('rate metric trials measured_model true_inside_range true_inside_range_measured true_inside_halfspread true_inside_fullspread largest_spread max_round_zero_2decimal max_round_zero_1decimal'.split());w.writerows(summary)
print('independent trials',len(rows),'groups',len(summary),'observed range inside',sum(x[4] for x in summary),'measured',sum(x[3] for x in summary))
