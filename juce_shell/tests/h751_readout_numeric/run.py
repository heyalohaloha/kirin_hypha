#!/usr/bin/env python3
from pathlib import Path
import re, subprocess, sys, tempfile
root, modules, obj=(Path(a).resolve() for a in sys.argv[1:])
src=root/'juce_shell/src'
def file(rel): return (src/rel).read_text()
view=file('signal/ProductAutoRows.h')
matcher=r'entry\.reading = ((?:\(spread|p\.qualifier == 3|\(varying \|\| noSingleDelay)[^;]+);'
expr=re.findall(matcher, view)
if len(expr)!=3: raise RuntimeError('expected three tested row branches')
floor=file('signal/ProductFloorText.h')
floor=floor[floor.index('inline juce::String floorText'):floor.rindex('}')]
evidence=re.search(r'inline bool hasMeasuredMatchDetail \([^}]+\}',file('HyphaNamedComparisonEvidence.h')).group()
cases='\n'.join(f'inline juce::String label_{i}(const Values& p,bool spread,bool varying,bool noSingleDelay,const char* unit) {{return {a};}}'
               for i,a in enumerate(expr))
bound=file('signal/ProductLimitReading.h').replace('#pragma once','')
code=bound+'using namespace hypha::signal_product;\nnamespace hypha::live_compare_ui {\n'+evidence+'\n}\n'+floor+file('signal/ProductAutoMetricLabels.h')+file('HyphaLiveCompareValueText.h')+cases
with tempfile.TemporaryDirectory(prefix='h751-readout-') as d:
    wd=Path(d); exe=wd/'probe'; (wd/'readout-exact-functions.h').write_text(code)
    fw=[a for f in ('Foundation','IOKit','Security','CoreServices','AppKit','ApplicationServices','Carbon') for a in ('-framework',f)]
    subprocess.run(['clang++','-std=c++17','-DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1','-DJUCE_USE_CURL=0','-I',str(wd),
                    '-I',str(src),'-I',str(modules),str(Path(__file__).with_name('probe.mm')),str(obj),*fw,'-o',str(exe)],check=True)
    sys.exit(subprocess.run([str(exe)]).returncode)
