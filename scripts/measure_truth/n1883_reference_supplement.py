import n1883_reference_codec as codec, tempfile,pathlib,sys,subprocess,csv,numpy as np,math
from scipy.signal import resample_poly
with tempfile.TemporaryDirectory(prefix='hn1883-supp-',dir=sys.argv[2]) as d,open(sys.argv[1],'w') as out:
 root=pathlib.Path(d);w=csv.writer(out,delimiter='\t',lineterminator='\n');w.writerow(['case','src_rate','channels','format','frames_in','output_rate','frames_out','expected_frames','LUFS_in','LUFS_out','delta_LU','TP_in','TP_out','delta_TP','xcorr_lag','onset_delta','result'])
 for rate,ch,n in [(48000,1,115200),(48000,2,115200),(96000,1,230401),(96000,2,230401)]:
  a=codec.song(rate,ch,n);ai,at=codec.metrics(a,rate)
  if rate==96000:
   # independent full convolution polyphase Kaiser; host rate/sample count ceil 
   z=resample_poly(a.astype('d'),1,2,axis=0,window=('kaiser',12.)).astype('<f4');ri,rt=codec.metrics(z,48000);exp=(n+1)//2
   w.writerow(['SRC96to48',rate,ch,'wav32f',n,48000,len(z),exp,ai,ri,ri-ai,at,rt,rt-at,'','','PASS' if len(z)==exp and abs(ri-ai)<=.1 and abs(rt-at)<=.1 else 'DIFF'])
   if ch==1:
    b=np.repeat(z,2,axis=1);bi,bt=codec.metrics(b,48000)
    w.writerow(['monoDup',48000,1,'wav32f',len(z),48000,len(b),len(z),ri,bi,bi-ri,rt,bt,bt-rt,0,0,'PASS' if abs(bi-ri-10*math.log10(2))<1e-8 and bt==rt else 'DIFF'])
  for key,ext,enc,extra in codec.fmt:
   if key not in ('wav32f','mp3','aac'): continue
   p=root/f'{rate}-{ch}-{key}.{ext}';o=root/f'{rate}-{ch}-{key}-core.wav'
   q=codec.run(['-y','-f','f32le','-ar',str(rate),'-ac',str(ch),'-i','pipe:0','-c:a',enc,*extra,str(p)],a.tobytes())
   if q.returncode:continue
   ca=subprocess.run(['afconvert','-f','WAVE','-d','LEF32',str(p),str(o)],capture_output=True)
   if ca.returncode:
    w.writerow(['CoreAudio',rate,ch,key,n,'','','','','','','','','','','','UNAVAILABLE '+ca.stderr.decode(errors='replace').strip().replace('\n',' ')]);continue
   dr=int(codec.probe(o)['streams'][0]['sample_rate']);q=codec.run(['-i',str(o),'-f','f32le','-acodec','pcm_f32le','pipe:1']);b=np.frombuffer(q.stdout,dtype='<f4').reshape(-1,ch);bi,bt=codec.metrics(b,dr)
   ll=codec.lag(a,b,rate) if dr==rate else '';od=codec.onset(b)-codec.onset(a) if dr==rate else ''
   w.writerow(['CoreAudio',rate,ch,key,n,dr,len(b),n,ai,bi,bi-ai,at,bt,bt-at,ll,od,'PASS' if dr==rate and abs(len(b)-n)<=1 and abs(ll)<=1 and abs(bi-ai)<=.1 and abs(bt-at)<=.1 else 'DIFF'])
