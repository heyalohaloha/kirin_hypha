from pathlib import Path
import re,subprocess,sys,tempfile
root,modules,obj=map(lambda x:Path(x).resolve(),sys.argv[1:])
src=root/'juce_shell/src'
lookup=[
 ('HyphaCaptureHistoryPainter.cpp','relativeTimeText'),
 ('HyphaCaptureHistoryPainter.cpp','measuredText'),
 ('HyphaTimeHistoryLayout.cpp','psrDefinition'),
 ('HyphaGuideInformationFacts.h','bandText'),
 ('HyphaLuNeedle.h','signedLu'),
 ('HyphaReferenceSongList.cpp','number')]
def exact(f,name):
 text=(src/f).read_text()
 m=re.search(r'(?:(?:inline|static) )?juce::String '+name+r' \([^{}]+\)\s*\{(?:[^{}]|\{[^{}]*\})+?\n\}',text)
 if not m:raise ValueError((f,name))
 return m.group()
code='''#include <juce_core/juce_core.h>
#include "HyphaDisplayNumber.h"
#include "HyphaDisplayDecimal.h"
#include <clocale>
#include <locale>
#include <iostream>
using namespace hypha;
namespace pre_display { struct GuidePresentationFact { double lowHz,highHz; }; }
static juce::String emDash() { return juce::String::fromUTF8(u8"—"); }
'''+ '\n'.join(exact(*x) for x in lookup)
code+='''
int main() {
 const auto capture=[] { return std::vector<juce::String>{
  relativeTimeText(0.),relativeTimeText(1.25),measuredText(1.25,true),measuredText(-0.0001),
  measuredText(-1.25,true),psrDefinition(true,2.5,-12.75),
  psrDefinition(false,-13.25,-24.75),bandText({1000.5,12000.25}),
  bandText({20.,20000.}),signedLu(1.25),signedLu(-1.25),signedLu(0.),
  number(2.25),number(-0.),number(std::numeric_limits<double>::quiet_NaN())
 }; };
 std::locale::global(std::locale::classic()); const auto baseline=capture();
 unsigned lost=0;
 for (auto l:{"C","de_DE.UTF-8","tr_TR.UTF-8","fr_FR.UTF-8","de_DE.UTF-8","C"}) {
  if (! std::setlocale(LC_ALL,l)) return 2;
  std::locale::global(std::locale(l));
  const auto actual=capture(); unsigned equal=0;
  for (const auto& item : actual) { auto i=&item-actual.data(); equal+=item==baseline[i]; }
  std::cout << l << "\\t" << equal << "/" << baseline.size() << "\\n";
  lost+=baseline.size()-equal;
 }
 for (const auto& label : baseline) std::cout << "C_LABEL\\t" << label.toRawUTF8() << "\\n";
 return lost>0;
}
'''
with tempfile.TemporaryDirectory(prefix='h751-rest117-') as tmp:
 p=Path(tmp)/'probe.mm';p.write_text(code);exe=p.with_suffix('')
 fw=[a for k in ['Foundation','IOKit','Security','CoreServices','AppKit','ApplicationServices','Carbon'] for a in ['-framework',k]]
 subprocess.run(['nice','-n','15','clang++','-std=c++17','-DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1','-DJUCE_USE_CURL=0', '-I',str(modules),'-I',str(src),str(p),str(obj),*fw,'-o',str(exe)],check=True)
 sys.exit(subprocess.run([str(exe)]).returncode)
