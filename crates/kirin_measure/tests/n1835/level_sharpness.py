"""Public MoSQITo 1.2.1 ISO532-1 / DIN45692 independent LR sharpness endpoints.
Input convention 1 sample normalized = 1 Pa (not physical listening SPL). Preserve
channel-independent arithmetic mean, not audio summing; 48k independent resampler.
"""
import importlib.metadata,sys,csv,hashlib,math
from pathlib import Path
import numpy as np
from scipy.signal import resample_poly
from mosqito.sq_metrics.loudness.loudness_zwtv.loudness_zwtv import loudness_zwtv
from mosqito.sq_metrics.sharpness.sharpness_din.sharpness_din_from_loudness import sharpness_din_from_loudness
from level_fixtures import fixture
assert importlib.metadata.version('mosqito')=='1.2.1'
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow('rate recipe role second mode value source_sha model'.split())
rates=(44100,48000,88200,96000,176400,192000)
names=('sine100','sine1000','sine10000','pink','burst','silence_return','left_only','anti','dc','very_quiet','clip','music_like')
def endpoint(a,rate):
 if np.max(abs(a))==0:return np.zeros(6)
 if rate!=48000:
  g=math.gcd(rate,48000);a=resample_poly(a.astype(float),48000//g,rate//g,window=('kaiser',12))
 nn,sp,_,_=loudness_zwtv(a,48000,field_type='free')
 with np.errstate(invalid='ignore',divide='ignore'):
  s=np.atleast_1d(sharpness_din_from_loudness(nn,sp,weighting='din'))
 # DIN product's <0.1 sone no value displayed as zero by phase_d, record only independent scalar.
 s=np.where(nn<.1,0.,s)
 return np.array([s[k*500-1] if k*500<=len(s) and math.isfinite(s[k*500-1]) else np.nan for k in range(1,7)])
for rate in rates:
 if len(sys.argv)>1 and int(sys.argv[1])!=rate:continue
 for name in names:
  pre=fixture(rate,name);post=(pre.astype(float)*10**(-6/20)).astype('<f4')
  for role,x in [('PRE',pre),('POST',post)]:
   sha=hashlib.sha256(x.tobytes()).hexdigest();a=x[:,0].astype(float);b=x[:,1].astype(float)
   l=endpoint(a,rate);r=l if np.array_equal(a,b)or np.array_equal(a,-b)else endpoint(b,rate)
   for sec,v in enumerate((l+r)/2,1):w.writerow([rate,name,role,sec,'LR',v if math.isfinite(v)else '',sha,'MoSQITo 1.2.1; independent 48k resampling; exact endpoint'])
  print(rate,name,flush=True,file=sys.stderr)
