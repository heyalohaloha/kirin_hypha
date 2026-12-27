import numpy as np,sys,hashlib,csv
from pathlib import Path
from common_noise import Noise
SC=['white_-120','white_-100','white_-85','white_-60','hum60_5','hum50_5','left_only','gate_stops','signal_only','dc_-60','digital_zero','decay_10dB_s']
def fixture(rate,case,take):
 t=np.arange(rate)/rate; rng=Noise(1827+rate*100+SC.index(case)*13+take)
 a=np.zeros((rate,2));b=np.zeros_like(a)
 if case.startswith('white'):b=np.array(rng.samples(b.size,10**(float(case.split('_')[1])/20))).reshape(b.shape)
 elif case.startswith('hum'):
  f=60 if case.startswith('hum60') else 50
  b[:]=sum(np.sqrt(2)*10**((-70-6*(i-1))/20)*np.sin(2*np.pi*i*f*t+.17*i) for i in range(1,6))[:,None]
 elif case=='left_only':b[:,0]=np.array(rng.samples(rate,10**(-85/20)))
 elif case=='gate_stops':
  b[:rate*3//4]=np.array(rng.samples((rate*3//4)*2,10**(-85/20))).reshape(rate*3//4,2)
 elif case=='signal_only':
  # Independent quiet receipt is silent; separate tone + noise after receipt.
  a[rate//4:rate//2]=(.01*np.sin(2*np.pi*997*t[rate//4:rate//2]))[:,None]
  b[:]=a;b[rate//4:rate//2]+=np.array(rng.samples((rate//4)*2,10**(-85/20))).reshape(rate//4,2)
 elif case=='dc_-60':b[:]=.001
 elif case=='decay_10dB_s':b=np.array(rng.samples(b.size,10**(-85/20))).reshape(b.shape)*10**(-t[:,None]/2)
 return a.astype('<f4'),b.astype('<f4')
d=Path(sys.argv[1]);d.mkdir(parents=True,exist_ok=True);rate=int(sys.argv[2]);case=sys.argv[3];take=int(sys.argv[4]);source=sys.argv[5]
a,b=fixture(rate,case,take-1);hashes={}
for role,x in [('PRE',a),('POST',b)]:
 raw=x.tobytes();(d/(role+'.f32')).write_bytes(raw);hashes[role]=hashlib.sha256(raw).hexdigest()
rows=[r for r in csv.DictReader(open(source),delimiter='\t') if r['rate']==str(rate) and r['scenario']==case and r['take']==str(take)]
assert len(rows)==7 and all(r['pre_sha']==hashes['PRE'] and r['post_sha']==hashes['POST'] for r in rows)
print(hashes)
