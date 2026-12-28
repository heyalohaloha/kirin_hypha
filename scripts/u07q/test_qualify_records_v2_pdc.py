"""Independent generated sample delay, corruption and proof tests. TEST ONLY."""
import copy,hashlib,struct
import numpy as np
from qualify_records_v2 import pilot_check
from sys import exit
print('rate\tch\tlag\tcase\tactual\texpected\tresult')
ok=[]
def fixture(rate,c,lag):
 rng=np.random.default_rng(1871+rate+c)
 ref=rng.normal(0,.05,8192).astype('<f4')
 mstart=1000;skip=100;start=mstart+skip; frames=rate+len(ref)+8
 a=np.zeros((frames+skip,c),dtype='<f4');a[skip:skip+len(ref),:]=ref[:,None]
 b=np.zeros_like(a);m=np.zeros_like(a);m[skip+lag:skip+lag+len(ref),:]=ref[:,None]
 pcm={'A.f32':a.tobytes(),'B.f32':b.tobytes(),'M.f32':m.tobytes()}
 q={'channels':c,'rate_hz':rate,'program_frames':len(ref),'sync_frames':4096,'a_reference_frame':start,'m_offset_frames':skip,'input_frames':frames,'b_max':0.,'pilot_lag_samples':[float(lag)]*c,'pilot_normalized_peak':[1.]*c,'program_digest':hashlib.sha256(struct.pack('<IQQ',rate,4096,len(ref))+ref.tobytes()).hexdigest()}
 x={'pin':{'channels':c,'rate_hz':rate},'a_first_frame':1000,'b_first_frame':1000,'m_first_frame':mstart,'pdc_judge_observation':q}
 for k,v in pcm.items():x[k+'_sha256']=hashlib.sha256(v).hexdigest()
 return x,pcm
def case(rate,c,lag,name,want,fn):
 x,p=fixture(rate,c,lag);fn(x,p)
 try:got=pilot_check(x,p)
 except (KeyError,ValueError):got='FAIL'
 good=got==want;ok.append(good);print(rate,c,lag,name,got,want,'OK' if good else 'FAIL',sep='\t')
for rate in (44100,48000,88200,96000,176400,192000):
 for c in (1,2):
  for lag in (0,57,rate):
   case(rate,c,lag,'direct','PASS',lambda x,p:None)
  case(rate,c,57,'claimed_wrong_lag','FAIL',lambda x,p:x['pdc_judge_observation']['pilot_lag_samples'].__setitem__(c-1,59))
  case(rate,c,57,'wrong_digest','FAIL',lambda x,p:x['pdc_judge_observation'].__setitem__('program_digest','0'*64))
  case(rate,c,57,'missing_metadata','MISSING',lambda x,p:x.pop('pdc_judge_observation'))
  def leak(x,p):
   b=bytearray(p['B.f32']);struct.pack_into('<f',b,0,1e-7);p['B.f32']=bytes(b);x['B.f32_sha256']=hashlib.sha256(b).hexdigest()
  case(rate,c,57,'B_leak_exact_limit','FAIL',leak)
  def truncated(x,p):
   p['M.f32']=p['M.f32'][:-4]
  case(rate,c,57,'truncated_M','FAIL',truncated)
exit(0 if all(ok) else 1)
