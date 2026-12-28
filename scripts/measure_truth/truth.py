"""Independent test oracle. No Hypha modules/coefficients imported.
References: ITU-R BS.1770-5 (2023), Annexes 1 and 2;
EBU Tech 3341 (2023), §§2.1–2.9; EBU Tech 3342 (2023), §§3.1,4,5.
VU dynamics are an engineering model evaluated against ticket's target, not an
IEC conformance claim (IEC 60268-17 catalogue only was available).
"""
import math
from functools import lru_cache
import numpy as np

# Freeze before looking at the product; asymmetric TP expressed as signed error.
TOL = {
    "lufs_m": (-0.1, 0.1), "lufs_s": (-0.1, 0.1), "lufs_i": (-0.1, 0.1),
    "lra": (-1.0, 1.0), "true_peak_db": (-0.4, 0.2),
    "sample_peak_db": (-0.01, 0.01), "rms_db": (-0.01, 0.01),
    "crest_db": (-0.1, 0.1), "correlation": (-0.01, 0.01),
    "vu_rise_ms": (-30.0, 30.0),
}
RATES = (44100, 48000, 88200, 96000, 176400, 192000)
BLOCKS = (32, 64, 480, 512, 1024, 2048)
# BS.1770-5 Annex 1 Tables 1–2. Coefficients at Fs=48 kHz only.
STAGES_48 = (
    ([1.53512485958697,-2.69169618940638,1.19839281085285],
     [1.,-1.69065929318241,0.73248077421585]),
    ([1.,-2.,1.], [1.,-1.99004745483398,0.99007225036621]),
)

def db(x, factor=10.0):
    return factor*math.log10(x) if x > 0 and math.isfinite(x) else None

def coefficients(rate):
    """Equal analog prototype from reference digital transfer via inverse and
    forward bilinear transforms (Tustin). Keep exact 48 kHz reference.
    BS.1770-5 Annex 1 Tables 1–2 require equivalent response at other rates.
    Frequency warping is disclosed; test response, not coefficient equality.
    """
    if rate == 48000:
        return [(np.array(b),np.array(a)) for b,a in STAGES_48]
    assert rate in RATES
    stages=[]
    for b,a in STAGES_48:
        z0,p0=np.roots(b),np.roots(a)
        def retune(roots):
            analog=96000*(roots-1)/(roots+1)
            return (2*rate+analog)/(2*rate-analog)
        z,p=retune(z0),retune(p0)
        num,den=np.poly(z).real,np.poly(p).real
        # Match Nyquist asymptote (analog infinite-frequency response).
        gain=np.polyval(b,-1)/np.polyval(a,-1)
        num*=gain*np.polyval(den,-1)/np.polyval(num,-1)
        stages.append((num,den))
    return stages

