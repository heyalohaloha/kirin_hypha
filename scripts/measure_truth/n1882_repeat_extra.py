"""Independent extra models for product spread families, separate from actual product."""
import numpy as np,csv,pathlib,sys,math
p=pathlib.Path(sys.argv[1]);rng=np.random.default_rng(188203);rows=[];summary=[]
for fs in (44100,48000,96000,192000):
 n=2048;t=2*np.pi*np.arange(n)/n; z=np.exp(-1j*43*t);s=.125*np.sin(43*t);sigma=10**(-80/20)
 x=.0625*np.sin(43*t)[None,None,:]+rng.normal(0,sigma,(1000,3,n))
 g=20*np.log10(abs(x@z)/abs(s@z))
 # K-weighting here uses same sine bin for gain, so absolute K-coefficient cancels.
 # Unweighted additive noise power is retained as an approximate secondary term.
 lu=10*np.log10(np.mean(x*x,axis=2)/np.mean(s*s))
 residual=x-(2/n)*np.real((x@z)[...,None]*np.conj(z))
 thdn=20*np.log10(np.sqrt(np.mean(residual*residual,axis=2))/.0625*np.sqrt(2))
 truth_thdn=20*np.log10(sigma/(.0625/math.sqrt(2)))
 del x,residual
 # two conditioning histories, three takes in each. Each group independently
 # measures coherent amplitude, then take median difference. Six take spread
 # is not same-condition repeatability and is reported separately.
 quiet=.0625*np.sin(43*t)[None,None,:]+rng.normal(0,sigma,(1000,3,n))
 loud=.05*np.sin(43*t)[None,None,:]+rng.normal(0,sigma,(1000,3,n))
 q=20*np.log10(abs(quiet@z)/abs(s@z));l=20*np.log10(abs(loud@z)/abs(s@z));del quiet,loud
 history=l-q;hist_true=20*np.log10(.05/.0625)
 # SMPTE sidebands (coherent analytical AM). Independent tone projection.
 carrier=400; mod=5;hi=np.sin(carrier*t);signal=.08*(1+.01*np.sin(mod*t))*hi
 x=signal[None,None,:]+rng.normal(0,sigma,(1000,3,n))
 z0=np.exp(-1j*carrier*t); z1=np.exp(-1j*(carrier-mod)*t); z2=np.exp(-1j*(carrier+mod)*t)
 am=20*np.log10((abs(x@z1)+abs(x@z2))/abs(x@z0));del x
 # FOLD one above-Nyquist image projected onto its true folded bin.
 f0=420;harm=3*f0; alias=n-harm;sig=.1*np.sin(f0*t)+.001*np.sin(harm*t)
 x=sig[None,None,:]+rng.normal(0,sigma,(1000,3,n));fold=20*np.log10(abs(x@np.exp(-1j*alias*t))/abs(x@np.exp(-1j*f0*t)));del x
 # Step overshoot, with known 0% response; extrema are noisy and not
 # the product's qualified smoothed response. Physical noise changes peak.
 step=np.r_[np.zeros(30),np.ones(70)];x=step[None,None,:]+rng.normal(0,sigma,(1000,3,100));over=(np.max(x[:,:,30:],axis=2)-1)*100;del x
 for name,obs,truth,limit in [('loudness_transfer_model',lu,20*math.log10(.5),.1),('thdn_residual_model',thdn,truth_thdn,.05),('history_delta_paired_model',history,hist_true,.05),('smpte_am_model',am,-40,.05),('folded_order_model',fold,-40,.05),('step_peak_overshoot_model',over,0,0.1),('gain_change_model',g-20*math.log10(.5),0,.05)]:
  low=np.min(obs,axis=1);mid=np.median(obs,axis=1);hi=np.max(obs,axis=1);spread=hi-low;meas=spread<=limit
  inside=(low<=truth)&(truth<=hi);half=(mid-spread/2<=truth)&(truth<=mid+spread/2);full=(mid-spread<=truth)&(truth<=mid+spread)
  for i in range(1000):rows.append((fs,name,i+1,*obs[i],truth,low[i],mid[i],hi[i],spread[i],limit,int(meas[i]),int(inside[i]),int(half[i]),int(full[i])))
  summary.append((fs,name,1000,int(np.sum(meas)),int(np.sum(inside)),int(np.sum(inside&meas)),int(np.sum(half)),int(np.sum(full)),float(np.max(spread)),float(np.max(spread[spread<.005],initial=0.)),float(np.max(spread[spread<.05],initial=0.))))
for name,rr,h in [('extra-trials.tsv',rows,'rate metric trial take1 take2 take3 truth min median max spread limit measured_model truth_within_observed_range truth_within_median_plusminus_halfspread truth_within_median_plusminus_fullspread'),('extra-summary.tsv',summary,'rate metric trials measured_model true_inside_range true_inside_range_measured true_inside_halfspread true_inside_fullspread largest_spread max_round_zero_2decimal max_round_zero_1decimal')]:
 with (p/name).open('w') as f:w=csv.writer(f,delimiter='\t',lineterminator='\n');w.writerow(h.split());w.writerows(rr)
print('extra independent trials',len(rows),'groups',len(summary),'observed range inside',sum(x[4] for x in summary),'measured',sum(x[3] for x in summary))
