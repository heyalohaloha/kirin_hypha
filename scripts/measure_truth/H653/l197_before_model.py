from pathlib import Path
import sys
s=(Path(sys.argv[1])/'juce_shell/src/HyphaReferenceCueSummary.cpp').read_text()
if 'auto labels = area.reduced (12, 0)' in s and 'auto track = area.reduced (8, 5)' in s:
 # Old rectangle expressions at 24px: labels cover y=[0,24], track covers [5,19].
 assert min(24,19)<=max(0,5), '14px vertical overlap in old source geometry'
else:
 assert 'auto labelArea = area.removeFromTop (rows.labelHeight)' in s and 'auto labels = labelArea.reduced (12, 0)' in s
 print('separate rows source rule')
