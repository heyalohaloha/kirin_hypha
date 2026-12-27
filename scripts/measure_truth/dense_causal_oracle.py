"""Synthetic independent digital response, no product/Rust or actual DAW.
Primary and held-out chain lists fixed before evaluating output."""
import csv,sys,numpy as np
from scipy.signal import freqz,butter,sosfreqz
rates=[44100,48000,88200,96000,176400,192000]
N=131072
legacy=np.array([20,25,31.5,40,50,63,80,100,125,160,200,250,315,400,500,630,800,1000,1250,1600,2000,2500,3150,4000,5000,6300,8000,10000,12500,16000,20000])
dense=np.geomspace(20.,20000.,241)
old=[('identity',1000,.707,0),('delay',1000,.707,0),('low',1000,.707,0),('high',1000,.707,0),('notch',1000,8,0)]+[('peak',1000,q,g) for q in (.7,2,8,30) for g in (6,-12)]
new=[('peak',63,8,-12),('peak',63,30,-12),('peak',125,8,6),('peak',125,30,-12),('high',100,.707,0),('notch',63,8,0),('lowshelf',63,.707,-12),('lowshelf',250,.707,6),('highshelf',10000,.707,6),('highshelf',5000,.707,-12),('cascade',63,8,-12),('cascade',1000,30,6),('high24',100,.707,0),('high24',1000,.707,0),('tail',80,.707,0),('allpass',200,8,0),('allpass',1000,30,0),('comb',1,.707,0),('comb',5,.707,0),('comb',40,.707,0),('linearpeak',63,8,-12),('linearpeak',1000,30,6),('linearhigh',100,.707,0),('linearhigh',1000,.707,0)]
def response(kind,fs,fc,q,g,at):
 w=2*np.pi*fc/fs;c=np.cos(w);a=np.sin(w)/(2*q);A=10**(g/40)
 if kind=='linearpeak':return np.abs(response('peak',fs,fc,q,g,at))
 if kind=='linearhigh':return np.abs(response('high',fs,fc,q,g,at))
 if kind=='peak': b=[1+a*A,-2*c,1-a*A];d=[1+a/A,-2*c,1-a/A]
 elif kind=='low':b=[(1-c)/2,1-c,(1-c)/2];d=[1+a,-2*c,1-a]
 elif kind=='high':b=[(1+c)/2,-(1+c),(1+c)/2];d=[1+a,-2*c,1-a]
 elif kind=='notch':b=[1,-2*c,1];d=[1+a,-2*c,1-a]
 elif kind=='allpass':b=[1-a,-2*c,1+a];d=[1+a,-2*c,1-a]
 elif kind=='high24':return sosfreqz(butter(4,fc,fs=fs,btype='high',output='sos'),worN=at,fs=fs)[1]
 elif kind=='delay':return np.exp(-2j*np.pi*at*13.25/fs)
 elif kind=='tail':
  p=np.exp(-1/(fs*.08));return (1-p)/(1-p*np.exp(-2j*np.pi*at/fs))
 elif kind=='comb':return (1+.5*np.exp(-2j*np.pi*at*fc/1000))/1.5
 elif kind=='cascade':return response('peak',fs,fc,q,g,at)*response('peak',fs,fc*2,3,-g/2,at)
 elif kind in ('lowshelf','highshelf'):
  v=2*np.sqrt(A)*np.sin(w)/np.sqrt(2)
  if kind=='lowshelf':
   b=[A*((A+1)-(A-1)*c+v),2*A*((A-1)-(A+1)*c),A*((A+1)-(A-1)*c-v)]
   d=[(A+1)+(A-1)*c+v,-2*((A-1)+(A+1)*c),(A+1)+(A-1)*c-v]
  else:
   b=[A*((A+1)+(A-1)*c+v),-2*A*((A-1)+(A+1)*c),A*((A+1)+(A-1)*c-v)]
   d=[(A+1)-(A-1)*c+v,2*((A-1)-(A+1)*c),(A+1)-(A-1)*c-v]
 else:b=d=[1]
 return freqz(b,d,worN=at,fs=fs)[1]
