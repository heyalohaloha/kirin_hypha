"""N1832 independent level oracle with retained K-filter state across block boundaries.
Use actual float32 bits. No product execution, no SHARP approximation masquerading as true result.
BS.1770 published 48k coefficients + independently documented prewarped retuning from N1750 tool.
"""
import numpy as np,sys,csv,hashlib,math,importlib.util
from scipy.signal import lfilter,resample_poly
spec=importlib.util.spec_from_file_location('truth',sys.argv[1]);t=importlib.util.module_from_spec(spec);spec.loader.exec_module(t)
R=t.RATES; BLOCK=[32,512,2048];C=['pink']
def db(v):return 20*np.log10(v) if v>0 else None
from level_fixtures import fixture
def filter_block(x,fs,bsize):
 # Carry delay state in each exact stage and channel, no reset at host block boundaries.
 a=x.astype(np.float64);out=np.empty_like(a);st=t.coefficients(fs);state=[np.zeros((max(len(a0),len(b0))-1,2)) for b0,a0 in st]
 for i in range(0,len(a),bsize):
  y=a[i:i+bsize]
  for j,(b,c) in enumerate(st):y,state[j]=lfilter(b,c,y,axis=0,zi=state[j])
  out[i:i+bsize]=y
 return out
def tpstream(x,fs):
 # 8x rational finite-file reconstruction; no product 4x or 2x claim.
 y=resample_poly(x.astype(float),8,1,axis=0,window=('kaiser',12));return abs(y)
def values(x,y,z,fs,n):
 x0=x[:n].astype(float);f=x0[-fs//10:];v=x0[-3*fs//10:];c=x0[-4*fs//10:];h=x0[-min(n,3*fs):];p=np.sum(y[:n]**2,axis=1)
 m=t.window_power(p,fs,.4);s=t.window_power(p,fs,3);mi=t.windowed(m[-1]) if len(m) else None;si=t.windowed(s[-1]) if len(s) else None
 integ=t.integrated(m);lra=t.loudness_range(s);peak=db(float(np.max(abs(f))));peak_h=db(float(np.max(abs(x0))));tp=db(float(np.max(z[8*(n-4*fs//10):8*n])));tp_h=db(float(np.max(z[:8*n])));tp3=db(float(np.max(z[8*max(0,n-3*fs):8*n]))) if n>=3*fs else None
 le=np.sum(h[:,0]**2);re=np.sum(h[:,1]**2);cr=np.sum(h[:,0]*h[:,1]);corr=float(cr/np.sqrt(le*re)) if n>=3*fs and le>0 and re>0 else None
 rms=db(float(np.sqrt(np.mean(c*c))));crest=db(float(np.max(abs(c))))-rms if rms is not None else None
 return {'VU_L':db(float(np.mean(abs(v[:,0])))*np.pi/2),'VU_R':db(float(np.mean(abs(v[:,1])))*np.pi/2),'PEAK':peak,'PEAK_HOLD':peak_h,'TP':tp,'MAX_TP':tp_h,'LUFS_M_raw':t.loudness(m[-1]) if len(m) else None,'LUFS_S_raw':t.loudness(s[-1]) if len(s) else None,'LUFS_M':mi,'LUFS_S':si,'LUFS_I':integ,'LRA':lra,'CREST':crest,'PSR':tp3-si if tp3 is not None and si is not None else None,'PLR':tp_h-integ if tp_h is not None and integ is not None else None,'CORR':corr,'MAX_M':max([a for v in m if (a:=t.windowed(v)) is not None],default=None),'MAX_S':max([a for v in s if (a:=t.windowed(v)) is not None],default=None),'SHARP':None}
def unit(k,role):
 if k=='CORR':return 'unitless'
 if k=='SHARP':return 'acum'
 if k=='LRA' or k.startswith('LUFS') and role=='DELTA':return 'LU'
 if k.startswith('LUFS') or k in ('MAX_M','MAX_S'):return 'LUFS'
 if 'TP' in k and role!='DELTA':return 'dBTP'
 if k.startswith(('VU','PEAK')) and role!='DELTA':return 'dBFS'
 return 'dB'
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow('rate fixture block second role metric unit expected state pcm_sha native_actual'.split())
d=csv.writer(open(sys.argv[2],'w'),delimiter='\t',lineterminator='\n');d.writerow('rate fixture role block input_bits_equal K_filtered_max_abs_difference K_filtered_bit_equal'.split())
for fs in R:
 for name in C:
  pre=fixture(fs,name);post=(pre.astype(float)*10**(-6/20)).astype('<f4');results={}
  for role,x in [('PRE',pre),('POST',post)]:
   sha=hashlib.sha256(x.tobytes()).hexdigest();z=tpstream(x,fs);base=filter_block(x,fs,len(x))
   for b in BLOCK:
    y=filter_block(x,fs,b);diff=float(np.max(abs(y-base)));d.writerow([fs,name,role,b,True,diff,np.array_equal(y,base)])
    for sec in range(1,7):
     vals=values(x,y,z,fs,sec*fs);results[(role,b,sec)]=vals
     for metric,v in vals.items():
      why='independent expected' if v is not None else 'SHARP needs normative independent loudness-band implementation' if metric=='SHARP' else 'undefined/floor or incomplete window'
      w.writerow([fs,name,b,sec,role,metric,unit(metric,role),v,why,sha,''])
  for b in BLOCK:
   for sec in range(1,7):
    a=results[('PRE',b,sec)];z=results[('POST',b,sec)]
    for k in a:
     value=z[k]-a[k] if a[k] is not None and z[k] is not None else None
     w.writerow([fs,name,b,sec,'DELTA',k,unit(k,'DELTA'),value,'raw POST-PRE independent; dual same-window only' if value is not None else 'missing same-window evidence','', ''])
 print(fs,file=sys.stderr,flush=True)
