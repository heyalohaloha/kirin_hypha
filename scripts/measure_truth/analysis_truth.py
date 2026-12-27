"""Independent frequency, phase, gain-transition and stereo identities.
No claim that a proprietary display metric uses the same definition until its
source is mapped. All synthetic samples are closed-form or seeded."""
import math
import numpy as np

def spectral_amplitude(x,rate,hz):
    n=len(x); t=2*math.pi*hz*np.arange(n)/rate
    # Exact coherent rectangular projection, peak amplitude convention.
    return 2*math.hypot(float(np.dot(x,np.cos(t))),float(np.dot(x,np.sin(t))))/n

def frequency_gain_db(pre,post,rate,hz):
    a=spectral_amplitude(pre,rate,hz); b=spectral_amplitude(post,rate,hz)
    return 20*math.log10(b/a) if a>0 and b>0 else None

def phase_rad(pre,post,rate,hz):
    c=np.exp(-2j*math.pi*hz*np.arange(len(pre))/rate)
    a=np.dot(pre,c);b=np.dot(post,c)
    return float(np.angle(b/a)) if abs(a)>0 and abs(b)>0 else None

def attack_10_90(envelope,rate):
    """Linear observed 10–90% rise, not a prediction of 'punch' perception."""
    a=np.asarray(envelope); low=float(a[0]);high=float(a[-1])
    if not high>low:return None
    q=(a-low)/(high-low)
    def crossing(v):
        i=np.where(q>=v)[0][0]
        if i==0:return 0.
        return i-1+(v-q[i-1])/(q[i]-q[i-1])
    return 1000*(crossing(.9)-crossing(.1))/rate

def test_vectors(rate):
    t=np.arange(rate)/rate
    pre=(.125*np.sin(2*np.pi*1000*t)).astype('f4')
    post=(.125*10**(-3.7/20)*np.sin(2*np.pi*1000*t+math.pi/6)).astype('f4')
    envelope=np.r_[np.zeros(rate//100),np.linspace(0,1,rate//100+1),np.ones(rate//100)]
    return {'frequency_gain_db':frequency_gain_db(pre,post,rate,1000),
            'phase_rad':phase_rad(pre,post,rate,1000),
            'attack_ms_10_90':attack_10_90(envelope,rate),
            'spectral_pre_peak_dbfs':20*math.log10(spectral_amplitude(pre,rate,1000))}
if __name__=='__main__':
    import json
    from truth import RATES
    for r in RATES:
        v=test_vectors(r)
        assert abs(v['frequency_gain_db']+3.7)<.0001
        assert abs(v['phase_rad']-math.pi/6)<.00001
        assert abs(v['attack_ms_10_90']-8)<.03
        print(json.dumps(dict(rate=r,**v)))

def spectrum_bands(raw,rate,low=False):
    """Independent float64 DFT + energy/peak normalization, using the product
    interface's declared display aperture/range/bin count (not its FFT code).
    Bands are logarithmic in Hz. The display averages power, not dB.
    """
    n=(rate*(16384 if low else 4096)+24000)//48000
    size=1<<(2*n-1).bit_length()
    step=rate/size
    lo=max(20 if low else 10,step)
    hi=min(300 if low else 22000,rate/2-step)
    x=np.asarray(raw[:n],dtype=float)
    w=np.hanning(n)
    power=np.abs(np.fft.rfft(x*w,size)*2/w.sum())**2
    bands=[]
    edges=np.geomspace(lo,hi,257)
    if low:
        bands=low_bands(power,step,n/rate,np.sqrt(edges[:-1]*edges[1:]))
        edges=edges[:1]
    for a,b in zip(edges[:-1],edges[1:]):
        indices=np.arange(max(1,math.ceil(a/step)),min(size//2-1,math.floor(b/step))+1)
        if len(indices):
            y=float(power[indices].mean())
        else:
            y=float(np.interp(math.sqrt(a*b)/step,np.arange(1,size//2),power[1:size//2]))
        bands.append(10*math.log10(max(y,10**(-144/10))))
    return {'aperture':n,'energy':float(np.dot(x*w,x*w)/np.dot(w,w)),'bands':bands}

def low_bands(power,step,seconds,centers):
    """LOW since B-12484 (N1773): each band reads the dB at its centre (cubic
    through the four nearest bins, kept within the middle two plus 1.5 dB), and
    no band reads below the Hann window's own skirt of a peak up to 340 Hz."""
    level=10*np.log10(np.maximum(power,10**(-144/10)))
    out=[]
    for f in centers:
        k=int(f//step);u=f/step-k
        a,b,c,d=level[k-1:k+3]
        v=b+.5*u*(c-a+u*(2*a-5*b+4*c-d+u*(3*(b-c)+d-a)))
        out.append(float(min(max(v,min(b,c)),max(b,c)+1.5)))
    for k in range(1,min(math.ceil(340/step),len(power)-2)+1):
        a,b,c=level[k-1:k+2]
        if not (a<b>=c):continue
        curve=a-2*b+c;offset=.5*(a-c)/curve if curve<0 else 0.
        f=(k+offset)*step
        if f>340:continue
        top=b-.25*(a-c)*offset
        for i,centre in enumerate(centers):
            d=abs(centre-f)*seconds
            if d>1.5:out[i]=float(max(out[i],top-20*math.log10(math.pi*d*(d*d-1))))
    return out
