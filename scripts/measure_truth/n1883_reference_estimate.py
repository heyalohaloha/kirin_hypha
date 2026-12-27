"""Independent ffmpeg decode and bounded reader model; NOT native JUCE evidence."""
import csv, hashlib, sys, tempfile
from pathlib import Path
import numpy as np
from n1883_reference_codec import song, run, metrics
def count_model(real,estimate,rate=48000):
 limit=estimate*2+rate*10
 actual=len(real)
 return None if actual<=0 or actual>=limit else actual
def vals(x):
 i,tp=metrics(x,48000)
 return i,tp
def shown(x):return '' if x is None else x
def main():
 w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n')
 w.writerow(['format','channels','case','WAV_frames','header_model_frames','decoded_frames','new_count','source_LUFS','source_TP','decode_LUFS','decode_TP','old_LUFS','old_TP','new_LUFS','new_TP','match_gain_to_source','pcm_sha256','unchanged_if_accurate','strict_actual_decoder_rc'])
 with tempfile.TemporaryDirectory(prefix='n1883-estimate-') as tmp:
  for c in (1,2):
   a=song(48000,c,115200); ai,at=vals(a)
   for fmt,ext,enc,extra in [('MP3','mp3','libmp3lame',['-q:a','3','-write_xing','0']),('AAC','aac','aac',['-b:a','192k','-f','adts'])]:
    path=Path(tmp)/f'{fmt}{c}.{ext}'
    assert run(['-y','-f','f32le','-ar','48000','-ac',str(c),'-i','pipe:0','-c:a',enc,*extra,str(path)],a.tobytes()).returncode==0
    cut=Path(tmp)/f'{fmt}{c}-cut.{ext}'; b=path.read_bytes();cut.write_bytes(b[:int(len(b)*.60)])
    for mode in ('long estimate','short estimate','exact estimate','truncated file'):
     src=cut if mode=='truncated file' else path
     decoded=run(['-i',str(src),'-f','f32le','-acodec','pcm_f32le','pipe:1'])
     strict=run(['-xerror','-i',str(src),'-f','null','-'])
     x=np.frombuffer(decoded.stdout,dtype='<f4').reshape(-1,c); assert len(x)>0
     declared=len(x)+24000 if mode=='long estimate' else len(x)-24000 if mode=='short estimate' else len(x) if mode=='exact estimate' else len(a)
     old=np.zeros((declared,c),dtype='<f4');old[:min(len(x),declared)]=x[:min(len(x),declared)]
     n=count_model(x,declared); assert n==len(x)
     xi,xt=vals(x); oi,ot=vals(old)
     # Corrected gains replace original stored facts only above packet threshold.
     ni,nt=vals(x) if abs(n-declared)>1152 else (oi,ot)
     gain=ai-ni if ai is not None and ni is not None else None
     same=(old.tobytes()==x.tobytes() and oi==ni and ot==nt) if mode=='exact estimate' else ''
     if mode=='exact estimate': assert same
     w.writerow([fmt,c,mode,len(a),declared,len(x),n,ai,at,xi,xt,oi,ot,ni,nt,shown(gain),hashlib.sha256(x.tobytes()).hexdigest(),same,strict.returncode])
 assert count_model(np.zeros((48000,1),dtype='f4'),48000)==48000
 assert count_model(np.zeros((0,1),dtype='f4'),48000) is None
 assert count_model(np.zeros((480002,1),dtype='f4'),1) is None
if __name__=='__main__':main()
