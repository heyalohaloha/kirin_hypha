import ast,sys,math,csv
from pathlib import Path
from functools import lru_cache
import numpy as np
from common_noise import Noise
s=Path(sys.argv[1]).read_text();tree=ast.parse(s);wanted={'bases','effective','threshold','analyze'};defs=[n for n in tree.body if isinstance(n,ast.FunctionDef)and n.name in wanted];exec(compile(ast.Module(body=defs,type_ignores=[]),'r3_independent','exec'))
R=[44100,48000,88200,96000,176400,192000];LINES=np.array(sorted(set(range(50,1001,50))|set(range(60,1201,60))))
F=[49.8,49.9,50.1,50.2,59.8,59.9,60.1,60.2]
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow('rate case frequency harmonics take line_moved noise_moved unresolved moved lines Neff limit'.split())
for fs in R:
 n=fs//10;t=np.arange(n*4)/fs
 for i in range(100):
  hz=F[i%8];count=1+i%20;rng=Noise(2342+fs*100+i);phase=np.array([2*np.pi*rng.uniform()-np.pi for _ in range(count)])
  x=sum(np.sin(2*np.pi*hz*k*t+phase[k-1])/k for k in range(1,count+1));x/=np.sqrt(np.mean(x*x))
  mode='mixed' if i%2 else 'hum_only'
  if mode=='mixed':x+=np.array(rng.samples(len(t),.3))
  a,b,c,k,ne,lim=analyze(x.reshape(4,n)*1e-7,fs)
  w.writerow([fs,mode,hz,count,i,int(a),int(b),int(c),int(a or b),k,ne,lim])
 print(fs,file=sys.stderr,flush=True)
