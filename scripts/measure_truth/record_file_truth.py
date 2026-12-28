"""Synthetic 60s Record oracle; no actual user project data or device operations."""
import csv,sys,math,pathlib,datetime,zoneinfo
import numpy as np
from scipy.signal import lfilter
from truth import coefficients,window_power,loudness,integrated,loudness_range,true_peak
rate=48000; n=rate*60; t=np.arange(n,dtype=np.float64)/rate
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow(['scope','field','unit','truth','storage_round','note'])
def row(scope,key,unit,v,digits=None,note=''):
 if v is None:w.writerow([scope,key,unit,'missing','omit',note]);return
 rounded='unserialized' if digits is None else math.copysign(math.floor(abs(v)*10**digits+.5)/10**digits,v)
 w.writerow([scope,key,unit,v,rounded,note])
for name,sections in [('steady',[-24,-24,-24]),('steps',[-36,-18,-24])]:
 a=np.repeat(10**(np.asarray(sections)/20),20*rate);wave=(a*np.sin(2*np.pi*1000*t)).astype(np.float32)
 pcm=np.stack((wave,wave),axis=1)
 # identical stereo channels; compute independent K-filter once and double power
 y=wave.astype(np.float64)
 for b,den in coefficients(rate): y=lfilter(b,den,y)
 p=2*y*y;m=window_power(p,rate,.4);s=window_power(p,rate,3.)
 i=integrated(m);tp=max(true_peak(pcm[max(0,j-rate//20):min(n,j+rate//20)],16,64) for j in [0,rate*10,rate*20,rate*40,n-rate//20]);peak=20*math.log10(float(np.max(np.abs(wave))));crest=peak-10*math.log10(float(np.mean(wave.astype(np.float64)**2)))
 row(name,'lufs_i','LUFS',i,1,'BS.1770 gates');row(name,'lra','LU',loudness_range(s),1,'Tech3342 independent percentile');row(name,'max_lufs_s','LUFS',max(loudness(v) for v in s),None,'not a direct field in f7c5');row(name,'session_true_peak','dBTP',tp,None,'independent local exact signal reconstruction; PLR uses this before rounding');row(name,'plr','dB',tp-i,1,'independent raw TP minus I');row(name,'sample_peak','dBFS',peak,None,'not direct field');row(name,'crest_session','dB',crest,None,'not a session direct field; frame crest below');row(name,'corr','ratio',1.0,None,'identical stereo, not direct field');row(name,'duration_samples','native frames',n,0,'exact');row(name,'duration_frames_48k','48k frames',n,0,'exact');row(name,'duration_ms','ms',60000,0,'exact');row(name,'trace_slots','count',600,0,'100ms endpoints; first core windows may be unavailable')
 for k,v in enumerate(m):
  endpoint=(k+4)*rate//10;f=wave[endpoint-rate*4//10:endpoint].astype(np.float64);peak_window=float(np.max(np.abs(f)));rms=float(np.sqrt(np.mean(f*f)));scope=f'{name}/endpoint-{endpoint}'
  row(scope,'t_ms','ms',endpoint*1000//rate,0,'complete 400ms endpoint');row(scope,'lufs_m','LUFS',loudness(v),1,'complete only');row(scope,'crest','dB',20*math.log10(peak_window/rms),1,'pooled stereo identical');
 if len(sys.argv)>1:
  d=pathlib.Path(sys.argv[1]);d.mkdir(parents=True,exist_ok=True);pcm.astype('<f4').tofile(d/(name+'.f32'))
for sr in [44100,48000,88200,96000,176400,192000]:
 for native in [0,1,sr//10-1,sr//10,sr//10+1,sr*60-1,sr*60,sr*60+1]:
  scope=f'duration/{sr}/{native}';row(scope,'native','frames',native,0,'raw native');row(scope,'48k_floor','frames',native*48000//sr,0,'producer floor exact integer');row(scope,'whole_100ms','slots',native//(sr//10),0,'complete slots only')
for zone in ['Asia/Tokyo','UTC','America/New_York','Europe/London']:
 for utc in ['2026-03-08T06:59:59+00:00','2026-03-08T07:00:00+00:00','2026-11-01T05:30:00+00:00','2026-11-01T06:30:00+00:00','2026-10-25T00:30:00+00:00','2026-10-25T01:30:00+00:00']:
  local=datetime.datetime.fromisoformat(utc).astimezone(zoneinfo.ZoneInfo(zone));w.writerow(['timezone/'+zone,'compact local','wall clock',local.strftime('%Y%m%dT%H%M%S'),local.isoformat(),utc+'; fold='+str(local.fold)+'; exact UTC identity retained'])
