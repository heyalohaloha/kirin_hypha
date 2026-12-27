#!/usr/bin/env python3
from pathlib import Path
import re,subprocess,sys,tempfile
root,modules,obj=(Path(p).resolve() for p in sys.argv[1:])
src=root/'juce_shell/src'
def source(f): return (src/f).read_text()
def extract(f,name):
    text=source(f)
    match=re.search(r'(?:inline )?juce::String '+name+r' \([^}]+?\n\s*}',text)
    if not match: raise RuntimeError('missing fixed label: '+name)
    return match.group()
axis=extract('HyphaSpectrumAxisPainter.h','axisFrequencyText')
ref='\n'.join(extract(file,name) for file,name in (
 ('HyphaReferenceGainText.h','gainText'),('HyphaReferenceCueText.cpp','followOffsetText'),('HyphaReferenceNotices.h','lowerAOfferAction')))
slope=re.search(r'const auto slope = ([^;]+);',source('HyphaSpectrumChromePainter.cpp')).group(1)
mid=re.search(r'labels \{ "0", (.+?\(-range / 2, 0\)),',source('HyphaSpectrumMagnitudeChrome.h')).group(1)
code='namespace hypha::spectrum_axes {\n'+axis+'\n}\nnamespace hypha::reference_ui {\n'+ref+'\n}\n'
code+='juce::String slopeLabel(double value){ return '+slope.replace('state.settings.tiltDb()','value')+'; }\n'
code+='juce::String magnitudeLabel(float range){ return '+mid+'; }\n'
with tempfile.TemporaryDirectory(prefix='h751-spec-ref-') as d:
    wd=Path(d); exe=wd/'probe'; (wd/'labels.h').write_text(code)
    fw=[a for f in ('Foundation','IOKit','Security','CoreServices','AppKit','ApplicationServices','Carbon') for a in ('-framework',f)]
    subprocess.run(['clang++','-std=c++17','-DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1','-DJUCE_USE_CURL=0','-I',str(wd),
                    '-I',str(src),'-I',str(modules),str(Path(__file__).with_name('probe.mm')),str(obj),*fw,'-o',str(exe)],check=True)
    sys.exit(subprocess.run([str(exe)]).returncode)
