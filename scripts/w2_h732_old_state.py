"""Read only explicit old QA RPPs; print derived scalar prefs and key presence, never identity/name/path values."""
import re,base64,hashlib,csv,sys,plistlib
from pathlib import Path
import xml.etree.ElementTree as ET
safe={'loudness_view','display_state_version','observatory_domain','observatory_target','observatory_time_range','observatory_size','observatory_width','observatory_height','meter_context','scale_mode','hybrid_vu_on_record','vu_face_metric','vu_lu_choice','live_auto_align','live_match_all_played','live_listen_pre','pair_explicitly_disconnected','freq_curve_average','freq_range','freq_tilt','freq_smooth','freq_light','freq_peak','level_rate','freq_fall','freq_fill'}
def extract(p):
 data=p.read_text(errors='replace')
 for m in re.finditer(r'(?m)^\s*<(?:VST|AU)[^\n]*Kirin[^\n]*\n',data):
  raw=b''
  for line in data[m.end():].splitlines():
   text=line.strip()
   if not re.fullmatch(r'[A-Za-z0-9+/=]+',text):break
   try: raw+=base64.b64decode(text,validate=True)
   except ValueError:break
  if raw.find(b'<KirinHyphaState')<0 and b'<?xml' in raw and b'</plist>' in raw:
   plist=plistlib.loads(raw[raw.find(b'<?xml'):raw.find(b'</plist>')+8]);raw=plist.get('jucePluginState',b'')
  start=raw.find(b'<KirinHyphaState')
  if start<0:continue
  q=raw.find(b'</KirinHyphaState>',start)
  end=q+len(b'</KirinHyphaState>') if q>=0 else raw.find(b'/>',start)+2
  text=raw[start:end];root=ET.fromstring(text)
  role='PRE' if re.search(r'\bPRE\b',m.group(),re.I) else 'POST' if re.search(r'\bPOST\b',m.group(),re.I) else 'UNKNOWN'
  yield role,hashlib.sha256(text).hexdigest(),root
def main():
 out=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n')
 out.writerow(['fixture','role','xml_sha256','field','safe_value_or_presence'])
 for f in sys.argv[1:]:
  p=Path(f)
  for role,sha,root in extract(p):
   for k,v in sorted(root.attrib.items()):out.writerow([p.name,role,sha,k,v if k in safe else ('PRESENT_REDACTED' if v else 'EMPTY')])
   for child in root:
    out.writerow([p.name,role,sha,child.tag,'CHILD_KEYS:'+','.join(sorted(child.attrib))])
if __name__=='__main__':main()
