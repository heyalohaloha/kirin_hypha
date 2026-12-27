"""Independent N1830 recipes; original finite coherent sample grid."""
import sys,numpy as np
from pathlib import Path
d=Path(sys.argv[1]);d.mkdir(parents=True,exist_ok=True);fs=int(sys.argv[2]);level=int(sys.argv[3]);name=sys.argv[4];A=10**(level/20)
def func(x):
 if name=='identity':return x
 if name=='gain6':return x*10**(-6/20)
 if name=='polarity':return -x
 if name=='tanh':return np.tanh(3*x)/3
 if name=='asym':return (np.tanh(4*(x+.12))-np.tanh(.48))/4
 if name=='clip':return np.clip(x,-.15,.15)
 if name=='half':return np.maximum(x,0)
 if name.startswith('quant'):
  k=2**(int(name[5:])-1);return np.round(k*x)/k
 if name=='H2':return x+.2*x*x
 if name=='H3':return x+.6*x*x*x
 raise ValueError(name)
for tag,n,bins,weights in [('tone',65536,[round(1000*65536/fs)],[1]),('alias',65536,[round(.2*65536)],[1]),('smpte',fs,[60,7000],[.8,.2]),('twin',fs,[19000,20000],[.5,.5])]+[(f'low{f}',fs,[f],[1]) for f in [41,61,101,157]]:
 t=np.arange(4096)/n
 x=A*sum(w*np.sin(2*np.pi*k*t) for k,w in zip(bins,weights))
 y=func(x)
 (d/(tag+'.f32')).write_bytes(np.column_stack([x,y]).astype('<f4').tobytes())
