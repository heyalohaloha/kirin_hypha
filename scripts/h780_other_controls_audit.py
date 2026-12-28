"""Static inventory only, no execution of UI or native builds."""
import pathlib,re,csv,sys
root=pathlib.Path(__file__).resolve().parent.parent
r=root/'juce_shell/src'; out=pathlib.Path(sys.argv[1])
covered={('HyphaObservatoryMeasure.h','signalStart'),('measure/MeasurePlanControlsLayout.h','runAuto'),('measure/MeasurePlanControlsLayout.h','repeatPlan'),('measure/MeasurePlanControlsLayout.h','button')}
suspects={'HyphaObservatoryLiveCompare.cpp':'Live compare controls: action help retained while finishing/entry refused; separate owner review.',
'HyphaBlindScreen.cpp':'Blind source/answer controls: title and tooltip action wording after unavailable reason; separate owner review.',
'HyphaObservatoryHistoryInteraction.cpp':'History controls: unavailable reason vs ordinary tooltip in separate initialization; separate owner review.',
'HyphaObservatoryView.h':'Reference access description after role gate; separate owner review.',
'HyphaObservatoryView.cpp':'Target/Delta action description can differ from reason; separate owner review.',
'HyphaReferenceAppEntry.h':'APP DAW/app/MENU condition and ordinary help; separate owner review.',
'HyphaObservatoryViewFooter.cpp':'Note and Blind have conditional reason; entry controls need separate hover audit.',
'HyphaReferenceGuide.cpp':'B tooltip depends on separate/current state; review if condition differs.',
'HyphaReferenceComponent.cpp':'Blind/cue disabled reason retained; tooltip/AX lifecycle requires separate review.'}
hits=[]
for p in sorted(r.rglob('*')):
 if p.suffix not in ('.h','.cpp','.mm'):continue
 s=p.read_text(errors='replace'); lines=s.splitlines();rel=str(p.relative_to(r))
 for m in re.finditer(r'(?:\bhypha::)?unavailable::set\s*\(\s*([^,\n]+)\s*,',s):
  n=s.count('\n',0,m.start());v=m[1].strip()
  note='H780 covered by candidate' if (rel,v) in covered else suspects.get(rel,'Unavailable reason is recorded; separate runtime hover/AX not established.')
  if rel=='HyphaObservatoryMeasure.h' and v=='button':note='H780 initial start help corrected; stop unchanged.'
  if rel=='HyphaObservatoryViewFooter.cpp' and v=='noteButton':note='Conditional reason explicitly copied to title/tooltip; no mismatch established.'
  if rel=='HyphaReferenceCheckPage.cpp' and v=='matchButton':note='Disabled reason explicitly selected by !matching; no mismatch established.'
  if rel=='PluginEditorReference.cpp':note='Covered view made inaccessible explicitly; no reachable disabled start shown.'
  hits.append([rel,n+1,v,'unavailable::set',note,' '.join(x.strip() for x in lines[max(0,n-2):n+4]).strip()])
 for m in re.finditer(r'\b([A-Za-z_]\w*)\s*(?:\.|->)setEnabled\s*\(',s):
  v=m[1]
  if re.search(r'\b'+v+r'\s*(?:\.|->)set(?:Tooltip|Description)\s*\(',s):
   n=s.count('\n',0,m.start());hits.append([rel,n+1,v,'direct setEnabled + local tooltip/description',suspects.get(rel,'Separate runtime hover audit.'),' '.join(x.strip() for x in lines[max(0,n-2):n+4]).strip()])
with out.open('w',newline='') as f:
 wr=csv.writer(f,delimiter='\t',lineterminator='\n');wr.writerow(['source','line','control','pattern','assessment','context']);wr.writerows(hits)
print('candidate source inventory',len(hits),'rows across',len(set(x[0] for x in hits)),'files; direct and unavailable paths, no actual UI assertions')
