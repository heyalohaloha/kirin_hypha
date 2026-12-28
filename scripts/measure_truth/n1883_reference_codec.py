"""TEST ONLY, ffmpeg/ffprobe independent from pinned JUCE. Original samples synthetic."""
import csv,math,pathlib,subprocess,sys,tempfile,json
import numpy as np
from truth import k_weight,window_power,integrated,true_peak
fmt=[('wav16','wav','pcm_s16le',[]),('wav24','wav','pcm_s24le',[]),('wav32f','wav','pcm_f32le',[]),('aiff24','aiff','pcm_s24be',[]),('flac24','flac','flac',['-sample_fmt','s32','-bits_per_raw_sample','24']),('mp3','mp3','libmp3lame',['-b:a','320k']),('aac','m4a','aac',['-b:a','256k'])]
def run(args,data=None):
 return subprocess.run(['ffmpeg','-nostdin','-hide_banner','-loglevel','error','-threads','1',*args],input=data,capture_output=True)
def probe(p):
 q=subprocess.run(['ffprobe','-v','error','-select_streams','a:0','-show_streams','-show_format','-show_packets','-show_entries','stream=sample_rate,channels,duration_ts,start_time:packet=pts,duration,side_data_list','-of','json',str(p)],capture_output=True)
 return json.loads(q.stdout) if q.returncode==0 else {}
def song(rate,ch,n):
 t=np.arange(n)/rate
 e=np.clip((t-.1)/.02,0,1)*np.clip((n/rate-t)/.025,0,1)*(0.65+.35*np.sin(2*np.pi*1.7*t)**2)
 l=e*(.22*np.sin(2*np.pi*213*t)+.08*np.sin(2*np.pi*1037*t+.4)+.025*np.sin(2*np.pi*5917*t+.73))
 r=e*(.20*np.sin(2*np.pi*371*t+.2)+.1*np.cos(2*np.pi*1733*t)+.03*np.sin(2*np.pi*7717*t))
 return np.stack([l,r][:ch],axis=1).astype('<f4')
def metrics(x,sr):
 if len(x)==0:return None,None
 y=k_weight(x.astype('d'),sr); return integrated(window_power((y*y).sum(axis=1),sr,.4)),true_peak(x.astype('d'),16,64)
