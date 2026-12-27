"""Structural checks: not C++ execution, render or DSP."""
import pathlib,sys
r=pathlib.Path(sys.argv[1])
def read(s):return (r/s).read_text()
h=read('juce_shell/src/measure/AutoRunComparison.h')
ui=read('juce_shell/src/measure/AutoComparisonEditor.h')
jp=read('juce_shell/src/HyphaJapaneseMeasureStops.cpp')
checks=[
 ('exact no level difference function','inline bool noLevelDifference' in h),
 ('state ready','result.state != Result::State::ready) return false;' in h),
 ('nonempty only','return any;' in h),
 ('only dB rows','row.key.unit == Unit::dB' in h),
 ('requires valid producer','!valid (row.key)' in h),
 ('static requires measured PRE','row.key.recipe == 12 && !row.key.measuredPreDbfs' in h),
 ('no fabricated zero','row.delta != row.b - row.a || row.delta != 0.' in h),
 ('ordinary call site','if (noLevelDifference (summary))' in ui),
 ('finite tiny delta retained','shown == 0. && r.delta != 0.' in ui and '+<0.01' in ui and '-<0.01' in ui),
 ('localized exact scope','No level difference in comparable points' in ui and '比較できた点にレベル差なし' in jp),
 ('unavailable count preserved','card.unavailable' in ui and 'Points not comparable' in ui),
 ('graph preserved','makeFrequencyPlot (summary' in ui),
]
for n,pass_ in checks: print(('PASS' if pass_ else 'FAIL')+'\t'+n)
sys.exit(0 if all(x[1] for x in checks) else 1)
