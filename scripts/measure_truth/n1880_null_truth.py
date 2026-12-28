"""N1880 mathematical truth; no product DSP imported, synthetic PCM only.
Expected plan cells are not product observations. Absolute meters retain their
own baseline; differences only are zero. Unknown/control-only never imply 0.
"""
import csv,sys,math,hashlib,itertools
from pathlib import Path
import numpy as np
from truth import coefficients,loudness
R=(44100,48000,96000,192000); C=(1,2); MODES=('identity','half','invert','lag1')
def db(x):return 20*math.log10(x)
root=Path(sys.argv[1]); out=Path(sys.argv[2]); out.mkdir(exist_ok=True)
# 4 s steady coherent sine, phase-distinct stereo. Analytic K-weighting from
# reference BS.1770 48k polynomial, retuned via independent truth.py.
data=[]
def add(case,metric,v,w,tol,why):
 data.append([*case,metric,v,w, '' if v is None or w is None else w-v,tol,why])
for fs,ch,mode in itertools.product(R,C,MODES):
 n=np.arange(fs,dtype=np.float64)
 p=np.column_stack([(.125*np.sin(2*np.pi*1000*n/fs+phase)).astype('<f4') for phase in ([0] if ch==1 else [0,math.pi/3])])
 q= p.copy() if mode=='identity' else p*.5 if mode=='half' else -p if mode=='invert' else np.roll(p,1,axis=0)
 a=q if mode!='lag1' else np.roll(q,-1,axis=0)
 case=[fs,ch,mode,hashlib.sha256(p.tobytes()).hexdigest(),hashlib.sha256(q.tobytes()).hexdigest()]
 amp=.125
 gain=.5 if mode=='half' else 1.
 angle=180. if mode=='invert' else 0.
 lag=1 if mode=='lag1' else 0
 # spectrum/phase of actual PCM with mathematical complex projection
 z=np.exp(-2j*np.pi*1000*n/fs); x=z@p; y=z@a; raw=z@q
 power=lambda v:float(np.mean(v.astype('f8')**2))
 add(case,'aligned rms gain dB',db(gain),db(math.sqrt(power(a)/power(p))),.01,'exact same aperture, float32 x0.5')
 add(case,'reference gain expected dB',db(gain),db(abs(y[0]/x[0])),.01,'coherent tone projection')
 raw_phase=float(np.angle(raw[0]/x[0],deg=True))
 if abs(raw_phase+180)<.00001:raw_phase=180.
 add(case,'raw phase degree',angle-360*1000*lag/fs,raw_phase,.1,'division before lag alignment; ±180 equivalent')
 aligned_phase=float(np.angle(y[0]/x[0],deg=True))
 if abs(aligned_phase+180)<.00001:aligned_phase=180.
 add(case,'aligned phase degree',angle,aligned_phase,.1,'phase after removing known lag once')
 add(case,'absolute/sample peak dBFS',db(float(np.max(abs(p)))),db(float(np.max(abs(a)))),.01,'peak difference, sample-domain observed')
 add(case,'RMS dBFS',db(math.sqrt(power(p))),db(math.sqrt(power(a))),.01,'absolute RMS not zero')
 add(case,'TP dBTP ideal',db(amp),db(amp*gain),.2,'analytic sine amplitude; actual product scanner separate')
 w=np.exp(-2j*math.pi*1000/fs); h=1.
 for b,c in coefficients(fs):h*=sum(b[i]*w**i for i in range(len(b)))/sum(c[i]*w**i for i in range(len(c)))
 pre_lu=loudness(ch*amp*amp*.5*abs(h)**2)
 post_lu=loudness(ch*(amp*gain)**2*.5*abs(h)**2)
 for m in ['LUFS-M','LUFS-S','LUFS-I','MAX-M','MAX-S']:
  add(case,m,pre_lu,post_lu,.1,'stationary K gain; after complete aperture, I above both gates')
 add(case,'LRA',0,0,1.,'stationary distribution, no startup windows')
 add(case,'CREST',db(amp)-db(amp/math.sqrt(2)),db(amp*gain)-db(amp*gain/math.sqrt(2)),.1,'sample/analytic steady sine apex')
 add(case,'PSR',db(amp)-pre_lu,db(amp*gain)-post_lu,.2,'same 3s TP minus S')
 add(case,'PLR',db(amp)-pre_lu,db(amp*gain)-post_lu,.2,'session TP minus I')
 add(case,'known delay frames',0,lag,0,'independent construction, not detection evidence')
 add(case,'aligned bit_equal',float(mode in ('identity','lag1')),float(np.array_equal(p.view('u4'),a.view('u4'))),0,'expected equal only identity or exact lag compensation')
 add(case,'stereo correlation',None if ch==1 else .5,None if ch==1 else float(np.corrcoef(a.T)[0,1]),.01,'mono unavailable, stereo analytic cos(pi/3)')
 add(case,'stereo width relative change',None if ch==1 else 0,None if ch==1 else 0,.01,'gain/polarity/delay shared both lanes, ratio unchanged')
 # independent harmonic floors of quantized signals, same distortion ratio
 def hratio(v):
  f=abs(z@v[:,0]); q2=abs((z*z)@v[:,0]); return q2/f
 add(case,'second harmonic amplitude ratio',hratio(p),hratio(a),1e-8,'input quantization floor not numeric THD=0')
 # deterministic non-periodic witness for known integer lag (independent)
 rnd=np.random.default_rng(1880).uniform(-.125,.125,2048).astype('<f4'); n2=len(rnd)
 post=np.zeros(n2+1,dtype='<f4');post[lag:lag+n2]=rnd*gain*(-1 if mode=='invert' else 1)
 est=max(range(2),key=lambda i:abs(float(np.dot(rnd.astype('f8'),post[i:i+n2].astype('f8')))))
 add(case,'nonperiodic estimated lag',lag,est,0,'two independent lag candidates; polarity via signed correlation')
with (out/'signal-math.tsv').open('w') as f:
 w=csv.writer(f,delimiter='\t',lineterminator='\n');w.writerow(['rate','channels','mode','pre_sha','post_sha','metric','PRE_or_expected','POST_or_observed','difference','tolerance','basis']);w.writerows(data)
print('math rows',len(data),'cases',len(data)//len(set(x[5] for x in data)),flush=True)
