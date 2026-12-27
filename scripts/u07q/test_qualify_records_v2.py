import copy,hashlib,importlib.util,io,json,os,sys
from pathlib import Path
from qualify_records_v2 import evaluate_new,valid_span,HDR
from qualify_records_v2 import evaluate_legacy as base2
head='1998e7ca7074f07293328cc790c62917695d38a1'
p={'os_build':'Windows test','architecture':'x64','executable':'TEST ONLY','host_version':'test','wrapper':2,'rate_hz':48000,'frames':256,'channels':2,'precision':32,'buffer_frames':256}
x={'qualification_trace_version':2,'pin':p,'buffer_source':'operator-confirmed DAW setting','commit':head,'source':'clean source','clock':'VST3 continuous','pressed_ns':10000000000,'released_ns':12000000000,'interrupted':False,'status':'take captured','independent_taps':True,'a_quiet_frames':24000,'b_quiet_frames':24000,'paired_clock_closed':1024,'paired_clock_fault':False,'post_clear_capture_coverage':'covered','post_clear_capture_missing_frames':0,'pre_first_frame':256,'pre_end_frame':768,'post_end_frame':768,'receipt_binding':dict(zip(HDR[5:],map(str,range(1,7)))),'passive_observations':{}}
for i,r in enumerate(('pre','post','tap_a','tap_b')):
 x[r]=copy.deepcopy(p);x[r+'_id']='test-'+r;x[r+'_prepare']=str(i+1)
 x['passive_observations'][r]={'checked_ns':9000000000,'callback_ns':8999000000,'native_render':1024,'native':True,'stopped':True,'position_reported':True,'idle':True,'cadence_elapsed_ns':37333333,'cadence_samples':1792,'cadence_callbacks':8,'cadence_prefetch':False}
x['tap_a_positive_ns']=8000000000;x['tap_b_positive_ns']=8000000000
b=(',' .join(HDR)+'\n'+'\n'.join(','.join(map(str,[*v,*range(1,7)])) for v in [(1,10100000000,256,256,256),(1,10200000000,512,256,256),(6,10010000000,0,256,0),(6,10101000000,256,256,0),(6,10201000000,512,256,0)])+'\n').encode()
x['callbacks.csv_sha256']=hashlib.sha256(b).hexdigest()
def run(name,change,expected):
 y=copy.deepcopy(x);data=change(y,b)
 z=base2(y,data,head) if '--old' in sys.argv else evaluate_new(y,data,head,base2)
 actual=','.join(z.get(k,'MISSING') for k in expected)
 good=all(z.get(k)==v for k,v in expected.items())
 print(name,actual,','.join(expected.values()),'OK' if good else 'FAIL',sep='\t')
 return good
def setfield(k,v):
 def change(y,b):y[k]=v;return b
 return change
def obs(k,v):
 def change(y,b):y['passive_observations']['post'][k]=v;return b
 return change
def rem(k):
 def change(y,b):del y[k];return b
 return change
def mutate_csv(a,c,rehash=True):
 def change(y,b):
  b=b.replace(a,c,1)
  if rehash:y['callbacks.csv_sha256']=hashlib.sha256(b).hexdigest()
  return b
 return change
def trunc(y,b):
 b=b[:-1];y['callbacks.csv_sha256']=hashlib.sha256(b).hexdigest();return b
cases=[
 ('complete_native_record',lambda y,b:b,dict(host='PASS',format='PASS',roles='PASS',buffer='PASS',native='PASS',positive='PASS',cadence='PASS',csv_sha='PASS',pre_span='PASS',post_span='PASS',bind='PASS',normal='PASS',pilot='MISSING',current='PASS',relative='NOT_APPLICABLE')),
 ('stale',obs('callback_ns',8000000000),dict(cadence='FAIL',native='FAIL')),
 ('too_few',obs('cadence_callbacks',7),dict(cadence='FAIL')),
 ('wrong_wall',obs('cadence_elapsed_ns',1000),dict(cadence='FAIL')),
 ('missing_position',obs('position_reported',False),dict(cadence='FAIL',native='FAIL')),
 ('not_idle',obs('idle',False),dict(cadence='FAIL',native='FAIL')),
 ('negative_age',obs('callback_ns',9000000001),dict(cadence='FAIL')),
 ('wrong_clock',setfield('clock','pair-relative'),dict(native='FAIL')),
 ('clock_fault',setfield('paired_clock_fault',True),dict(native='FAIL')),
 ('missing_observations',rem('passive_observations'),dict(cadence='MISSING')),
 ('wrong_binding',mutate_csv(b',1,2,3,4,5,6\n',b',1,2,3,99,5,6\n'),dict(bind='FAIL',pre_span='FAIL',post_span='FAIL')),
 ('sha_mismatch',mutate_csv(b',1,2,3,4,5,6\n',b',1,2,3,4,5,7\n',False),dict(csv_sha='FAIL',bind='FAIL')),
 ('truncated_csv',trunc,dict(pre_span='FAIL',post_span='FAIL',bind='FAIL')),
 ('empty_csv',lambda y,b:b'',dict(pre_span='FAIL',post_span='FAIL',bind='FAIL')),
 ('proof_wrong_coverage',setfield('post_clear_capture_coverage','post_receipt_gap'),dict(bind='FAIL')),
 ('not_enough_quiet',setfield('b_quiet_frames',1),dict(bind='FAIL')),
 ('interrupted',setfield('interrupted',True),dict(normal='FAIL')),
 ('historical',setfield('commit','old'),dict(current='FAIL')),
]
print('case\tactual\texpected\tresult')
ok=[run(*c) for c in cases]
sys.exit(0 if all(ok) else 1)