def lag(a,b,sr):
 if len(a)<sr//2 or len(b)<sr//2:return ''
 # nonperiodic central 0.3s onset segment plus smooth source envelope; fft crosscorrelation lag after excluding far-period ambiguity
 x=a[:,0].astype('d');y=b[:,0].astype('d')
 n=1<<(len(x)+len(y)-2).bit_length()
 corr=np.fft.irfft(np.fft.rfft(y,n)*np.conj(np.fft.rfft(x,n)),n)
 maxlag=min(sr//10,len(x)-1,len(y)-1)
 z=np.r_[corr[-maxlag:],corr[:maxlag+1]]
 return int(np.argmax(z))-maxlag
def onset(x):
 if not len(x):return ''
 hits=np.where(np.max(np.abs(x),axis=1)>.005)[0]
 return int(hits[0]) if len(hits) else ''
def metric_delta(a,b):return '' if a is None or b is None else b-a
def check_rows(root,out):
 w=csv.writer(out,delimiter='\t',lineterminator='\n')
 w.writerow(['case','rate','ch','format','source_frames','decoded_rate','decoded_frames','reported_pts_duration','delay_padding','source_LUFS','decoded_LUFS','delta_LU','source_TP','decoded_TP','delta_TP','xcorr_lag_samples','onset_shift_samples','strict_decoder','source_byte_exact','result'])
 for rate,ch,n in [(48000,2,115200),(48000,1,115200),(96000,1,230401),(96000,2,230401)]:
  a=song(rate,ch,n); ai,at=metrics(a,rate)
  for key,ext,codec,extra in fmt:
   p=root/f'{rate}-{ch}-{key}.{ext}'
   enc=run(['-y','-f','f32le','-ar',str(rate),'-ac',str(ch),'-i','pipe:0','-c:a',codec,*extra,str(p)],a.tobytes())
   if enc.returncode: w.writerow(['song',rate,ch,key,n,'','','','','','','','','','','','','','','ENCODER_UNAVAILABLE']);continue
   pp=probe(p);st=pp['streams'][0]; dr=int(st['sample_rate']); dc=int(st['channels'])
   q=run(['-i',str(p),'-f','f32le','-acodec','pcm_f32le','pipe:1'])
   strict=run(['-xerror','-i',str(p),'-f','null','-'])
   if q.returncode: w.writerow(['song',rate,ch,key,n,dr,'','','','','','','','','','','','','','DECODE_FAILED']);continue
   b=np.frombuffer(q.stdout,dtype='<f4').reshape(-1,dc); bi,bt=metrics(b,dr);du=metric_delta(ai,bi);dt=metric_delta(at,bt)
   side=[v for packet in pp.get('packets',[]) for v in packet.get('side_data_list',[]) if v.get('side_data_type')=='Skip Samples']
   ll=lag(a,b,rate) if dr==rate and dc==ch else ''
   start=onset(b)-onset(a) if dr==rate and dc==ch and onset(b)!='' and onset(a)!='' else ''
   good=dr==rate and dc==ch and abs(len(b)-len(a))<=1 and ll!='' and abs(ll)<=1 and du!='' and abs(du)<=.1 and dt!='' and abs(dt)<=.1
   w.writerow(['song',rate,ch,key,n,dr,len(b),st.get('duration_ts',''),json.dumps(side,separators=(',',':')),ai,bi,du,at,bt,dt,ll,start,strict.returncode,a.tobytes()==b.tobytes(),'PASS' if good else 'DIFF'])
   if rate==96000 and key=='wav32f':
    rs=run(['-i',str(p),'-af','aresample=48000:resampler=soxr:precision=33','-ar','48000','-f','f32le','-acodec','pcm_f32le','pipe:1'])
    if not rs.returncode:
     z=np.frombuffer(rs.stdout,dtype='<f4').reshape(-1,dc); ri,rt=metrics(z,48000); expected=(n+1)//2
     if dc==1: twin=np.repeat(z,2,axis=1);ti,tt=metrics(twin,48000)
     else:ti=tt=None
     w.writerow(['SRC96to48',rate,ch,key,n,48000,len(z),expected,'',ai,ri,metric_delta(ai,ri),at,rt,metric_delta(at,rt),'','','',False,'length='+str(len(z)==expected)+';monoDupLU='+str(metric_delta(ri,ti))+';monoDupTP='+str(metric_delta(rt,tt))])
 # malformed PCM tail with untouched header; no source file modified
 path=root/'48000-2-wav24.wav'
 for key,src in [('truncated_wav',path),('truncated_aiff',root/'48000-2-aiff24.aiff')]:
  p=root/(key+src.suffix);original=src.read_bytes();p.write_bytes(original[:-48001])
  q=run(['-i',str(p),'-f','f32le','-acodec','pcm_f32le','pipe:1']);strict=run(['-xerror','-i',str(p),'-f','null','-'])
  b=np.frombuffer(q.stdout,dtype='<f4');frames=len(b)//2; i,tp=metrics(b[:frames*2].reshape(-1,2),48000) if frames else (None,None)
  w.writerow(['malformed',48000,2,key,115200,48000,frames,'','','',i,'','',tp,'','','',strict.returncode,False,'REJECT_TRUNCATED' if strict.returncode or frames!=115200 else 'INVESTIGATE'])
 import wave
 for frames in (0,3500,4799,4800,19199,19200,47999):
  p=root/f'short-{frames}.wav';a=song(48000,1,frames)
  with wave.open(str(p),'wb') as f:f.setnchannels(1);f.setsampwidth(2);f.setframerate(48000);f.writeframes(np.rint(a[:,0]*32767).astype('<i2').tobytes())
  q=run(['-i',str(p),'-f','f32le','-acodec','pcm_f32le','pipe:1'])
  b=np.frombuffer(q.stdout,dtype='<f4').reshape(-1,1);i,tp=metrics(b,48000)
  w.writerow(['short',48000,1,'wav16',frames,48000,len(b),'','','',i,'','',tp,'','','',q.returncode,False,'EMPTY' if not len(b) else 'NO_400MS_I' if i is None else 'HAS_I'])
if __name__ == "__main__":
 with tempfile.TemporaryDirectory(prefix='hn1883codec-',dir=sys.argv[2]) as d,open(sys.argv[1],'w') as out:check_rows(pathlib.Path(d),out)
