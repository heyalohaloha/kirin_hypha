"""Fixed-head coefficient-matched TP and independent BS.1770 power/window witness.
4x 48 Hann taps per fixed vendor branch at all six rates; 8x ideal remains separate.
Time index is input consumption (no EOF tail for active snapshot).
"""
import csv,sys,hashlib,math,importlib.util
import numpy as np
from scipy.signal import lfilter
from level_fixtures import fixture
sp=importlib.util.spec_from_file_location('ref',sys.argv[1]);t=importlib.util.module_from_spec(sp);sp.loader.exec_module(t)
rates=t.RATES
names=('sine100','sine1000','sine10000','pink','burst','silence_return','left_only','anti','dc','very_quiet','clip','music_like')
def kernel(factor=4):
 k=np.arange(48,dtype=float);v=.5*(1-np.cos(2*np.pi*k/48))*np.sinc((k-24)/factor)
 return v.astype(np.float32).reshape((-1,factor))
def matched_tp(x,fac=4):
 coeff=kernel(fac)
 out=np.zeros(len(x),dtype=np.float64)
 for phase in range(fac):
  y=np.zeros_like(x,dtype=np.float32)
  for j,k in enumerate(coeff[:,phase]):
   y[j:]+=x[:len(x)-j]*k
  out=np.maximum(out,np.max(abs(y),axis=1))
 return np.maximum(out,np.max(abs(x),axis=1))
def db(x):return 20*math.log10(x) if x>1e-5 else None
def lufs(p,floor=-100):
 if p<=0:return None
 v=-.691+10*math.log10(p);return v if v>floor else None
def windows(p,n,hop):
 x=np.r_[np.zeros(n-hop),p]
 # prefix sums may subtract tiny near-silence from a loud program; explicit window sums preserve floor.
 return np.array([np.mean(x[k:k+n])for k in range(0,len(x)-n+1,hop)])
def safe_max(values):
 v=[q for q in values if q is not None];return max(v)if v else None
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow('rate recipe role second metric value matched_factor pcm_sha'.split())
for fs in rates:
 for name in names:
  pre=fixture(fs,name);post=(pre.astype(float)*10**(-6/20)).astype('<f4')
  for role,x in [('PRE',pre),('POST',post)]:
   sha=hashlib.sha256(x.tobytes()).hexdigest()
   v=matched_tp(x);y=x.astype(float)
   for b,a in t.coefficients(fs):y=lfilter(b,a,y,axis=0)
   power=np.sum(y*y,axis=1);m10=windows(power,fs*4//10,fs//100);s100=windows(power,3*fs,fs//10)
   for sec in range(1,7):
    i=sec*fs;tp=db(float(v[i-fs*4//10:i].max()));maxtp=db(float(v[:i].max()))
    # I gates use complete 400ms and 100ms hop (not zero-padded startup).
    i_lufs=t.integrated(t.window_power(power[:i],fs,.4));maxm=safe_max([lufs(p)for p in m10[:sec*100]]);maxs=safe_max([lufs(p)for p in s100[:sec*10]])
    current_m=lufs(m10[sec*100-1]);current_s=lufs(s100[sec*10-1]);
    # PSR is versioned: keep fixed eeec value separate from newly adopted 3-second true-peak contract.
    peak400=db(float(abs(x[i-fs*4//10:i]).max()));peak3=db(float(v[max(0,i-3*fs):i].max()))
    vals={'TP':tp,'MAX_TP':maxtp,'PLR':maxtp-i_lufs if maxtp is not None and i_lufs is not None else None,'MAX_M':maxm,'MAX_S':maxs,'LUFS_M':current_m,'LUFS_S':current_s,'PSR_FIXED400':peak400-current_s if peak400 is not None and current_s is not None and current_m is not None else None,'PSR_CONTRACT3S':peak3-current_s if sec>=3 and peak3 is not None and current_s is not None else None}
    for k,val in vals.items():w.writerow([fs,name,role,sec,k,val,4,sha])
 print(fs,file=sys.stderr,flush=True)
