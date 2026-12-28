"""Synthetic independent digital response, no product/Rust or actual DAW.
Primary and held-out chain lists fixed before evaluating output."""
import csv,sys,numpy as np
from scipy.signal import freqz,butter,sosfreqz
rates=[44100,48000,88200,96000,176400,192000]
N=131072
legacy=np.array([20,25,31.5,40,50,63,80,100,125,160,200,250,315,400,500,630,800,1000,1250,1600,2000,2500,3150,4000,5000,6300,8000,10000,12500,16000,20000])
dense=np.geomspace(20.,20000.,241)
old=[('identity',1000,.707,0),('delay',1000,.707,0),('low',1000,.707,0),('high',1000,.707,0),('notch',1000,8,0)]+[('peak',1000,q,g) for q in (.7,2,8,30) for g in (6,-12)]
new=[('peak',63,8,-12),('peak',63,30,-12),('peak',125,8,6),('peak',125,30,-12),('high',100,.707,0),('notch',63,8,0),('lowshelf',63,.707,-12),('lowshelf',250,.707,6),('highshelf',10000,.707,6),('highshelf',5000,.707,-12),('cascade',63,8,-12),('cascade',1000,30,6),('high24',100,.707,0),('high24',1000,.707,0),('tail',80,.707,0),('allpass',200,8,0),('allpass',1000,30,0),('comb',1,.707,0),('comb',5,.707,0),('comb',40,.707,0)]
def response(kind,fs,fc,q,g,at):
 w=2*np.pi*fc/fs;c=np.cos(w);a=np.sin(w)/(2*q);A=10**(g/40)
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
writer=csv.writer(sys.stdout,delimiter='\t');writer.writerow(['scope','rate','set','chain','hz','truth','full','maxDiff','error','state'])
for rate in rates:
 lim=.45*rate;f=np.fft.rfftfreq(N,1/rate)
 band=.5-.5*np.cos(np.pi*np.clip(np.minimum((f-10)/10,(lim-f)/(.04*lim)),0,1))
 before=int(np.floor(.42*(N-1)/np.log(lim/10)*np.log(2)));after=int(.45*N);k=np.arange(-before,after+1);idx=k%N
 imp=np.column_stack([np.fft.irfft(response(*[kind,rate,fc,q,g,f])*band,N)[idx] for kind,fc,q,g in old+new])
 kernel=np.fft.irfft(band,N)[idx]
 inputs=np.c_[kernel,imp]
 fullwin=taper(k,before,after);wins=[fullwin]+[taper(k,before,int(after*x)) for x in (.25,.5,1/np.sqrt(2))]
 # Independent linear algebra, vectorized across all chains. Chunk bounded memory.
 for scope,hzset in [('31',legacy),('241',dense)]:
  true=np.column_stack([db(response(kind,rate,fc,q,g,hzset)) for kind,fc,q,g in old+new])
  for start in range(0,len(hzset),16):
   hz=hzset[start:start+16]
   mat=lambda h:np.exp(-2j*np.pi*h[:,None]*k[None,:]/rate)
   D=mat(hz)
   calc=lambda m,win:m@(inputs*win[:,None])
   full=calc(D,fullwin);others=[calc(D,win) for win in wins[1:]]+[calc(mat(hz+j*rate/N),fullwin) for j in (-1,1)]
   def result(x):return db(x[:,1:]/x[:,:1])
   val=result(full); dif=np.max(np.abs(np.stack([result(x)-val for x in others])),axis=0)
   for i,h in enumerate(hz):
    for j,chain in enumerate(old+new):
     e=val[i,j]-true[start+i,j]
     state='OUTSIDE_OR_FLOOR' if h>.96*lim or abs(full[i,0])<.5 or abs(full[i,j+1])<1e-14 else 'FLAG' if dif[i,j]>.05 else 'FAIL' if abs(e)>.05 else 'PASS'
     writer.writerow([scope,rate,'old' if j<len(old) else 'heldout',':'.join(map(str,chain)),h,true[start+i,j],val[i,j],dif[i,j],e,state])
