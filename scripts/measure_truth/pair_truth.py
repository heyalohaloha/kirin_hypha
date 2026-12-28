"""Controlled mono PRE/POST pairs and known delay. These are synthetic input
vectors, not consent to emit a test signal or evidence of a native DAW run."""
import argparse,hashlib,json,math
from pathlib import Path
import numpy as np
from truth import measure,db,RATES
from analysis_truth import spectrum_bands,attack_10_90

def save(out,name,rate,pre,post,expected):
    f={}
    for label,x in [('pre',pre),('post',post)]:
        b=np.asarray(x,dtype='<f4').tobytes();(out/(name+'.'+label+'.f32')).write_bytes(b)
        f[label+'_sha256']=hashlib.sha256(b).hexdigest()
    d=dict(kind=name.split('-')[0],name=name,rate=rate,expected=expected,**f)
    (out/(name+'.pair.json')).write_text(json.dumps(d,indent=2,allow_nan=False)+'\n')
    return d

def power(x):return float(np.dot(x.astype(float),x.astype(float))/len(x))
def tone_amplitude(x,hz,rate):
    # Projection onto the explicit analytic sine/cosine, not product FFT.
    phase=2*np.pi*hz*np.arange(len(x))/rate
    return 2*math.hypot(float(np.dot(x,np.cos(phase))),float(np.dot(x,np.sin(phase))))/len(x)

def make(out,rate):
    out.mkdir(parents=True,exist_ok=True)
    t=np.arange(rate,dtype=float)/rate
    pre=(.125*np.sin(2*np.pi*1000*t)).astype(np.float32)
    for name,post in [
        ('gain',(pre.astype(float)*10**(-3.7/20)).astype(np.float32)),
        ('harmonic',(.125*.8*np.sin(2*np.pi*1000*t)+.002*np.sin(2*np.pi*2000*t)).astype(np.float32))]:
        xx=measure(pre[:,None],rate,False);yy=measure(post[:,None],rate,False)
        fundamental=tone_amplitude(post,1000,rate)
        second=tone_amplitude(post,2000,rate)
        e=dict(pre_peak_dbfs=db(float(np.max(np.abs(pre))),20),
               static_gain_db=db(power(post)/power(pre)),
               fundamental_gain_db=db(fundamental/tone_amplitude(pre,1000,rate),20),
               thd_db=db(second/fundamental,20) if name=='harmonic' else None,
               pre_lufs_m=xx["lufs_m"],post_lufs_m=yy["lufs_m"],
               delta_lu=yy["lufs_m"]-xx["lufs_m"])
        if name=='gain':
            e['spectrum_full']=spectrum_bands(pre,rate,False)
        save(out,f'{name}-{rate}',rate,pre,post,e)
    s=(.125*np.sin(2*np.pi*60*t)).astype('f4')
    save(out,f'spectrumlow-{rate}',rate,s,s,{'spectrum_low':spectrum_bands(s,rate,True)})
    env=np.r_[np.zeros(rate//100),np.linspace(0,1,rate//100+1),np.ones(rate//100)].astype('f4')
    save(out,f'attack-{rate}',rate,env,env,{'attack_ms_10_90':attack_10_90(env,rate)})
    # Independent integer shift of a non-repeating deterministic signal.
    pre=np.random.default_rng(1750).uniform(-.125,.125,2048).astype(np.float32)
    for lag in (1,63,4096):
        post=np.zeros(len(pre)+8192,dtype=np.float32)
        post[lag:lag+len(pre)]=pre
        save(out,f'delay-{rate}-{lag}',rate,pre,post,{'lag_samples':lag})

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('out',type=Path);p.add_argument('--rate',type=int,action='append',choices=RATES);a=p.parse_args()
    for r in a.rate or RATES:make(a.out,r)
