import sys, subprocess, locale, json, tempfile, os, itertools, hashlib
from pathlib import Path
LOCALES=('C','de_DE.UTF-8','tr_TR.UTF-8','fr_FR.UTF-8','ja_JP.UTF-8')
test_label='TEST ONLY 日本語 🧪 space "quote"'
layout={'layout':'stereo','channel_positions':['L','R'],'loudness_map':['Left','Right'],'mapping_revision':1}
span={'epoch':1,'incarnation':1,'generation':1,'token':42,'sample_rate':48000,'channels':2}
time_observations=[{'span':span,'run':1,'observed':t,'endpoint':t,'clock':1,'usable':True,
                    'continuous_frames':t,'latency_known':False,'clock_origin':0,'playback_start':0,
                    'crest':12.5,'values':[-13.25,None,-1.125,8.25,7.5,.25]}
                   for t in (144000,148800)]
pre={'layout':layout,'v':2,'role':'PRE','instance_id':'test-pre-01','signal_state':'active','name':test_label,
     'daw_session_id':'test-session','watch_owner_id':'test-owner','t':'2026-12-23T12:30:00.000Z',
     'lufs_m':-13.25,'lufs_s':-14.125,'true_peak':-1.125,'crest':12.5,'psr':8.25,'lufs_i':None}
time_wire={'schema':10,'pre_instance_id':'test-pre-01','daw_session_id':'test-session','watch_owner_id':'test-owner',
           'sample_rate':48000,'clock_policy':1,'layout':layout,
           'points':[dict(generation=1,run_id=1,observed_frames=4800,endpoint_samples=4800,source=1,
                          lufs_m=-13.25,lufs_s=None,true_peak=-1.125,correlation=.25,psr=8.25),
                     dict(generation=1,run_id=1,observed_frames=9600,endpoint_samples=9600,source=1,
                          lufs_m=-12.625,lufs_s=-14.125,true_peak=-1.25,correlation=-.5,psr=None)],
           'content_windows':[],'time':{'span':span,'points':time_observations}}
# Python is deliberately a peer fixture at the Rust boundaries: it does not stand in for
# Rust’s native owner/clock/sample admission. C++ Project and Reference use actual source.
def write(path,obj):
 with path.open('w',encoding='utf-8',newline='\n') as file: json.dump(obj,file,ensure_ascii=False,allow_nan=False,separators=(',',':'))
def read(path):
 return json.loads(path.read_text(encoding='utf-8'),parse_constant=lambda v: (_ for _ in ()).throw(ValueError(v)))
def tuples(x):
 if isinstance(x,float): return x.hex()
 if isinstance(x,dict): return {k:tuples(v) for k,v in x.items()}
 if isinstance(x,list): return [tuples(v) for v in x]
 return x
def check(a,b): assert tuples(a)==tuples(b),(a,b)
def identity(pref):
 return ('instance_id','daw_session_id','watch_owner_id') if pref else ('pre_instance_id','daw_session_id','watch_owner_id')
def read_wire(p,time=False):
 o=read(p)
 src=time_wire if time else pre
 assert all(o.get(k)==src[k] for k in identity(not time))
 if time:
  assert o['schema']==10 and o['sample_rate']==48000 and o['layout']==layout
  assert o['time']['span']==span and all(x['span']==span and len(x['values'])==6 for x in o['time']['points'])
  assert len({x['endpoint_samples'] for x in o['points']})==len(o['points'])
 return o
def source_side(op, user_locale, root, adverse='ok'):
 locale.setlocale(locale.LC_ALL,user_locale)
 if op=='send':
  write(root/'pre.json',pre); write(root/'meter_history.json',time_wire)
 elif op=='receive':
  check(read_wire(root/'pre.json'),pre);check(read_wire(root/'meter_history.json',True),time_wire)
  write(root/'return-pre.json',read_wire(root/'pre.json'));write(root/'return-meter_history.json',read_wire(root/'meter_history.json',True))
 elif op=='verify':
  check(read_wire(root/'return-pre.json'),pre);check(read_wire(root/'return-meter_history.json',True),time_wire)
 elif op=='ack':
  (ref,)=root.glob('candidate_preparation_requests/*/*.json'); q=read(ref)
  assert (q['host_process_id'],q['manifest_revision'],q['requested_at_ms'])==(1001,7,369801)
  assert q['format']=='kirin_hypha_reference_candidate_preparation_request'
  ack={k:q[k] for k in ('version','request_id','runtime_instance_id','host_process_id','work_id')}
  ack.update(format='kirin_hypha_reference_candidate_preparation_acknowledgement',
             handled_at_ms=(369800 if adverse=='invalid' else 369802),outcome='prepared',recovery=None,
             prepared_candidate={'preset_id':q['source_preset']['preset_id'],'preset_revision_id':q['source_preset']['revision_id'],
                                 **q['selected_candidate']})
  dest=root/'candidate_preparation_acknowledgements'/ref.relative_to(root/'candidate_preparation_requests')
  dest.parent.mkdir(parents=True,exist_ok=True);write(dest,ack)
 elif op=='negative':
  negatives={'pre.json':dict(pre,lufs_m='-13,25'), 'meter_history.json':dict(time_wire,watch_owner_id='wrong-owner')}
  for n,obj in negatives.items():
   path=root/('negative-'+n);write(path,obj)
   try:
    val=read_wire(path,n=='meter_history.json')
    if n=='pre.json':assert type(val['lufs_m']) is float
   except AssertionError:continue
   raise AssertionError('negative accepted '+n)
 else:raise ValueError(op)
def run(probe):
 this=Path(__file__).resolve()
 def active(*args,python=False):
  cmd=([sys.executable,'-B',str(this),'side'] if python else [str(probe)])+list(map(str,args))
  subprocess.run(cmd,check=True,env={**os.environ,'LC_ALL':str(args[1]),'LANG':str(args[1])},capture_output=False)
 print('sender\treceiver\tPRE_JSON_fixture\tTIME_history_fixture\tPROJECT_BINARY_XML_reader_writer\tREFERENCE_product_request_ack_reader_test_peer\tnegatives',flush=True)
 with tempfile.TemporaryDirectory(prefix='h751-xlocale-') as d:
  for n,(a,b) in enumerate(itertools.product(LOCALES,repeat=2),1):
   path=Path(d)/f'TEST ONLY {n:02} 日本語 🧪 with space';path.mkdir()
   active('send',a,path,'ok')
   active('send',a,path,'ok',python=True);active('receive',b,path,'ok',python=True);active('verify',a,path,'ok',python=True)
   active('restore',b,path,'ok');assert (path/'restored-values.txt').read_text(encoding='utf-8')=='1.25,12.5'
   active('ack',b,path,'ok',python=True);active('confirm',a,path,'ok')
   active('negative',b,path,'ok',python=True)
   project=path/'試験 Project 🧪.bin'; corrupt=project.read_bytes().replace(b'1.25',b'1,,5')
   assert b'1,,5' in corrupt
   project.write_bytes(corrupt);active('restore',b,path,'invalid')
   active('ack',b,path,'invalid',python=True);active('confirm',a,path,'invalid')
   print(a,b,'OK','OK','OK','OK','4 rejected',sep='\t',flush=True)
if __name__=='__main__':
 if sys.argv[1]=='side':source_side(sys.argv[2],sys.argv[3],Path(sys.argv[4]),sys.argv[5])
 else:run(Path(sys.argv[1]).resolve())
