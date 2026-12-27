"""Sequential standalone extraction of actual gain functions; no JUCE or native device."""
import pathlib,sys,tempfile,subprocess
root=pathlib.Path(sys.argv[1]); legacy=len(sys.argv)>2 and sys.argv[2]=='old'
source=(root/'juce_shell/src/reference_audition/ReferenceTrackingGain.cpp').read_text()
start=source.index('double referenceGainHeadroomDb');end=source.index('PairedWindowLoudness pairedWindowLoudness')
body=source[start:end]
includes='#include <algorithm>\n#include <cmath>\n#include <iostream>\n#include <limits>\n'
if not legacy: includes+='#include "'+str(root/'juce_shell/src/reference_audition/ReferencePeakCeiling.h')+'"\nusing namespace hypha::reference_audition;\n'
pre='''enum class TrackingAction {keep,move}; struct TrackingStep {TrackingAction action=TrackingAction::keep;double gainDb=0,shortfallDb=0,rangeShortfallDb=0;}; constexpr double trackingRangeDb=6,trackingToleranceDb=.5;\n'''
call=', true' if not legacy else ''
checks='''int main(){int failed=0;auto row=[&](const char* name,double want,double got){bool pass=std::abs(want-got)<1e-9;std::cout<<name<<'\\t'<<want<<'\\t'<<got<<'\\t'<<(pass?"PASS":"FAIL")<<'\\n';if(!pass)++failed;};
row("positive A converted margin",5.4,referenceGainHeadroomDb(-6,.5CALL));
row("loud original no boost",0,referenceGainHeadroomDb(-.3,.5CALL));
row("shortfall",.6,referencePeakShortfallDb(6,-6,.5,0CALL));
row("tracking ceiling",5.4,trackingStep(8,2,-6,.5,2,0CALL).gainDb);
row("held attenuation ceiling",5.0,referenceGainHeadroomDb(-6,-2CALL));
return failed?1:0;}'''.replace('CALL',call)
with tempfile.TemporaryDirectory() as d:
 p=pathlib.Path(d);(p/'test.cpp').write_text(includes+pre+body+checks)
 subprocess.run(['clang++','-std=c++17','-O1','-fsanitize=address,undefined',str(p/'test.cpp'),'-o',str(p/'test')],check=True)
 sys.exit(subprocess.run([str(p/'test')]).returncode)
