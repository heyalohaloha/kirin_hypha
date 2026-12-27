"""Independent audible PCM continuity / position-only old-cut counterexample.
1.1.59 column is source-derived no-clock-cut model, NOT executed old binary.
Analytic TP for whole-cycle 1 kHz; PSR peak uses sampled maximum as explicitly
bounded proxy (1 kHz 6 tested rates, phase grid error <.001 dB).
"""
import sys,csv,numpy as np,math
from truth import k_weight,window_power,integrated,windowed,loudness_range
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n')
w.writerow(['rate','channels','scenario','frames','I_file_and_contiguous','LRA_raw','MAX_M','MAX_S','MAX_TP_analytic','PSR_now_proxy','PSR_song_proxy','I_old_cut','I_old_cut_diff','old_cut_has_final_S','v1159_source_model_I','evaluation'])
p=csv.writer(open(sys.argv[1],'w'),delimiter='\t',lineterminator='\n')
p.writerow(['rate','channels','scenario','position_boundary_frame','offset_100ms','absolute_M','absolute_S','clock_cut_M','clock_cut_S','model'])
for sr in (44100,48000,88200,96000,176400,192000):
 for ch in (1,2):
  def tone(seconds,gain):
   t=np.arange(int(seconds*sr))/sr; return np.repeat((gain*np.sin(2*np.pi*1000*t))[:,None],ch,axis=1)
  onebar=tone(.75,.2);two=np.concatenate([onebar,tone(.75,.025)])
  for name,parts,gains in [('seek forward',[tone(4,.2),tone(4,.05)],[.2,.05]),('seek backward',[tone(4,.05),tone(4,.2)],[.05,.2]),('1.5s loop x8',[two]*8,[.2]*8)]:
   x=np.concatenate(parts); pow=np.sum(k_weight(x,sr)**2,axis=1);m=window_power(pow,sr,.4);s=window_power(pow,sr,3.)
   oldm=[];olds=[]
   for item in parts:
    z=np.sum(k_weight(item,sr)**2,axis=1);oldm.append(window_power(z,sr,.4));olds.append(window_power(z,sr,3.))
   i=integrated(m);old_i=integrated(np.concatenate(oldm)); lra=loudness_range(s)
   peak=20*math.log10(max(gains));now_s=windowed(s[-1]);now_p=20*math.log10(np.max(np.abs(x[-3*sr:])))
   maxi=int(np.argmax(s));imax=maxi*sr//10;song_s=windowed(s[maxi]);song_p=20*math.log10(np.max(np.abs(x[imax:imax+3*sr])))
   w.writerow([sr,ch,name,len(x),i,lra,windowed(max(m)),windowed(max(s)),peak,now_p-now_s,song_p-song_s,old_i,old_i-i,bool(len(olds[-1])),i,'model only; source no clock cut'])
   off=0
   for part_index,item in enumerate(parts):
    if part_index:
     for tick in range(1,len(item)*10//sr+1):
      if tick>30:break
      end=off+tick*sr//10
      mi=end-4*sr//10;si=end-3*sr
      nm=windowed(pow[mi:end].mean()) if mi>=0 else None
      ns=windowed(pow[si:end].mean()) if si>=0 else None
      om=windowed(oldm[part_index][tick-4]) if tick>=4 else None
      os=windowed(olds[part_index][tick-30]) if tick>=30 else None
      p.writerow([sr,ch,name,off,tick,'' if nm is None else nm,'' if ns is None else ns,'' if om is None else om,'' if os is None else os,'independent absolute vs old split'])
    off+=len(item)
