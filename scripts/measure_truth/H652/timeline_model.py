"""Independent projection of source guard invariants; not product or pixels."""
import csv,sys,itertools
# Source anchors: time_snapshot_ffi_tests:124–149, time_comparison_current_tests:184–208,
# PluginEditorAnalysis:272–284,337–351. Explicit normal waiting, no stale numerical current.
rows=[]
for case in ('seek','pause_resume','same_run_publication_gap','format_reprepare','engine_changed','pair_changed'):
 for t in (-100,0,20,99,100,200):
  if t<0: current='old_verified';history='prior'
  elif case in ('seek','pause_resume','engine_changed','pair_changed'):
   current='waiting_no_number' if t<100 else 'new_verified';history='held' if case in ('seek','pause_resume') else 'different_source_no_prior'
  elif case=='same_run_publication_gap':
   current='verified_same_run_pending_psr' if t<100 else 'current';history='same_run'
  else:
   current='same_format_curve_held' if t<100 else 'current';history='same_format_only'
  rows.append((case,t,current,history,'modeled invariant; real frame timing not measured'))
with open(sys.argv[1],'w') as f:
 w=csv.writer(f,delimiter='\t');w.writerow(('case','relative_ms','current','history','qualification'));w.writerows(rows)
assert not any(t>=0 and c!='format_reprepare' and v=='old_verified' for c,t,v,_,_ in rows)
print(len(rows),'timeline model rows no old numeric after source discontinuity')