def taper(k,before,after):
 l=np.clip((k+before)/(before//3),0,1)
 r=np.clip((after-k)/(after//6),0,1)
 return .5-.5*np.cos(np.pi*np.minimum(l,r))
def db(v):return 20*np.log10(np.maximum(np.abs(v),1e-300))
writer=csv.writer(sys.stdout,delimiter='\t');writer.writerow(['scope','rate','set','chain','hz','truth','full','maxDiff','error','state','tailQuarter','tailHalf','tailRoot','frontHalf','frontRoot'])
for rate in rates:
 lim=.45*rate;f=np.fft.rfftfreq(N,1/rate)
 band=.5-.5*np.cos(np.pi*np.clip(np.minimum((f-10)/10,(lim-f)/(.04*lim)),0,1))
 before=int(np.floor(.42*(N-1)/np.log(lim/10)*np.log(2)));after=int(.45*N);k=np.arange(-before,after+1);idx=k%N
 # The minimum phase response of the band weight is independently
 # computed through the Hilbert/real cepstrum identity.
 logmag=np.log(np.maximum(band,1e-6));cep=np.fft.irfft(logmag,N)
 cep[1:N//2]*=2;cep[N//2+1:]=0
 unit=np.exp(np.fft.rfft(cep))
 mask=np.flatnonzero(band>0);lo,hi=mask[0],mask[-1]
 def causal(chain):
  kind,fc,q,g=chain;h=response(kind,rate,fc,q,g,f)
  h[:lo]=h[lo];h[hi+1:]=h[hi]
  return np.fft.irfft(h*unit,N)[idx]
 imp=np.column_stack([causal(chain) for chain in old+new])
 kernel=np.fft.irfft(unit,N)[idx];inputs=np.c_[kernel,imp]
 fullwin=taper(k,before,after);wins=[fullwin]+[taper(k,before,int(after*x)) for x in (.25,.5,1/np.sqrt(2))]+[taper(k,int(before*x),after) for x in (.5,1/np.sqrt(2))]
 for scope,hzset in [('31',legacy),('241',dense)]:
  true=np.column_stack([db(response(kind,rate,fc,q,g,hzset)) for kind,fc,q,g in old+new])
  values=[];diffs=[];short=[];qualified=[]
  for start in range(0,len(hzset),16):
   hz=hzset[start:start+16]; D=np.exp(-2j*np.pi*hz[:,None]*k[None,:]/rate)
   vals=[D@(inputs*win[:,None]) for win in wins]
   gains=[db(v[:,1:]/v[:,:1]) for v in vals]
   values.extend(gains[0]);short.extend(np.stack(gains[1:],axis=-1))
   diffs.extend(np.max(np.abs(np.stack([x-gains[0] for x in gains[1:]])),axis=0))
   qualified.extend((np.abs(vals[0][:,0:1])>=.5)&(np.abs(vals[0][:,1:])>1e-14))
  values=np.asarray(values);diffs=np.asarray(diffs);short=np.asarray(short);qualified=np.asarray(qualified)
  neighbour=np.maximum.reduce([diffs,np.vstack([diffs[:1],diffs[:-1]]),np.vstack([diffs[1:],diffs[-1:]])])
  for i,h in enumerate(hzset):
   for j,chain in enumerate(old+new):
    e=values[i,j]-true[i,j]
    state='OUTSIDE_OR_FLOOR' if h>.96*lim or not qualified[i,j] else 'FLAG' if neighbour[i,j]>.05 else 'FAIL' if abs(e)>.05 else 'PASS'
    writer.writerow([scope,rate,'old' if j<len(old) else 'heldout',':'.join(map(str,chain)),h,true[i,j],values[i,j],neighbour[i,j],e,state,*short[i,j]])
