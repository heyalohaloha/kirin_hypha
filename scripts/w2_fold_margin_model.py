#!/usr/bin/env python3
# TEST ONLY generated periodic signals. No project source execution or I/O devices.
import numpy as np
from scipy.signal import butter,sosfilt,firwin,lfilter
import math,csv,sys
N=8192
rates=(44100,48000,88200,96000,176400,192000)
chains=('clip','clip+EQ60','EQ+clip','clip+FIR4095','comp100+tanh')
def fold(q): q%=N;return min(q,N-q)
def admissible(b):
 if b<1 or b*100>45*N or 2*b*64<=N:return False
 occ=[fold(h*b) for h in range(1,65)]
 return any(2*h*b>N and q not in (0,N//2) and occ.count(q)==1 for h,q in enumerate(occ,1) if h>=2)
def bins(fs,count=16):
 start=max(math.ceil(1000*N/fs),N//128+1);last=N*45//100
 return [next(x for x in [*(t-k for k in range(8)),*range(t+1,t+8)] if admissible(x)) for t in [start+(last-start)*i//(count-1) for i in range(count)]]
def device(name,x,fs):
 if name=='clip':return np.clip(x,-.3,.3)
 if name=='clip+EQ60':return sosfilt(butter(2,60,fs=fs,btype='high',output='sos'),np.clip(x,-.3,.3))
 if name=='EQ+clip':return np.clip(sosfilt(butter(4,8000,fs=fs,output='sos'),x),-.3,.3)
 if name=='clip+FIR4095':return lfilter(firwin(4095,.42*fs,fs=fs),1,np.r_[np.clip(x,-.3,.3),np.zeros(2047)])[2047:]
 e=0.;y=np.empty_like(x);aa=np.exp(-1/(.003*fs));ar=np.exp(-1/(.1*fs))
 for i,v in enumerate(np.abs(x)):
  c=aa if v>e else ar;e=c*e+(1-c)*v;y[i]=x[i]/(1+3*e)
 return np.tanh(2*y)
def table(b):
 x=np.sin(2*np.pi*b*np.arange(N)/N);return (x*(10**(-6/20))/np.max(np.abs(x))).astype(np.float32).astype(float)
def run(name,bs,fs,lead,tail):
 L=lead+N+tail;segments=[table(b)[(np.arange(L)-lead)%N] for b in bs];
 assert all(np.array_equal(x[lead:lead+N],table(b)) for x,b in zip(segments,bs))
 y=device(name,np.concatenate(segments),fs)
 return np.array([np.abs(np.fft.rfft(y[i*L+lead:i*L+lead+N]))*2/N for i in range(len(bs))])
def diff(s,ref,bs):
 errors=[]; totals=[]
 for i,bi in enumerate(bs):
  occ=[fold(h*bi) for h in range(1,65)]; sx=s[i]/s[i,bi];truth=ref[i]/ref[i,bi];idx=[]
  for h,q in enumerate(occ,1):
   if h<2 or 2*h*bi<=N or q in (0,N//2) or occ.count(q)!=1:continue
   # Threshold matches supervisor's stress example, but no selection based on candidate quality.
   if truth[q]>=1e-5:
    idx.append(q);errors.append(abs(20*np.log10(max(sx[q],1e-20)/truth[q])))
  if idx:totals.append(abs(20*np.log10(max(sx[idx].sum(),1e-20)/truth[idx].sum())))
 return len(errors),max(errors,default=0.),sum(e>.1 for e in errors),max(totals,default=0.)
rows=[]
for fs in rates:
 bs=bins(fs); lead=math.ceil(.15*fs); tail=math.ceil(.1*fs)
 for name in chains:
  ref=run(name,bs,fs,fs,fs//10)
  before=diff(run(name,bs,fs,0,0),ref,bs);after=diff(run(name,bs,fs,lead,tail),ref,bs)
  row=(fs,name,len(bs),lead,tail,*before,*after);rows.append(row);print(*row,sep='\t',flush=True)
with open(sys.argv[1],'w') as f:
 w=csv.writer(f,delimiter='\t',lineterminator='\n');w.writerow(('fs','chain','dwells','lead','tail','before_lines','before_max_db','before_gt_point1','before_total_max_db','after_lines','after_max_db','after_gt_point1','after_total_max_db'));w.writerows(rows)
print('TOTAL',len(rows),'before >0.1 rows',sum(r[7]>0 for r in rows),'after >0.1 rows',sum(r[11]>0 for r in rows),'after total >0.1',sum(r[12]>.1 for r in rows))
