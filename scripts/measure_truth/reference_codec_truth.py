"""Independent, LOCAL fixture generator and ffmpeg comparator; not JUCE native decoder."""
import argparse, math, struct, subprocess, tempfile, pathlib, csv
parser=argparse.ArgumentParser();parser.add_argument('--out',required=True);args=parser.parse_args()
rates=(44100,48000,88200,96000,176400,192000)
formats=[('wav16','wav','pcm_s16le'),('wav24','wav','pcm_s24le'),('wav32','wav','pcm_s32le'),('wavfloat','wav','pcm_f32le'),('aiff16','aiff','pcm_s16be'),('aiff24','aiff','pcm_s24be'),('flac16','flac','flac'),('flac24','flac','flac'),('mp3','mp3','libmp3lame'),('aac','m4a','aac'),('ogg','ogg','libvorbis')]
names=['1k','10k','19k','impulse','LR distinct','square']
def db(x):return 20*math.log10(max(abs(x),1e-30))
def run(*a,input=None):
 return subprocess.run(['ffmpeg','-nostdin','-hide_banner','-loglevel','error','-threads','1',*a],input=input,capture_output=True)
with open(args.out,'w',newline='') as outf,tempfile.TemporaryDirectory(prefix='hn1759codec-') as tmp:
 w=csv.writer(outf,delimiter='\t',lineterminator='\n');w.writerow(['rate','format','case','source_frames','decoded_rate','decoded_frames','level_delta_L_dB','level_delta_R_dB','impulse_offset','status'])
 for sr in rates:
  n=sr//10
  original=[]
  for seg in range(6):
   for i in range(n):
    t=i/sr
    if seg<3:
     f=(1000,10000,19000)[seg];l=.5*math.sin(math.tau*f*t);r=.25*math.sin(math.tau*f*t+.7)
    elif seg==3:l=.5 if i==n//2 else 0.;r=-.25 if i==n//2+3 else 0.
    elif seg==4:l=.5*math.sin(math.tau*1000*t);r=.25*math.sin(math.tau*10000*t)
    else:l=.999 if i%2 else -.999;r=.5 if i%2 else -.5
    original.extend((l,r))
  pcm=struct.pack('<'+'d'*len(original),*original)
  for name,ext,codec in formats:
   path=pathlib.Path(tmp)/('input.'+ext)
   extra=['-sample_fmt','s16' if name=='flac16' else 's32','-bits_per_raw_sample','16' if name=='flac16' else '24'] if ext=='flac' else []
   p=run('-y','-f','f64le','-ar',str(sr),'-ac','2','-i','pipe:0','-c:a',codec,*extra,str(path),input=pcm)
   if p.returncode:
    for label in names:w.writerow([sr,name,label,n*6,'-','-','-','-','-','ENCODER_UNAVAILABLE'])
    continue
   q=run('-i',str(path),'-f','f64le','-acodec','pcm_f64le','pipe:1')
   if q.returncode:
    for label in names:w.writerow([sr,name,label,n*6,'-','-','-','-','-','DECODER_UNAVAILABLE'])
    continue
   probe=subprocess.run(['ffprobe','-v','error','-select_streams','a:0','-show_entries','stream=sample_rate','-of','default=nw=1:nk=1',str(path)],capture_output=True,text=True)
   decoded_rate=int(probe.stdout.strip()) if probe.returncode==0 else 0
   data=struct.unpack('<'+'d'*(len(q.stdout)//8),q.stdout);frames=len(data)//2;lossy=ext in ('mp3','m4a','ogg')
   if lossy and decoded_rate!=sr:
    for label in names:w.writerow([sr,name,label,6*n,decoded_rate,frames,'-','-','-','LOSSY_RATE_CHANGED'])
    continue
   for seg,label in enumerate(names):
    diffs=[]
    for ch in [0,1]:
     a=original[seg*n*2+ch:(seg+1)*n*2:2];b=data[seg*n*2+ch:(seg+1)*n*2:2]
     energy=lambda x:sum(v*v for v in x)/max(len(x),1)
     diffs.append(db(math.sqrt(energy(b)/max(energy(a),1e-30))))
    offset='-'
    if seg==3 and frames>3*n:
     left=data[3*n*2:min(4*n*2,len(data)):2];offset=max(range(len(left)),key=lambda i:abs(left[i]))-n//2
    ok=decoded_rate==sr and frames==6*n and max(map(abs,diffs))<=.01 and (offset=='-' or offset==0)
    w.writerow([sr,name,label,6*n,decoded_rate,frames,*diffs,offset,'LOSSY_RATE_CHANGED' if lossy and decoded_rate!=sr else 'LOSSY_OBSERVED' if lossy else 'PASS' if ok else 'FAIL'])
