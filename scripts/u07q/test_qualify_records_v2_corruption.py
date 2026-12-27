from qualify_records_v2 import collect_record,sha
import json,tempfile,pathlib,sys
h={'executable':'REAPER','os_build':'Windows test','architecture':'x64','host_version':'test','wrapper':2,'rate_hz':48000,'frames':256,'channels':2,'precision':32,'clock_source':4,'buffer_frames':256,'prepare':1,'clock_epoch':1}
x={'qualification_trace_version':2,'route':'stopped_pair_relative','commit':'fixed','source':'clean source','pre':h,'post':h,'process':1,'pre_process':1,'post_process':1,'run':'1','take':'1','plan':'1','pair_generation':'1','clock_id':'1','preparation':'1','relative_observation':{'retired':True,'observed':True,'queue_overflow':False,'opened':'24320','closed':'24320','pre_elapsed_ns':'505000000','post_elapsed_ns':'505000000','stopped_position':0,'worker_tag':str((24064<<2)|1),'continuous':True,'eligible':True,'same_worker':True,'same_processing':True}}
blob=json.dumps(x).encode()
with tempfile.TemporaryDirectory(prefix='hn1871-test-only-') as d:
 p=pathlib.Path(d)/'evidence.json'
 print('case\tactual\texpected\tresult');ok=[]
 for case,data,digest,want in [('matching',blob,sha(blob),'RELATIVE_EVIDENCE_ONLY'),('no_receipt',blob,None,'NOT_COMPLETE'),('wrong_receipt',blob,'0'*64,'NOT_COMPLETE'),('truncated',blob[:-4],sha(blob[:-4]),'NOT_COMPLETE'),('duplicate',b'{"route":"foo","route":"bar"}',None,'NOT_COMPLETE'),('nonfinite',b'{"rate":NaN}',None,'NOT_COMPLETE'),('nonobject',b'[]',None,'NOT_COMPLETE')]:
  p.write_bytes(data);got=collect_record(p,'fixed',digest)[6];good=got==want;ok.append(good);print(case,got,want,'OK' if good else 'FAIL',sep='\t')
 p.unlink();got=collect_record(p,'fixed',sha(blob))[6];ok.append(got=='NOT_COMPLETE');print('absent',got,'NOT_COMPLETE','OK' if ok[-1] else 'FAIL',sep='\t')
sys.exit(0 if all(ok) else 1)
