"""Independent fixed 48k music-like analytic signal; no file/device input.
K weighing Annex 1 via independent biquad, 8x polyphase reconstruction;
TILT is display slope (not measured), width is reference formula."""
import sys,pathlib,csv,math,numpy as np
from scipy.signal import lfilter,resample_poly
R=48000;hop=24;gain=.5;out=pathlib.Path(sys.argv[1]);out.mkdir(exist_ok=True,parents=True)
sys.path.insert(0,sys.argv[2]);import truth
lengths=(30,180)
fields=('seconds','physical_ms','reported_kind','reported_ms','pre_offset_ms','metric','pre_wrong','post','pre_correct','wrong_delta','correct_delta','delta_error','scope','unit')
with (out/'shifted_metrics.tsv').open('w',newline='') as f:
 w=csv.writer(f,delimiter='\t');w.writerow(fields)
 for dur in lengths:
  # 0.6s of real generated neighboring audio on both sides (not zero fabricated).
  start=R*3//5; end=start+dur*R; n=end+start
  x=np.empty((n,2),dtype=np.float32)
  # chunked rendering, fixed seed phase constants; no files/temporary audio.
  for i in range(0,n,R):
   t=(np.arange(i,min(i+R,n),dtype=np.float64)-start)/R
   env=.04+.12*(.5+.5*np.sin(2*np.pi*.17*t))**2+.13*np.exp(-((t%0.5)/.055)**2)
   bass=np.sin(2*np.pi*82.4*t)*(.4+.5*(.5+.5*np.sin(2*np.pi*.37*t)))
   middle=.33*np.sin(2*np.pi*443.1*t)+.18*np.sin(2*np.pi*997*t)
   high=(.2+.6*(.5+.5*np.sin(2*np.pi*.81*t)))*.15*np.sin(2*np.pi*6151*t)
   side=.18*(.2+.8*(.5+.5*np.sin(2*np.pi*.71*t)))*np.sin(2*np.pi*1187.7*t)
   x[i:i+len(t),0]=env*(bass+middle+high+side);x[i:i+len(t),1]=env*(bass+middle+high-side)
  # K filter continuous on genuine neighboring audio.
  energy=np.zeros(n,dtype=np.float64)
  for c in range(2):
   y=x[:,c].astype(float)
   for b,a in truth.coefficients(R): y=lfilter(b,a,y)
   energy+=y*y
  del y
  pref=np.r_[0.,np.cumsum(energy)];del energy
  # reconstruction per 1s, 128 surrounding PCM samples, high attenuation
  # Kaiser 12 sinc low-pass; aligned 8x. Keep 0.5ms maxima for integer aperture edges.
  peaks=np.empty(n//hop,dtype=np.float32)
  assert n%hop==0
  for i in range(0,n,R):
   j=min(i+R,n);lo=max(0,i-128);hi=min(n,j+128)
   z=resample_poly(x[lo:hi].astype(float),8,1,axis=0,window=('kaiser',12.))
   z=z[(i-lo)*8:(j-lo)*8]
   peaks[i//hop:j//hop]=np.abs(z).reshape(-1,hop*8,2).max(axis=(1,2))
  def q(m): return 10.*math.log10(m) if m>0 else float('nan')
  def db(v):return 2*q(v)
  def power(a,b):return (pref[b]-pref[a])/(b-a)
  def schedule(a,b,duration,step):
   ends=np.arange(a+duration,b+1,step,dtype=np.int64)
   return (pref[ends]-pref[ends-duration])/duration
  def tp(a,b):
   assert a%hop==b%hop==0
   return db(float(peaks[a//hop:b//hop].max()))
  def metrics(a,b):
   # a/b delimit same duration, not necessarily same content after wrong declaration.
   M=truth.windowed(power(b-R*4//10,b));S=truth.windowed(power(b-3*R,b))
   I=truth.integrated(schedule(a,b,R*4//10,R//10))
   LRA=truth.loudness_range(schedule(a,b,3*R,R))
   recent=x[b-R*4//10:b].astype(float);crest=db(float(np.abs(recent).max())/math.sqrt(float(np.mean(recent**2))))
   stereo=x[b-3*R:b].astype(float);mid=(stereo[:,0]+stereo[:,1])/2;side=(stereo[:,0]-stereo[:,1])/2
   width=min(150.,100.*math.sqrt(float(np.mean(side*side)))/(math.sqrt(float(np.mean(mid*mid)))+1e-10))
   spectrum=np.fft.rfft(recent*np.hanning(len(recent))[:,None],axis=0)
   hz=np.fft.rfftfreq(len(recent),1/R);band=(abs(spectrum)**2).sum(axis=1)
   bands=[q(float(band[(hz>=l)&(hz<h)].sum())) for l,h in [(20,200),(200,2000),(2000,20000)]]
   return {'Integrated':(I,'曲全体の値なので差が小さい','LUFS',1),
    'LRA':(LRA,'曲全体の値なので差が小さい','LU',0),
    'PLR':(tp(a,b)-I,'曲全体の値なので差が小さい','dB',0),
    'Short-term':(S,'その瞬間の値なのでずれの分だけ動く','LUFS',1),
    'Momentary':(M,'その瞬間の値なのでずれの分だけ動く','LUFS',1),
    'PSR':(tp(b-3*R,b)-S,'その瞬間の値なのでずれの分だけ動く','dB',0),
    'CREST':(crest,'その瞬間の値なのでずれの分だけ動く','dB',0),
    'TILT (display)':(4.5,'表示設定は固定、PRE/POST差では同じ補正が相殺','dB/oct',0),
    **{f'Band {nm}':(val,'その瞬間の値なのでずれの分だけ動く','dB relative FFT power',1) for nm,val in zip(('20–200','200–2000','2000–20000'),bands)},
    'Stereo width':(width,'その瞬間の値なのでずれの分だけ動く','percent',0)}
  correct=metrics(start,end)
  for ms in (1,10,100,500):
   for kind,reported in [('zero',0.),('equal',ms),('half',ms/2),('double',2*ms)]:
    off=int(round((reported-ms)*R/1000));wrong=metrics(start+off,end+off)
    for k,(pre,scope,unit,scaled) in wrong.items():
     base=correct[k][0];post=base+(20*math.log10(gain) if scaled else 0)
     d=post-pre;c=post-base
     if kind=='equal':assert abs(d-c)<1e-10
     w.writerow([dur,ms,kind,reported,(reported-ms),k,pre,post,base,d,c,d-c,scope,unit])
   f.flush()
  print(dur,'seconds done',flush=True)
