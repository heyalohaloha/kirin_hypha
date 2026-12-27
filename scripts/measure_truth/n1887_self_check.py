"""Independent decoded WAV oracle (requires NumPy and SciPy only in test environment).
Generation uses Node without packages. No product code or recordings."""
from pathlib import Path
import hashlib,sys,math,json,wave
import numpy as np
from scipy.signal import sosfilt, resample_poly
def db(x):return 20*np.log10(x) if x>0 else None
def lu(e):return -.691+10*np.log10(e) if e>0 else None
def score(x):
    n=len(x);r=48000
    # ITU-R BS.1770 Annex 1 published 48k coefficients; scipy independent execution.
    sos=np.array([[1.53512485958697,-2.69169618940638,1.19839281085285,1,-1.69065929318241,.73248077421585],[1,-2,1,1,-1.99004745483398,.99007225036621]])
    y=sosfilt(sos,x,axis=0);z=np.sum(y*y,axis=1)
    c=np.r_[0.,np.cumsum(z)]
    def mean(a,b):return (c[b]-c[a])/(b-a)
    e=np.array([mean(a,a+19200) for a in range(0,n-19200+1,4800)])
    a=e[e>=10**((-70+.691)/10)]
    i=lu(np.mean(a[a>=np.mean(a)/10])) if len(a) else None
    # Hypha shows M and S before their window is full; the missing part counts as silence.
    m=lu((c[n]-c[max(n-19200,0)])/19200)
    s=lu((c[n]-c[max(n-144000,0)])/144000)
    sample=float(np.max(np.abs(x)))
    # Independent 32x interpolation; broad-band limit may differ from a meter's prescribed FIR.
    tp=float(np.max(np.abs(resample_poly(x,32,1,axis=0,window=('kaiser',12.0)))))
    rms=float(np.sqrt(np.mean(x*x)))
    corr=float(np.dot(x[:,0],x[:,1])/np.sqrt(np.dot(x[:,0],x[:,0])*np.dot(x[:,1],x[:,1]))) if np.any(x[:,0]) and np.any(x[:,1]) else None
    return i,m,s,db(sample),db(tp),db(sample/rms),corr
def read(p):
    with wave.open(str(p),'rb') as w:
        assert (w.getframerate(),w.getsampwidth(),w.getnchannels())==(48000,3,2)
        b=np.frombuffer(w.readframes(w.getnframes()),dtype=np.uint8).reshape(-1,3).astype(np.int32)
    v=b[:,0]+(b[:,1]<<8)+(b[:,2]<<16)
    return (np.where(v>=2**23,v-2**24,v)/2**23).reshape(-1,2)
def main(path):
    rows=[]
    for item in json.loads((path/'manifest.json').read_text())['files']:
        p=path/item['file'];assert hashlib.sha256(p.read_bytes()).hexdigest()==item['sha256'];x=read(p);assert len(x)==item['frames']
        i,m,s,peak,tp,crest,corr=score(x)
        h=None
        if p.name.startswith('08'):
            z=x[:,0];t=np.arange(len(z))/48000
            a=abs(np.dot(z,np.exp(-2j*np.pi*1000*t)));b=abs(np.dot(z,np.exp(-2j*np.pi*2000*t)));h=db(b/a);assert abs(h+40)<.001
        if p.name.startswith('01'):assert abs(peak+18)<.001 and abs(crest-10*math.log10(2))<.001
        if p.name.startswith('02'):assert abs(i+20)<.001
        if p.name.startswith('04'):assert abs(peak+9.0102999566)<.001 and abs(tp+6)<.05
        if p.name.startswith('05'):assert np.all(x[:,1]==0) and corr is None
        if p.name.startswith('06'):assert abs(corr+1)<1e-9
        if p.name.startswith('07'):assert i is None and abs(m+19.243)<.005 and abs(s+27.994)<.005
        rows.append([p.name,len(x),i,m,s,peak,tp,crest,corr,h])
    print('file\tframes\tI_LUFS\tM_LUFS_end\tS_LUFS_end\tsample_dBFS\tTP32x_dBTP\tcrest_all_samples_dB\tcorr\tH2_dBc')
    for row in rows:print('\t'.join('—' if a is None else f'{a:.8f}' if isinstance(a,(float,np.floating)) else str(a) for a in row))
if __name__=='__main__':main(Path(sys.argv[1]))
