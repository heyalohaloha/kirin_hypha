"""N1829 conditional analytic envelopes through fixed time-response semantics.
Do not equate a configured gain transition with a physical aligned host receipt.
"""
import csv,sys,math
import numpy as np
from scipy.signal import hilbert
R=(44100,48000,88200,96000,176400,192000)
C={'tau0.1':(.1,.1,0,0),'tau1':(1,1,0,0),'tau10':(10,10,0,0),'tau100':(100,100,0,0),'tau1000':(1000,1000,0,0),'hold50':(10,100,50,0),'lookahead5':(10,100,0,5),'two_stage':(10,100,0,0),'delay480':(0,0,0,0),'unity':(0,0,0,0)}
def g(t,c,attack,scale=1.):
 a,r,h,l=C[c]
 if a==0:return np.ones_like(t)
 if attack:return .5+.5*np.exp(-np.maximum(t+l,0)/(a*scale))
 x=np.maximum(t-h,0)
 return 1-.5*(.6*np.exp(-x/(5*scale))+.4*np.exp(-x/(100*scale)) if c=='two_stage' else np.exp(-x/(r*scale)))
def crossing(x,level,fs):
 if x[0]>=level:return None
 q=np.flatnonzero(x>=level)
 if not len(q):return None
 i=q[0];return (i-1+(level-x[i-1])/(x[i]-x[i-1]))/fs*1000
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow('rate case channel metric state value unit note'.split())
def emit(fs,c,role,m,val,u,note,state=None):w.writerow([fs,c,role,m,state or ('measured' if val is not None else 'not_measured'),val,u,note])
for fs in R:
 t=np.arange(fs*5)/fs*1000
 for c in C:
  for role,s in [('L',1.),('R_tau2',2.),('L_tau_half_at_loud',.5)]:
   if role!='L' and c in ('delay480','unity'):continue
   for attack in (True,False):
    progress=(g(t,c,attack,s)-(1 if attack else .5))/(-.5 if attack else .5)
    a,b,p=[crossing(progress,i,fs)if C[c][0]>0 else None for i in (.1,.9,.63)]
    prefix='attack' if attack else 'release';emit(fs,c,role,prefix+'63',p,'ms','finite envelope interpolated crossing, no first sample pseudo metric');emit(fs,c,role,prefix+'10_90',b-a if a is not None and b is not None and b>a else None,'ms','separate time scale; hold and lookahead not multiplied')
  for tag,duration in [('Step',.5),('Burst',.008),('LowStep',5.)]:
   n=round(duration*fs);tr=g(np.arange(n)/fs*1000,c,True);before=1.;target=.5 if C[c][0]>0 else 1.
   plateau_len=round(min(duration/4,.05)*fs);tail=tr[-plateau_len:];settled=np.max(abs(tail-target))<=.005*abs(target)+1e-6;hold=round(min(.01,duration/4)*fs)
   if tag=='LowStep':
    # The true low-carrier detector needs cycle averages, not this raw gain.
    emit(fs,c,'L',tag+'_settle',None,'ms','low 60-Hz carrier cycle/3 real takes not established','conditional_only');continue
   if c in ('delay480','unity'):
    # This gain has no change; product step based on 0 to unity audio is a different input.
    emit(fs,c,'L',tag+'_overshoot',None,'percent','constant gain model has no resolved change');emit(fs,c,'L',tag+'_settle',None,'ms','constant gain model has no resolved change');continue
   if not settled:
    emit(fs,c,'L',tag+'_overshoot',None,'percent','known plateau not observed in finite envelope');emit(fs,c,'L',tag+'_settle',None,'ms','known plateau not observed in finite envelope');continue
   normalized=(tr-before)/(target-before);gain=10**(.1/20);bad=np.flatnonzero((normalized<1/gain)|(normalized>gain));idx=int(bad[-1]+1)if len(bad)else 0
   emit(fs,c,'L',tag+'_overshoot',100*max(0,float(np.max(normalized-1))),'percent','signed direction-to-target, no old absolute approach 100%');emit(fs,c,'L',tag+'_settle',idx/fs*1000 if n-idx>=hold else None,'ms','known target, tail hold; raw envelope synthetic')
  hist=20*np.log10(g(np.array([100.]),c,False)[0])if C[c][0]>0 else 0.
  emit(fs,c,'L','HistoryGain',hist if abs(hist)>.05 else None,'dB','6 synthetic observations, no phase; stable is not a numeric history delta','history' if abs(hist)>.05 else 'stable')
  if c in ('unity','delay480'):
   n=round(.2*fs);at=n//2;v=np.zeros(n);v[at]=1;pad=1<<(3*n-1).bit_length();p=np.zeros(pad);p[n:2*n]=v;e=abs(hilbert(p)[n:2*n]);bad=np.flatnonzero(e[at:]>.001*max(e));idx=int(bad[-1]+1)if len(bad)else 0;hold=round(.005*fs)
   emit(fs,c,'L','PreRing',0.,'percent','aligned delta finite impulse prepeak squared energy');emit(fs,c,'L','Decay',idx/fs*1000 if n-at-idx>=hold else None,'ms','padded Hilbert envelope .001 and hold, not ideal delta support');emit(fs,c,'L','raw_delay',480 if c=='delay480' else 0,'sample','known input physical delay; synthetic pilot/host clock separately','diagnostic')
  else:
   emit(fs,c,'L','PreRing',None,'percent','dynamic gain not an LTI impulse');emit(fs,c,'L','Decay',None,'ms','dynamic gain not an LTI impulse')
 print(fs,file=sys.stderr,flush=True)
