"""Independent provenance model of which accepted sample support CAN be compared.
Does not prove DAW or product shared-clock evidence."""
import csv,sys
from dataclasses import dataclass
from pathlib import Path
@dataclass(frozen=True)
class Window:
  take:int
  start:int
  frames:int
  rate:int
  active:bool=True
  proof:bool=True
def reason(a,b):
 if not a.active or not b.active:return 'inactive/bypass'
 if not a.proof or not b.proof:return 'shared render identity unproved'
 if a.rate!=b.rate:return 'different rate'
 if a.take!=b.take:return 'different playback occurrence'
 if a.start!=b.start or a.frames!=b.frames:return 'different sample support'
 return ''
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n')
w.writerow(['rate','channels','state','case','PRE_support','POST_support','delta','reason','native'])
rows=list(csv.DictReader(open(sys.argv[1]),delimiter='\t'))
for r in rows:
 sr=int(r['rate']);ch=int(r['channels']);good=Window(2,sr*8,sr*4,sr)
 states=[
 ('loop wrap',Window(1,sr*8,sr*4,sr)),('seek forward',Window(2,sr*4,sr*4,sr)),
 ('seek backward',Window(2,sr*12,sr*4,sr)),('stop/resume',Window(1,sr*8,sr*4,sr)),
 ('head restart',Window(1,sr*8,sr*4,sr)),('bypass',Window(2,sr*8,sr*4,sr,False)),
 ('silence 10s',Window(2,sr*8,sr*4,sr,False)),('rate change',Window(2,sr*8,sr*4,48000 if sr!=48000 else 44100)),
 ('record start',Window(2,sr*8,sr*3,sr))]
 for state,bad in states:
  why=reason(good,bad);assert why
  w.writerow([sr,ch,state,'not matched',repr(good),repr(bad),'—',why,'NOT_RUN'])
  assert not reason(good,good)
  delta=float(r['shared_I_difference']);assert abs(delta+6)<1e-9
  w.writerow([sr,ch,state,'matched synthetic',repr(good),repr(good),delta,'same support and gain, independent','NOT_RUN'])
