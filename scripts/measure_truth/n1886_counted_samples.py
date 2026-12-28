"""Independent counted samples / BS1770 and EBU windows. Not product native."""
import numpy as np,csv,sys,math
from truth import k_weight,window_power,integrated,windowed,loudness_range
RATES=[44100,48000,88200,96000,176400,192000]
def tone(sr,amp,ch,seconds=4):
    t=np.arange(int(sr*seconds))/sr
    # integer 1000Hz and smooth end; analytic intersample max amp.
    x=amp*np.sin(2*np.pi*1000*t)
    return np.stack([x]*(ch),axis=1)
def observations(x,sr):
    y=k_weight(x,sr)
    power=np.sum(y*y,axis=1)
    return window_power(power,sr,.4),window_power(power,sr,3.),x
def summarise(parts,sr,amps):
    a=np.concatenate([p[0] for p in parts]);b=np.concatenate([p[1] for p in parts])
    i=integrated(a);lra=loudness_range(b)
    mm=windowed(max(a)) if len(a) else None
    ss=windowed(max(b)) if len(b) else None
    # 1k sinusoidal analytic reference peak; not interpolation at cuts.
    tp=20*math.log10(max(amps)) if max(amps)>0 else None
    s_last=windowed(parts[-1][1][-1]) if len(parts[-1][1]) else None
    window_peak=float(np.abs(parts[-1][2][-3*sr:]).max())
    now=20*math.log10(window_peak)-s_last if s_last is not None and window_peak>0 else None
    best=max(range(len(parts)),key=lambda ix:max(parts[ix][1],default=-1.))
    best_s=windowed(max(parts[best][1])) if len(parts[best][1]) else None
    offset=int(np.argmax(parts[best][1]))*(sr//10)
    song_peak=float(np.abs(parts[best][2][offset:offset+3*sr]).max())
    song=20*math.log10(song_peak)-best_s if best_s is not None and song_peak>0 else None
    return i,lra,mm,ss,tp,now,song
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n')
w.writerow(['rate','channels','scenario','accepted_frames','I_LUFS_math','LRA_LU_raw_math','MAX_M_LUFS','MAX_S_LUFS','MAX_TP_dBTP_steady_analytic','current_PSR_sample_peak_proxy_dB','SONG_PSR_sample_peak_proxy_dB','timeline_fact','product_native'])
for sr in RATES:
 for ch in (1,2):
    A=tone(sr,.2,ch);B=tone(sr,.05,ch)
    a=observations(A,sr);b=observations(B,sr)
    joined=observations(np.concatenate([A,B]),sr)
    # Gate keeps only already admitted active samples, 100ms blocks: at exactly 3s inactive.
    rest=observations(np.concatenate([A,np.zeros((sr*29//10,ch))]),sr)
    cases=[
       ('loop wrap',[a,a],[.2,.2],'two real render occurrences; no cross-gap window'),
       ('seek forward',[a,b],[.2,.05],'actual separate spans, skipped project samples excluded'),
       ('seek backward',[a,b],[.2,.05],'actual separate spans; both accepted'),
       ('stop/resume continuous',[joined],[.2],'actual accepted PCM; wall pause absent'),
       ('restart from head',[a,b],[.2,.05],'new provenance, not cumulative reset'),
       ('bypass 10s',[joined],[.2],'bypassed samples absent; retained accepted aggregate'),
       ('silence 10s',[rest,b],[.2,.05],'100ms example retains 2.9s silence, rest inactive'),
       ('new sample rate',[b],[.05],'new session; old source frames excluded'),
       ('Record begins',[b],[.05],'Record summary own stream, Watch session separate'),
       ('explicit reset',[b],[.05],'old frames excluded'),
       ('repeat read-ahead candidate',[b],[.05],'only if same occurrence proven; Record replace'),
       ('repeat actual loop',[a,b],[.2,.05],'distinct occurrence counted twice'),
    ]
    for name,parts,amps,note in cases:
       result=summarise(parts,sr,amps)
       n=sum(len(p[2]) for p in parts)
       w.writerow([sr,ch,name,n,*result,note,'NOT_RUN'])
