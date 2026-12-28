from pathlib import Path
import sys,itertools
p=Path(sys.argv[1])/'juce_shell/src/live_compare/ReaperAutomaticPairTrack.h';s=p.read_text()
new='absentFromCompleteProject' in s
def project(own,other,still,complete):
 if not still:return 'moving'
 if not complete:return 'unknown'
 if own==1 and other==0:return 'same'
 if own==0 and other==1:return 'different'
 if own==other==0 and new:return 'absent'
 return 'unknown'
def defer(x):return x in ('different','moving','absent')
assert defer(project(0,0,True,True)), 'complete current project scan omitted candidate, old automatic eligibility remains'
assert not defer(project(0,0,True,False))
assert not defer(project(1,0,True,True))
assert defer(project(0,1,True,True))
print('complete absent, incomplete, same and other 4 model cases PASS; host format and actual source not run')
