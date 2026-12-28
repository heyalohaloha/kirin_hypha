from qualify_records_v2 import relative_check
import copy,sys
head='TEST ONLY FIXED'
h={'executable':'REAPER','os_build':'Windows test','architecture':'x64','host_version':'test','wrapper':2,'rate_hz':48000,'frames':256,'channels':2,'precision':32,'clock_source':4,'buffer_frames':256,'prepare':1,'clock_epoch':1}
x={'qualification_trace_version':2,'route':'stopped_pair_relative','commit':head,'source':'clean source','pre':h,'post':copy.deepcopy(h),'process':1,'pre_process':1,'post_process':1,'run':'1','take':'1','plan':'1','pair_generation':'1','clock_id':'1','preparation':'1','relative_observation':{'retired':True,'observed':True,'queue_overflow':False,'opened':'24320','closed':'24320','pre_elapsed_ns':'505000000','post_elapsed_ns':'505000000','stopped_position':0,'worker_tag':str((24064<<2)|1),'continuous':True,'eligible':True,'same_worker':True,'same_processing':True}}
s=x['relative_observation']
print('case\tactual\texpected\tresult')
ok=[]
def check(name,want,route_changes=None,host_changes=None,root_changes=None):
 y=copy.deepcopy(x);y['relative_observation'].update(route_changes or {});y['post'].update(host_changes or {});y.update(root_changes or {});z=relative_check(y,head);good=z['relative']==want;ok.append(good)
 print(name,z['relative'],want,'OK' if good else 'FAIL',sep='\t')
check('same_worker_closed_0.5sec','PASS')
for k,v in [('same_worker',False),('same_processing',False),('continuous',False),('eligible',False),('queue_overflow',True),('opened','24321'),('closed','23999'),('pre_elapsed_ns','499999999'),('post_elapsed_ns','499999999'),('worker_tag','6')]:
 check(k,'FAIL',{k:v})
check('use_before_retire','MISSING',{'retired':False})
check('successor_borrow','MISSING',{'observed':False})
check('not_pair_clock','FAIL',host_changes={'clock_source':1})
check('wrong_rate','FAIL',host_changes={'rate_hz':44100})
check('zero_run','FAIL',root_changes={'run':'0'})
check('split_process','FAIL',root_changes={'pre_process':2})
sys.exit(0 if all(ok) else 1)