@lru_cache(maxsize=6)
def impulse(rate):
    h=np.zeros(rate,dtype=np.float64);h[0]=1.
    for b,a in coefficients(rate):
        out=np.empty_like(h)
        x1=x2=y1=y2=0.
        for i,v in enumerate(h):
            y=b[0]*v+b[1]*x1+b[2]*x2-a[1]*y1-a[2]*y2
            out[i]=y;x2,x1=x1,v;y2,y1=y1,y
        h=out
    assert np.abs(h[-max(1,rate//10):]).sum()<1e-10
    return h

def k_weight(x,rate):
    """Independent zero-state convolution of the BS.1770 two-stage impulse.
    Truncate at one second; verify residual sum of impulse tail numerically.
    """
    h=impulse(rate)
    size=1<<(len(x)+len(h)-2).bit_length()
    kernel=np.fft.rfft(h,size)
    return np.stack([np.fft.irfft(np.fft.rfft(c,size)*kernel,size)[:len(c)] for c in x.T],axis=1)

def window_power(power,rate,seconds,hop=.1):
    """BS.1770 Annex 1 equations 1 and 3. Complete windows only."""
    n=round(rate*seconds);h=round(rate*hop)
    if len(power)<n:return np.empty(0)
    # Avoid prefix cancellation for true quiet windows using direct reductions.
    return np.array([power[i:i+n].mean() for i in range(0,len(power)-n+1,h)])

def loudness(power):
    """BS.1770 Annex 1 equation 2; stereo channel weights both 1."""
    if power<=0: return None
    return -0.691+10.0*math.log10(power)

def windowed(power):
    """Momentary and short-term below -70 LUFS are "no value" by contract."""
    value=loudness(power)
    return value if value is not None and value>=-70 else None

def integrated(powers):
    """BS.1770 Annex 1 equations 4–5: absolute then relative gates."""
    absolute=powers[powers>10**((-70+.691)/10)]
    if not len(absolute):return None
    final=absolute[absolute>absolute.mean()/10]
    return loudness(final.mean()) if len(final) else None

def loudness_range(powers):
    """EBU Tech3342 sections 3.1 & 5, nearest percentile (MATLAB reference)."""
    absolute=powers[powers>=10**((-70+.691)/10)]
    if not len(absolute):return None
    gated=absolute[absolute>=absolute.mean()/100]
    if not len(gated):return None
    d=np.sort(10*np.log10(gated))
    return float(d[math.floor(.95*(len(d)-1)+.5)]-d[math.floor(.10*(len(d)-1)+.5)])

def true_peak(x,oversample=16,radius=64):
    """Annex 2: approximate ideal reconstruction, independent 16x band-limited
    interpolation; Lanczos window around each fractional sample. Zero padding
    represents a closed file, not a claim about unknown neighboring audio.
    Recompute at 32x for convergence in critical near-Nyquist cases.
    """
    peak=float(np.max(np.abs(x)))
    offsets=np.arange(-radius,radius+1)
    for k in range(1,oversample):
        t=offsets-k/oversample
        h=np.sinc(t)*np.sinc(t/radius)
        h[np.abs(t)>=radius]=0.
        for chan in x.T:
            peak=max(peak,float(np.max(np.abs(np.convolve(chan,h,mode='full')))))
    return db(peak,20.)

def peak_filter():
    """The meter's declared True Peak interpolator, built here from its formula:
    48 taps, Hanning-windowed sinc, four phases, at every rate up to 192 kHz."""
    j=np.arange(48);m=(j-24)/4
    return (np.sinc(m)*.5*(1-np.cos(2*np.pi*j/48))).astype(np.float32).astype(np.float64)

def window_peak(x,frames):
    """Largest magnitude that interpolator puts out during the last `frames`
    input samples (its output runs 6 samples behind the input)."""
    h=peak_filter();n=len(x);first=n-frames;lead=max(0,first-11)
    peak=0.
    for chan in x.T:
        up=np.zeros(4*(n-lead));up[::4]=chan[lead:]
        y=np.convolve(up,h)[4*(first-lead):4*(n-lead)]
        peak=max(peak,float(np.max(np.abs(y))))
    return peak

def vu_factor(rate):
    """The meter rectifies a 4x reconstruction up to 48 kHz, 2x up to 96 kHz and
    the samples themselves above (B-12470)."""
    return 4 if rate<=48000 else 2 if rate<=96000 else 1

def rectified_mean(x,rate,frames):
    """Mean magnitude, over the last `frames` samples, of the signal rebuilt by
    the declared 8-point Kaiser (beta 4) fractional phases; 4 samples behind."""
    factor=vu_factor(rate);n=len(x)
    padded=np.concatenate([np.zeros(7),x]);first=n-frames
    total=float(np.abs(padded[first+3:n+3]).sum())
    for k in range(1,factor):
        at=np.arange(8)-3-k/factor
        h=np.sinc(at)*np.i0(4*np.sqrt(1-(at/4)**2))/np.i0(4);h/=h.sum()
        total+=float(np.abs(np.correlate(padded[first:n+7],h,mode='valid')).sum())
    return total/(factor*frames)

def ideal_rectified_mean(x,rate,frames,radius=64):
    """The same mean from a long Lanczos reconstruction, for reference only."""
    n=len(x);factor=vu_factor(rate)
    total=float(np.abs(x[n-frames:]).sum())
    offsets=np.arange(-radius,radius+1)
    for k in range(1,factor):
        t=offsets-k/factor
        h=np.sinc(t)*np.sinc(t/radius)
        h[np.abs(t)>=radius]=0.
        full=np.convolve(x[max(0,n-frames-radius):],h,mode='full')
        start=radius+min(radius,n-frames)
        total+=float(np.abs(full[start:start+frames]).sum())
    return total/(factor*frames)

def measure(x,rate,with_tp=True):
    """Input is raw f32 PCM frames; all calculations use its actual quantised bits."""
    assert x.dtype==np.float32 and x.ndim==2 and x.shape[1] in (1,2)
    assert len(x)>0 and np.isfinite(x).all()
    a=x.astype(np.float64)
    maximum=float(np.max(np.abs(a)))
    rms=float(np.sqrt((a*a).mean()))
    y=k_weight(a,rate)
    p=(y*y).sum(axis=1)
    m=window_power(p,rate,.4);s=window_power(p,rate,3.)
    result=dict(sample_peak_db=db(maximum,20),rms_db=db(rms,20),
                crest_db=db(maximum/rms,20) if rms else None,
                lufs_m=windowed(m[-1]) if len(m) else None,
                lufs_s=windowed(s[-1]) if len(s) else None,
                lufs_i=integrated(m),lra=loudness_range(s),
                true_peak_db=true_peak(a) if with_tp else None)
    if a.shape[1]==2:
        # Centered Pearson correlation, and side / (mid+side) energy ratio.
        z=a-a.mean(axis=0);l,r=z.T
        d=math.sqrt(float(np.dot(l,l)*np.dot(r,r)))
        result["correlation"]=float(np.dot(l,r)/d) if d else None
        mid=(l+r)/2;side=(l-r)/2;total=float(np.dot(mid,mid)+np.dot(side,side))
        result["side_fraction"]=float(np.dot(side,side))/total if total else None
    # The following window facts are separately named so a session maximum
    # cannot be mistaken for a meter's most recent aperture.
    recent=a[-round(.4*rate):]
    latest=a[-round(.1*rate):]
    needle=a[-round(.3*rate):]
    stereo_window=a[-round(3*rate):]
    recent_peak=float(np.max(np.abs(recent)))
    recent_rms=float(np.sqrt((recent*recent).mean()))
    result["crest_400ms"]=db(recent_peak/recent_rms,20) if recent_rms else None
    result["rms_400ms_db"]=db(recent_rms,20)
    result["sample_peak_100ms_db"]=db(float(np.max(np.abs(latest))),20)
    result["sample_peak_hold_db"]=db(maximum,20)
    result["vu_live_left"]=vu_channel(a[:,0],rate)
    result["vu_live_right"]=vu_channel(a[:,1],rate) if a.shape[1]==2 else None
    frames=len(needle)
    for side,name in enumerate(("left","right")[:a.shape[1]]):
        for key,mean in (("",rectified_mean),("_ideal",ideal_rectified_mean)):
            result[f"vu_{name}_dbfs{key}"]=db(mean(a[:,side],rate,frames)*math.pi/2,20)
    if a.shape[1]==1: result["vu_right_dbfs"]=None
    if stereo_window.shape[1]==2 and len(stereo_window)==round(3*rate):
        l,r=stereo_window.T
        d=math.sqrt(float(np.dot(l,l)*np.dot(r,r)))
        result["correlation_3s"]=float(np.dot(l,r)/d) if d else None
    result["plr_db"]=result["true_peak_db"]-result["lufs_i"] if result["true_peak_db"] is not None and result["lufs_i"] is not None else None
    # PSR: the True Peak of the same 3 s as S, minus S. "_ideal" is the same
    # window through the 16x reference reconstruction, for reference only.
    result["psr_db"]=result["psr_db_ideal"]=None
    if result["lufs_s"] is not None and len(a)>=round(3*rate):
        frames=round(3*rate);peak=window_peak(a,frames)
        if peak>0:
            result["psr_db"]=db(peak,20)-result["lufs_s"]
            if with_tp: result["psr_db_ideal"]=true_peak(a[-frames:])-result["lufs_s"]
    return result

def vu_step():
    """Reference second-order unit step; derive from 1.25% target overshoot
    and 99% first crossing at 300ms. IEC 60268-17 catalog only; ticket criterion.
    """
    ratio=.0125
    zeta=-math.log(ratio)/math.sqrt(math.pi**2+math.log(ratio)**2)
    def response(t,w):
        omega_d=w*math.sqrt(1-zeta*zeta)
        return 1-math.exp(-zeta*w*t)*(math.cos(omega_d*t)+zeta*w/omega_d*math.sin(omega_d*t))
    lo,hi=0.,20.
    for _ in range(80):
        mid=(lo+hi)/2
        if response(.3,mid)<.99:lo=mid
        else:hi=mid
    w=(lo+hi)/2
    return {"zeta":zeta,"omega":w,"vu_rise_ms":300.,"vu_overshoot_pct":1.25,
            "response_100ms":response(.1,w),"response_300ms":response(.3,w)}


@lru_cache(maxsize=6)
def vu_impulse(rate):
    """Independent zero-order-hold step derivative of derived VU unit-step.
    Two seconds makes the damped response negligible before truncation."""
    q=vu_step();z,w=q["zeta"],q["omega"]
    t=np.arange(2*rate+1,dtype=float)/rate
    b=math.sqrt(1-z*z)
    step=1-np.exp(-z*w*t)*(np.cos(w*b*t)+z/b*np.sin(w*b*t))
    return np.diff(step)

def vu_channel(x,rate):
    # Last state only; bounded history. Rectification and sine calibration
    # are mathematical conventions, not the product's meter readout code.
    h=vu_impulse(rate)
    v=np.abs(x[-min(len(x),len(h)):].astype(float))*math.pi/2
    return db(float(np.dot(v[::-1],h[:len(v)])),20)
