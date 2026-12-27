"""N1772 cardinal 8-point phase filter, shifted Kaiser beta4 radius4."""
import numpy as np
t=np.arange(8)
for phase in [0,.25,.5,.75]:
 x=t-3-phase
 h=np.sinc(x)*np.i0(4*np.sqrt(1-(x/4)**2))/np.i0(4)
 h/=h.sum()
 print(phase,h.tolist())
