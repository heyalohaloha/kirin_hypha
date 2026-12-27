"""Local synthetic codec fixture(s); independent of product."""
import csv,pathlib,sys,tempfile,struct,math,json
import numpy as np
import n1883_reference_codec as codec
fmts=[('wav16','wav','pcm_s16le',[]),('wav24','wav','pcm_s24le',[]),('wav32f','wav','pcm_f32le',[]),('aiff24','aiff','pcm_s24be',[]),('flac24','flac','flac',['-sample_fmt','s32','-bits_per_raw_sample','24'])]
with tempfile.TemporaryDirectory(dir=sys.argv[2],prefix='hn1883r2') as td,open(sys.argv[1],'w') as out:
 root=pathlib.Path(td);w=csv.writer(out,delimiter='\t',lineterminator='\n');w.writerow(['case','fmt','rate','ch','input_frames','cut','bytes','ordinary_rc','strict_rc','decoded_frames','source_I','decoded_I','pad_I','delta_I','decoded_TP','pad_TP','delta_TP','gain_change','status'])
 # support fixtures: 1 frame, 1 second, one PCM read block/FLAC packet 4096 samples
 for key,ext,enc,extra in fmts:
  for rate in [44100,48000,96000]:
   for ch in [1,2]:
    for n in [1,rate,4096]:
     a=np.full((n,ch),.125,dtype='<f4');p=root/('test.'+ext)
     e=codec.run(['-y','-f','f32le','-ar',str(rate),'-ac',str(ch),'-i','pipe:0','-c:a',enc,*extra,str(p)],a.tobytes())
     if e.returncode:w.writerow(['valid',key,rate,ch,n,'none',0,e.returncode,'','','','','','','','','','','ENCODER_FAILED']);continue
     q=codec.run(['-i',str(p),'-f','f32le','-acodec','pcm_f32le','pipe:1']);r=codec.run(['-xerror','-i',str(p),'-f','null','-']);frames=len(q.stdout)//(4*ch)
     w.writerow(['valid',key,rate,ch,n,'none',p.stat().st_size,q.returncode,r.returncode,frames,'','','','','','','','','PASS' if q.returncode==0 and r.returncode==0 and frames==n else 'DIFF'])
 # 3 formats x 3 cuts. Header/mid/last frame. Short file tests use unchanged declaration.
 for key,ext,enc,extra in (fmts[1],fmts[3],fmts[4]):
  a=codec.song(48000,2,115200);p=root/('original.'+ext)
  q=codec.run(['-y','-f','f32le','-ar','48000','-ac','2','-i','pipe:0','-c:a',enc,*extra,str(p)],a.tobytes());assert q.returncode==0
  raw=p.read_bytes()
  for label,k in [('header',16),('middle',len(raw)//2),('last_frame',len(raw)-(6 if key!='flac24' else 1))]:
   p2=root/('damaged.'+ext);p2.write_bytes(raw[:k])
   q=codec.run(['-i',str(p2),'-f','f32le','-acodec','pcm_f32le','pipe:1']);r=codec.run(['-xerror','-i',str(p2),'-f','null','-']);frames=len(q.stdout)//8
   w.writerow(['cut',key,48000,2,len(a),label,k,q.returncode,r.returncode,frames,'','','','','','','','','REFUSE' if r.returncode or frames!=len(a) else 'DIFF'])
 # 2 lossy formats, 3 lengths, silence padding experiment with continuous signal near tail.
 for key,ext,enc,extra in codec.fmt[-2:]:
  a=codec.song(48000,2,115200);ai,at=codec.metrics(a,48000);p=root/('original.'+ext);q=codec.run(['-y','-f','f32le','-ar','48000','-ac','2','-i','pipe:0','-c:a',enc,*extra,str(p)],a.tobytes());assert q.returncode==0;raw=p.read_bytes()
  for label,k in [('header',16),('middle',len(raw)//2),('near_end',len(raw)-37)]:
   p2=root/('damaged.'+ext);p2.write_bytes(raw[:k]);q=codec.run(['-i',str(p2),'-f','f32le','-acodec','pcm_f32le','pipe:1']);r=codec.run(['-xerror','-i',str(p2),'-f','null','-'])
   frames=len(q.stdout)//8
   if not frames:
    w.writerow(['lossy_cut',key,48000,2,len(a),label,k,q.returncode,r.returncode,0,ai,'','','','','','','','NO_DECODED_PCM']);continue
   x=np.frombuffer(q.stdout,dtype='<f4').reshape(-1,2);di,dt=codec.metrics(x,48000)
   z=np.pad(x,((0,max(0,len(a)-len(x))),(0,0)));pi,pt=codec.metrics(z,48000)
   dI=pi-di if di is not None and pi is not None else None;dT=pt-dt if dt is not None and pt is not None else None
   w.writerow(['lossy_cut',key,48000,2,len(a),label,k,q.returncode,r.returncode,frames,ai,di,pi,dI,dt,pt,dT,-dI if dI is not None else None,'CHANGED' if dI is not None and abs(dI)>1e-9 or dT is not None and abs(dT)>1e-9 else 'SAME'])
 # Boundary that proves padding can turn partial real-signal blocks into Integrated
 for n in [19199,19200,57601]:
  x=np.stack([.3*np.sin(np.arange(n)*2*np.pi*1000/48000)]*2,axis=1).astype('f4')
  z=np.pad(x,((0,48000),(0,0)));di,dt=codec.metrics(x,48000);pi,pt=codec.metrics(z,48000);dI=None if di is None else pi-di
  w.writerow(['pad_counterexample','decoded_PCM_model',48000,2,len(x),'tail_1s',0,0,0,len(x),'',di,pi,dI,dt,pt,pt-dt,None if dI is None else -dI,'CHANGED' if di is None or abs(dI)>1e-9 else 'SAME'])
