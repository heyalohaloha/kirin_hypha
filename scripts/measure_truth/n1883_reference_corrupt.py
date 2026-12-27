"""Compressed truncation: independent ffmpeg/ffprobe. No product verdict inferred."""
import n1883_reference_codec as codec, csv,pathlib,sys,tempfile,numpy as np
with tempfile.TemporaryDirectory(dir=sys.argv[2]) as td,open(sys.argv[1],'w') as out:
 w=csv.writer(out,delimiter='\t',lineterminator='\n');w.writerow(['format','removed_bytes','source_frames','decoded_bytes','decoded_frames','ordinary_rc','strict_rc','probe_streams','verdict'])
 root=pathlib.Path(td);a=codec.song(48000,2,115200)
 for name,ext,enc,extra in codec.fmt:
  if name not in ('flac24','mp3','aac'):continue
  f=root/('original.'+ext);e=codec.run(['-y','-f','f32le','-ar','48000','-ac','2','-i','pipe:0','-c:a',enc,*extra,str(f)],a.tobytes())
  if e.returncode:continue
  raw=f.read_bytes()
  for drop in (1,37,len(raw)//10):
   p=root/('corrupt.'+ext);p.write_bytes(raw[:-drop])
   q=codec.run(['-i',str(p),'-f','f32le','-acodec','pcm_f32le','pipe:1']);r=codec.run(['-xerror','-i',str(p),'-f','null','-'])
   w.writerow([name,drop,len(a),len(q.stdout),len(q.stdout)//8,q.returncode,r.returncode,len(codec.probe(p).get('streams',[])),'INDEPENDENT_REFUSAL' if r.returncode else 'DECODER_ACCEPTED_OR_PADDED'])
