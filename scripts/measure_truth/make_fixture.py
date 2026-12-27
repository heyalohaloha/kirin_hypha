"""Deterministic stereo synthetic inputs; generate one recipe at a time.
Never copy source music. f32 little-endian interleaved bytes + JSON receipt.
"""
import argparse,hashlib,json,math
from pathlib import Path
import numpy as np
from truth import measure,RATES,BLOCKS,TOL,vu_step

def sine(rate, seconds, hz, peak_db, phase=0.):
    t=np.arange(round(rate*seconds),dtype=np.float64)/rate
    return np.sin(2*np.pi*hz*t+phase)*10**(peak_db/20)

def stereo(s,right=None):return np.stack([s,s if right is None else right],axis=1).astype('<f4')

def recipe(name,rate):
    if name.startswith('tone'):
        return stereo(sine(rate,3.2,1000,float(name.split('_')[1])))
    if name=='997':return stereo(sine(rate,3.2,997,-23))
    if name=='dual':
        return stereo(sine(rate,3.2,997,-27)+sine(rate,3.2,1500,-30))
    if name.startswith('ebu'):
        # EBU Tech3341 §2.9 Table 1, stereo tone cases 1–5, 9 and 12.
        # Long 20–100 s raw files are generated on demand.
        layouts={'ebu1':[(20,-23)],'ebu2':[(20,-33)],
                 'ebu3':[(10,-36),(60,-23),(10,-36)],
                 'ebu4':[(10,-72),(10,-36),(60,-23),(10,-36),(10,-72)],
                 'ebu5':[(20,-26),(20.1,-20),(20,-26)],
                 'ebu9':[(1.34,-20),(1.66,-30)]*5,
                 'ebu12':[(.18,-20),(.22,-30)]*25}
        return stereo(np.concatenate([sine(rate,d,1000,l) for d,l in layouts[name]]))
    if name.startswith('standard_tp'):
        case=int(name[len('standard_tp'):])
        divisor,phase,amp={15:(4,0,.5),16:(4,45,.5),17:(6,60,.5),
                           18:(8,67.5,.5),19:(4,45,1.41)}[case]
        s=sine(rate,.2,rate/divisor,20*math.log10(amp),math.radians(phase))
        edge=round(.01*rate)
        taper=.5-.5*np.cos(np.pi*np.arange(edge)/edge)
        s[:edge]*=taper;s[-edge:]*=taper[::-1]
        return stereo(s)
    if name.startswith('tp'):
        s=sine(rate,.2,rate/4,-1,math.radians(float(name[2:])))
        # Smooth 10ms boundaries: the test probes the known steady intersample
        # peak, not a file-start impulse caused by abruptly starting at phase.
        edge=round(.01*rate)
        taper=.5-.5*np.cos(np.pi*np.arange(edge)/edge)
        s[:edge]*=taper;s[-edge:]*=taper[::-1]
        return stereo(s)
    if name=='left':
        s=sine(rate,3.2,1000,-23);return stereo(s,np.zeros_like(s))
    if name=='anti':
        s=sine(rate,3.2,1000,-23);return stereo(s,-s)
    if name=='center':return stereo(sine(rate,3.2,1000,-23))
    if name=='silence':return np.zeros((round(3.2*rate),2),dtype='<f4')
    if name=='impulse':
        a=np.zeros((rate,2),dtype='<f4');a[rate//2,0]=1.;return a
    if name=='quiet_right':return stereo(sine(rate,3.2,1000,-23),sine(rate,3.2,1000,-120))
    if name=='noise':
        a=np.random.default_rng(1750).uniform(-.1,.1,(round(3.2*rate),2));return a.astype('<f4')
    if name=='noise035':
        # The same noise, band-limited to 0.35 fs: the case judged for true peak.
        a=recipe('noise',rate).astype(np.float64);n=len(a)
        f=np.fft.rfft(a,axis=0);f[int(0.35*n)+1:]=0
        return np.fft.irfft(f,n,axis=0).astype('<f4')
    if name.startswith('lra'):
        # EBU Tech3342 §4 table 1 cases 1–4; independent synthesis.
        levels={'lra10':[-20,-30],'lra5':[-20,-15],'lra20':[-40,-20],
                'lra15':[-50,-35,-20,-35,-50]}[name]
        return stereo(np.concatenate([sine(rate,20,1000,l) for l in levels]))
    if name=='step':
        return stereo(np.concatenate([sine(rate,2,1000,-24),np.zeros(rate),sine(rate,2,1000,-34)]))
    if name=='music':
        t=np.arange(round(4*rate))/rate
        envelope=.05+.3*(.5+.5*np.sin(2*np.pi*.7*t))
        return stereo(envelope*np.sin(2*np.pi*220*t),envelope*np.sin(2*np.pi*330*t))
    raise ValueError(name)

def generate(name,rate,block,out,with_tp):
    x=recipe(name,rate)
    expected=measure(x,rate,with_tp)
    key=f"{name}-{rate}-{block}"
    content=x.astype('<f4',copy=False).tobytes()
    (out/(key+'.f32')).write_bytes(content)
    data=dict(name=name,rate=rate,block=block,frames=len(x),channels=2,
              sha256=hashlib.sha256(content).hexdigest(),expected=expected,tolerance=TOL,
              truth_scope="independent numeric oracle only", vu_reference=vu_step())
    (out/(key+'.json')).write_text(json.dumps(data,indent=2,allow_nan=False)+'\n')
    return data

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('name');p.add_argument('rate',type=int,choices=RATES)
    p.add_argument('block',type=int,choices=BLOCKS);p.add_argument('out',type=Path)
    p.add_argument('--no-tp',action='store_true');a=p.parse_args()
    a.out.mkdir(parents=True,exist_ok=True)
    print(json.dumps(generate(a.name,a.rate,a.block,a.out,not a.no_tp),allow_nan=False))
