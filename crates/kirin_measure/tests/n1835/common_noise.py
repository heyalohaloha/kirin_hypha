"""Explicit xorshift64 and Box--Muller for cross-language deterministic noise.
Never uses backend RNG. Uniform uses the top 53 bits and 2^-53 scaling.
"""
import math,struct,sys,hashlib
from pathlib import Path
MASK=(1<<64)-1
class Noise:
 def __init__(self,seed):
  if not 0<seed<=MASK:raise ValueError('nonzero u64 seed required')
  self.state=seed
 def uniform(self):
  x=self.state;x^=(x<<13)&MASK;x^=x>>7;x^=(x<<17)&MASK
  self.state=x&MASK
  return (self.state>>11)*2**-53
 def gaussian(self):
  a=self.uniform();b=self.uniform()
  return math.sqrt(-2*math.log1p(-a))*math.cos(2*math.pi*b)
 def samples(self,n,rms):
  return [self.gaussian()*rms for _ in range(n)]
if __name__=='__main__':
 p=Path(sys.argv[1]);p.mkdir(parents=True,exist_ok=True)
 for rate in (44100,48000,88200,96000,176400,192000):
  for lev in (-100,-80,-70):
   for take in (1,2,3):
    seed=2342000+rate*7+take*17-lev
    raw=struct.pack('<4096f',*Noise(seed).samples(4096,10**(lev/20)))
    f=p/f'{rate}-{lev}-{take}.f32';f.write_bytes(raw)
    print(rate,lev,take,seed,hashlib.sha256(raw).hexdigest(),sep='\t')
