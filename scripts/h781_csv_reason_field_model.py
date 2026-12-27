import re,csv,io
from pathlib import Path
import sys
old=Path(sys.argv[1])/'crates/kirin_measure/src'
new=Path(sys.argv[2])/'crates/kirin_measure/src'
def extract(p):
 return [x for x in re.findall(r'"([^"\n]*\{(?:identity|lead)\}[^"\n]*)"',p.read_text()) if ('\\r\\n' in x or 'not_measured,' in x) and ',' in x and ('{lead}' in x or x.startswith('{identity},'))]
def substitute(fmt):
 fmt=fmt.replace('{lead}','identity,1,3,1000,-3600').replace('{category}','capture_gain,dB')
 return re.sub(r'\{[^}]*\}','x',fmt).replace('\\r\\n','')
def fields(row):return next(csv.reader(io.StringIO(row)))
count=0
for name in ['measure_auto_file.rs','measure_auto_file_end.rs','measure_auto_file_cursor.rs']:
 a,b=extract(old/name),extract(new/name);assert len(a)==len(b),(name,len(a),len(b))
 for i,(x,y) in enumerate(zip(a,b)):
  a0,b0=substitute(x),substitute(y)
  if 'tail_gain_100ms' in a0:
   a0+=','*10;b0+=','*10+',STILL MOVING; last 100 ms gain -1.000000 dB'
  elif 'not_measured,' in a0:
   b0+=',NO USABLE TAIL'
  av,bv=fields(a0),fields(b0)
  assert len(av)==24 and len(bv)==25 and av==bv[:24],(name,i,len(av),len(bv),av,bv)
  count+=1;print(name,i,len(av),len(bv),bv[24])
# Independent round-trip CSV shape: fixed reason, special delimiters, non-ASCII, absent.
for reason in ['', 'NO USABLE TAIL','STILL MOVING; last 100 ms gain -1.000000 dB','a,b','a"b','a\nb','測定なし']:
 sink=io.StringIO(newline='');csv.writer(sink,lineterminator='\r\n').writerow(['x']*24+[reason]);got=next(csv.reader(io.StringIO(sink.getvalue())))
 assert got==['x']*24+[reason]
print('source-derived rows',count,'independent CSV roundtrip',7)
