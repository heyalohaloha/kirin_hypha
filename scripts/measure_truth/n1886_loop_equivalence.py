"""BS1770 counted samples: compare three actual play occurrences to one file.
The split reference represents cuts that discard all boundary aperture windows."""
import numpy as np,csv,sys
from truth import k_weight,window_power,integrated
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n')
w.writerow(['rate','channels','case','frames','one_file_I','cut_each_repeat_I','difference_LU','limit','cut_model_pass'])
for sr in (44100,48000,88200,96000,176400,192000):
 for ch in (1,2):
  t=np.arange(8*sr)/sr
  for kind in ('four bars 120 BPM','four bars with below-gate span'):
   amp=np.where(t<4,.2,.05 if kind=='four bars 120 BPM' else .00001)
   a=np.repeat((amp*np.sin(2*np.pi*1000*t))[:,None],ch,axis=1)
   x=np.tile(a,(3,1))
   def powers(s):return window_power(np.sum(k_weight(s,sr)**2,axis=1),sr,.4)
   combined=integrated(powers(x));split=integrated(np.tile(powers(a),3));diff=split-combined
   w.writerow([sr,ch,kind,len(x),combined,split,diff,.01,abs(diff)<=.01])
