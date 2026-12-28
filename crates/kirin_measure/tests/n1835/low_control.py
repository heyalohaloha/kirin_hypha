"""N1830 low modulation on the actual fixed three-control stimulus layout.
The original one-carrier oracle stays separate. Independent vectorized complex
projection, f32 capture, explicit 2ms/1ms analysis and complex control subtraction.
"""
import csv,sys,hashlib
import numpy as np
from numpy.lib.stride_tricks import sliding_window_view
rates=(44100,48000,88200,96000,176400,192000)
recipes=('identity','gain6','polarity','tanh','asym','clip','half','quant16','quant12','quant3','H2','H3')
def nonlinear(name,x):
 if name=='identity':return x
 if name=='gain6':return x*10**(-6/20)
 if name=='polarity':return -x
 if name=='tanh':return np.tanh(3*x)/3
 if name=='asym':return (np.tanh(4*(x+.12))-np.tanh(.48))/4
 if name=='clip':return np.clip(x,-.15,.15)
 if name=='half':return np.maximum(x,0)
 if name.startswith('quant'):
  k=2**(int(name[5:])-1);return np.round(x*k)/k
 if name=='H2':return x+.2*x*x
 if name=='H3':return x+.6*x*x*x
 raise ValueError(name)
def analyze(rate,parts):
 n=np.arange(rate);l=rate//500;h=rate//1000
 carrier=np.exp(-2j*np.pi*5000*np.arange(l)/rate)*(1-np.cos(2*np.pi*(np.arange(l)+.5)/l))/2
 low=np.exp(-2j*np.pi*60*n/rate)
 env=[]
 for part in parts:
  x=part.astype(float);x=(x-2*np.real(np.mean(x*low)*low.conj())).astype('f4')
  windows=sliding_window_view(x,l)[::h];env.append((2*np.abs(np.einsum('ij,j->i',windows,carrier))/np.sum(abs(carrier))).astype('f4'))
 high,alone,both=env;floor=np.sort(high)[len(high)//2]/32
 def depth(v):return 20*np.log10(max(v)/min(v)) if min(v)>=floor and min(v)>0 else np.inf
 if floor*32<1e-5:return 'no_high_tone_returned_at_5000_hz',None
 if np.max(alone)>=floor:return 'low_tone_alone_reaches_5000_hz',None
 if depth(high)>.2:return 'high_tone_alone_is_not_steady',None
 if not np.isfinite(depth(both)):return 'high_tone_vanishes_under_the_low_tone',None
 n=np.arange(len(high));w=.5-.5*np.cos(2*np.pi*(n+.5)/len(n));e=np.exp(2j*np.pi*60*h/rate*np.arange(1,9)[:,None]*n)
 coeff=2*((e@(both*w))/np.sum(both*w)-(e@(high*w))/np.sum(high*w))
 wave=1+np.real(coeff@np.exp(-2j*np.pi*np.arange(1,9)[:,None]*np.arange(2048)/2048))
 return 'measured',20*np.log10(max(1,np.max(wave))/max(1e-6,min(1,np.min(wave))))
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow('rate level recipe reason value pre_sha post_sha'.split())
for rate in rates:
 n=np.arange(rate+rate//2);hi=10**(-32/20)*np.sin(2*np.pi*5000*n/rate);lo=10**(-12/20)*np.sin(2*np.pi*60*n/rate)
 pre=np.stack((hi,lo,hi+lo)).astype('<f4');sha=hashlib.sha256(pre.tobytes()).hexdigest()
 for level in (-6,-18,-30):
  for recipe in recipes:
   post=nonlinear(recipe,pre.astype(float)*10**(level/20)).astype('<f4');reason,val=analyze(rate,post[:,rate//2:]);w.writerow([rate,level,recipe,reason,val,sha,hashlib.sha256(post.tobytes()).hexdigest()])
 print(rate,file=sys.stderr,flush=True)
