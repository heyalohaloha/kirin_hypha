"""No audio is emitted. Two hypothetical host schedules produce identical
observable stopped callback evidence during silent qualification."""
import csv,pathlib,sys,hashlib,json,math
RATE=48000
def flow(frames,delay):
    out=[];period=frames*1_000_000_000//RATE
    count=max(52, math.ceil(.5*RATE/frames)+2)
    for i in range(count):
        tick=1_000_000_000+i*period
        # Same observed process instance/worker/frozen transport, no native clock.
        # The hidden host block source differs; qualification zeros hide it.
        for j,role in enumerate(('PRE','POST')):
            observed=(i,role,tick+j*100000,frames,528,4800,0,0,1,1,1,hashlib.sha256(bytes(frames*2*4)).hexdigest())
            hidden=(i if role=='PRE' else i-delay)*frames
            out.append((observed,hidden))
    return out
p=pathlib.Path(sys.argv[1]);p.mkdir(parents=True,exist_ok=True)
with (p/'counterexamples.tsv').open('w',newline='') as f:
 w=csv.writer(f,delimiter='\t');w.writerow(('geometry','tick_no','endpoint','wall_ns','frames','device_setting','frozen_project','native_clock_valid','system_time_valid','worker','processing','stopped','synthetic_zero_pcm_sha256','A_hidden_origin','B_hidden_origin'))
 for frames in (264,528,1056):
  a=flow(frames,0);b=flow(frames,1);assert [x[0] for x in a]==[x[0] for x in b]
  for (obs,aa),(same,bb) in zip(a,b):
   assert obs==same
   if obs[1]=='POST':assert aa-bb==frames
   w.writerow((frames,*obs,aa,bb))
  assert a[-2][0][2]-a[0][0][2]>=500_000_000
  sha=hashlib.sha256(json.dumps([x[0] for x in a],separators=(',',':')).encode()).hexdigest()
  print(frames,len(a),'callbacks identical',sha,'offset distinction',frames)
with (p/'geometry.tsv').open('w',newline='') as f:
 w=csv.writer(f,delimiter='\t');w.writerow(('device_confirmed','pre_frames','post_frames','native_clock','same_worker','processing','observed_order','diagnostic','physical_origin_proven'))
 for a in (264,528,1056):
  for b in (264,528,1056):
   for op in (0,1):
    same_worker=op==0;ok=a==b and same_worker
    w.writerow((528,a,b,'absent',same_worker,'same' if same_worker else 'different','PRE-POST','eligible geometry ONLY' if ok else 'reject relative geometry','no'))
print('All rows identical on observed fields; 18 geometry combinations; no product execution')
