#!/usr/bin/env python3
"""Review only locally retained license text. Read no remote, no build, no registry changes."""
import sys,csv,pathlib,re
p,b=map(pathlib.Path,sys.argv[1:3])
rows=[x for x in csv.DictReader((p/'static-closure.tsv').open(),delimiter='\t') if x['static_scope'].startswith('possible')]
reg=list((pathlib.Path.home()/'.cargo/registry/src').glob('*'))
markers=re.compile(r'permission is hereby granted|apache license|redistribution and use|gnu general public license|permission to use|the software is provided|permission is granted to anyone|to deal in the software|creative commons|zlib license|copyright and permission',re.I)
ok=[];unknown=[]
for x in rows:
 n,v=x['name'],x['version'];choices=[]
 for e in x['notice_names'].split(','):
  if e.startswith('retained:'):choices.append(p/'overlay/THIRD_PARTY_LICENSES/cargo'/f'{n}-{v}'/e.removeprefix('retained:'))
  elif e.startswith('project LICENSE'):choices.append(b/'LICENSE')
  elif not x['source'] and n=='ebur128':choices.append(b/'vendor/ebur128'/e)
  elif 'registry+' in x['source']: choices.extend(z/f'{n}-{v}'/e for z in reg)
 texts=[]
 for f in choices:
  if not f.is_file() or f.stat().st_size>2_000_000:continue
  s=f.read_text(errors='replace')
  if markers.search(s) and len(s)>400:texts.append((f.name,len(s)))
 if texts:ok.append((n,v,texts))
 else:unknown.append((n,v,x['notice_names']))
print('total',len(rows),'body marker + >400 chars',len(ok),'no body marker',len(unknown),unknown)
# r-efi marker is actual MIT full body, not just AUTHORS metadata.
for v in ('5.3.0','6.0.0'):
 f=p/'overlay/THIRD_PARTY_LICENSES/cargo'/f'r-efi-{v}'/'AUTHORS'
 s=f.read_text()
 assert all(k in s for k in ['Permission is hereby granted','THE SOFTWARE IS PROVIDED','COPYRIGHT:', 'http://www.apache.org/licenses/LICENSE-2.0','http://www.gnu.org/licenses/'])
 print('r-efi',v,'retained MIT permission/warranty/copyright; alternative notice links only')
