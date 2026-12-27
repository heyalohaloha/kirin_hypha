"""Read only tracked schema declarations; no product data or credentials."""
import pathlib,re,csv,sys
root=pathlib.Path(sys.argv[1]); rel='crates/kirin_measure/src/'
files=['plugin_data_file.rs','plugin_data.rs','record_clock_facts.rs','record_expected.rs','record_pass_journal.rs','trace_alignment.rs']
structures={}
for path in files:
 lines=(root/(rel+path)).read_text().splitlines();i=0
 while i<len(lines):
  match=re.match(r'^pub struct (\w+)\s*\{',lines[i])
  if not match:i+=1;continue
  name=match[1];i+=1;items=[];comments=[];attrs=[]
  while i<len(lines) and not lines[i].startswith('}'):
   ln=lines[i].strip()
   if ln.startswith('///'):comments.append(ln[3:].strip())
   elif ln.startswith('#['):attrs.append(ln)
   elif (m:=re.match(r'pub\s+(\w+)\s*:\s*(.+),$',ln)):
    field,typ=m.groups();attribute=' '.join(attrs);wire=re.search(r'rename\s*=\s*"([^"]+)"',attribute);items.append((wire[1] if wire else field,typ,i+1,' '.join(comments),attribute,rel+path));comments=[];attrs=[]
   i+=1
  structures[name]=items
  i+=1
metrics={'lufs_i':('LUFS','EBU global','Watch/Record I'), 'lra':('LU','EBU loudness range','Record LRA'), 'plr':('dB','session peak dBTP minus I, before rounding','Record PLR'),'lufs_m':('LUFS','400ms K-weighted momentary','Record TRACE M'), 'true_peak':('dBTP','recent 400ms intersample peak','TRACE TP not session max'), 'crest':('dB','sample peak dBFS minus pooled RMS dBFS','TRACE crest'), 'psr':('dB','sample peak dBFS minus LUFS-S','TRACE PSR'),'n_prime':('sone/Bark','20 groups of 12 specific-loudness bins averaged; not summed total','Record N per band'),'n_prime_total':('sone','ISO 532-1 temporal total loudness','Record N'), 'sharpness':('acum','DIN 45692 model with digital 1Pa/FS assumption','Record Sharpness'), 'psb':('ratio, historical Record PSB; not normalized display shares','specific loudness group mean / total; spectral_balance.rs:34','Record PSB'), 'trace_pair_alignment_score':('ratio','legacy staging only','not current display')}

def meaning(k,t,doc):
 if k in metrics:return metrics[k]
 if 'timestamp' in k or k in ('heartbeat','wall_clock_start','wall_clock_end','t'):return 'ISO8601 wall clock','UTC serialized seconds; local compact filename separately','wall clock, not TRACE axis'
 if k.endswith('_ms'):return 'ms','native sample/host conversion or wall epoch as documented','TRACE only if t_ms/start/end; others metadata'
 if 'sample_rate' in k or k.endswith('_hz'):return 'Hz','native rate unless explicit 48k','rate label'
 if 'samples' in k or k.endswith('_sample'):return 'samples/frames','producer clock indicated by field, signed where i64','TRACE position only canonical public axis'
 if 'frame_count' in k or 'slots' in k or 'count' in k:return 'count','measured/expected/diagnostic as declared','coverage, not signal value'
 if k=='confidence':return 'ratio','producer alignment proof','not interpolation'
 return ('identifier/enum/metadata','producer schema fact','not separate numeric metric; OS mapping pending')

def missing(t,a):
 if 'skip_serializing_if' in a:return 'omit when None/empty'
 if 'Option<' in t:return 'null if None; old missing optional'
 if 'default' in a:return 'legacy default; not proof of measured value'
 return 'required; no fabricated value'

def nested(t):
 for k in structures:
  if re.search(r'\b'+k+r'\b',t):return k
 return None
rows=[]
def walk(name,prefix='',stack=()):
 if name in stack:return
 for field,t,line,doc,attr,path in structures[name]:
  full=prefix+field;unit,basis,view=meaning(field,t,doc);rows.append([full,t,unit,basis,view,missing(t,attr),f'{path}:{line}',doc,'source declaration; actual file pending'])
  if '[f64; 20]' in t:
   for i in range(20): rows.append([full+'['+str(i)+']','f64',unit,basis,view,missing(t,attr),f'{path}:{line}','fixed Bark bin '+str(i+1),'source declaration; actual file pending'])
  n=nested(t)
  if n:walk(n,full+('[]' if 'Vec<' in t else '')+'.',stack+(name,))
walk('PluginDataFile')
w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow(['field','type','unit','basis','screen','missing','file_line','comment','state']);w.writerows(rows)
