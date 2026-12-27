import csv,sys
from math import pi,log,sqrt,exp,cos,sin
with open(sys.argv[1],'w') as f:
 w=csv.writer(f,delimiter='\t',lineterminator='\n');w.writerow(['metric','fixture','rate','block','expected','product','tolerance','status','scope'])
 for rate in [44100,48000,88200,96000,176400,192000]:
  for carrier in [250,1000,4000]:
   for r in [.1,1,5,10,50]:w.writerow(['ATTACK raw rise 10–90',f'{carrier}Hz {r}ms',rate,'-',.8*r,'未実行',2*1000/carrier+1000/rate,'UNVERIFIED','linear ramp truth; actual filtered envelope depends on one-period/filter; resolution tolerance not IEC'])
   for name in ['steady','silent']:w.writerow(['ATTACK false arrival',f'{carrier}Hz {name}',rate,'-','none','未実行','exact','UNVERIFIED','actual attack Rust source, no render'])
  for ch in [0,1]:
   for v in [.999,1.0,1.001]:w.writerow(['CLIP latch',f'ch{ch} sample magnitude {v}',rate,'-',int(v>=1),'未実行','exact','UNVERIFIED','threshold physical PCM, Rust sample clip latch/clear not TP overage'])
