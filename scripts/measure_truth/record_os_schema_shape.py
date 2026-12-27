from pathlib import Path
import subprocess,json,csv,sys,collections
r=Path.home()/'Dev/_worktrees/OS/v180-QAINT-1220';c='95bc76e1b2fa717bb1121721093aec051e2d17ff';w=csv.writer(sys.stdout,delimiter='\t',lineterminator='\n');w.writerow(['scope','field','type','detail'])
def show(p):return subprocess.check_output(['git','-C',str(r),'show',c+':'+p])
# Only schema property names and fixture field types/shape; never copy user values.
schema=json.loads(show('schemas/work.schema.json'))
def properties(node,path=''):
 for name,prop in node.get('properties',{}).items():
  k=path+name;w.writerow(['work.schema',k,prop.get('type','ref'), 'required' if name in node.get('required',[]) else 'optional']);properties(prop,k+'.');items=prop.get('items');
  if isinstance(items,dict):properties(items,k+'[].')
properties(schema)
paths=subprocess.check_output(['git','-C',str(r),'ls-tree','-r','--name-only',c,'--','src/port/plugin_data/__fixtures__/hypha_real_watch_1160','src/port/plugin_data/__fixtures__/hypha_watch_link_v1'],text=True).splitlines()
for p in paths:
 if not p.endswith('.json'):continue
 raw=show(p)
 try:doc=json.loads(raw)
 except json.JSONDecodeError:
  w.writerow(['fixture shape',p,'invalid JSON','fixture only']);continue
 if not isinstance(doc,dict):continue
 for k,v in doc.items():
  detail='array elements='+str(len(v)) if isinstance(v,list) else 'object fields='+str(len(v)) if isinstance(v,dict) else 'value intentionally omitted'
  w.writerow(['fixture shape/'+p,k,type(v).__name__,detail])
