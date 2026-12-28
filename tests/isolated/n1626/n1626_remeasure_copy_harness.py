from pathlib import Path
import re,subprocess,sys,tempfile
root=Path(sys.argv[1] if len(sys.argv)>1 else '.')
lay=(root/'juce_shell/src/measure/MeasureLayout.h').read_text()
ctl=(root/'juce_shell/src/measure/MeasurePlanControlsLayout.h').read_text()
ja=(root/'juce_shell/src/HyphaJapaneseMeasureStops.cpp').read_text()
english='Remeasure is not available yet.'
japanese='現在は再測定できません。'
piece=re.search(r'static bool ordinaryRemeasurePendingCopy \(.*?\n    \}',lay,re.S)
if not piece:
    print('RED: regular Cubase still blocked and processing-received-but-setup-pending have only reason text; no explicit unavailable notice')
    sys.exit(1)
assert 'MeasureLayout::ordinaryRemeasurePendingCopy (copyCode, visibleRemeasure, ready, measureBusy())' in ctl
assert 'i18n::tr ("Remeasure is not available yet.")' in ctl
assert '{ "'+english+'", u8"'+japanese+'" }' in ja
assert 'unavailable::set (repeatPlan, ready && actionablePlan, planBlock);' in ctl
assert 'measurement.disabledReason = reason;' in ctl and 'repeatPlan.setDescription (planHelp);' in ctl and 'repeatPlan.setTooltip (planHelp);' in ctl
assert re.search(r'const bool eligible = nextBlock.isEmpty\(\).*?const bool ready = eligible && offerMature \(autoPresented\(\)\);',ctl,re.S)
block = lay[lay.index('static juce::String blockText'):].split('static ',1)[-1]
assert 'No stopped audio from Cubase.' in block and 'Stopped blocks received.' in block and 'Cubase sends stopped audio.' in block
src=r'''
#include <cstdio>
#include <string_view>
#include <cstdlib>
namespace juce { using String=std::string_view; }
@BODY@
int main(){
using T=juce::String;
struct C { T reason; bool plan, ready, busy; bool want; const char* label;};
const C cases[]={
 {"BLOCKED CUBASE NO RECENT PROCESSING",true,false,false,true,"missing stopped observation; keep existing cause; no new measurement"},
 {"BLOCKED CUBASE GEOMETRY ONLY",true,false,false,true,"processing received as existing copy says, device prep still unfinished"},
 {"BLOCKED CUBASE NATIVE CLOCK UNVERIFIED",true,false,false,true,"processing received but PRE/POST timing still unfinished"},
 {"BLOCKED CUBASE STOPPED TIMING",true,false,false,false,"unverified timing alone must not assert processing"},
 {"BLOCKED ADMISSION",true,false,false,false,"general preparation alone has no recovery proof"},
 {"BLOCKED CUBASE NO RECENT PROCESSING",false,false,false,false,"no ordinary remeasure control, AUTO or passive/no plan"},
 {"BLOCKED CUBASE GEOMETRY ONLY",true,true,false,false,"normal ready state does not carry unavailable copy"},
 {"BLOCKED CUBASE NO RECENT PROCESSING",true,false,true,false,"active measurement overlay keeps its own state"},
 {"BLOCKED REAPER NO RECENT PROCESSING",true,false,false,false,"other host remains its own normal copy"},
 {"",true,false,false,false,"cleared/unknown status not a proof of recovery"}
};
for (const auto &c : cases) {
 const bool got=ordinaryRemeasurePendingCopy(c.reason,c.plan,c.ready,c.busy);
 std::printf("%s\t%s\n",c.label,(got==c.want)?"PASS":"FAIL");
 if (got!=c.want) return 1;
}
}
'''
with tempfile.TemporaryDirectory(prefix='hn-n1626-copy-exact.') as d:
 p=Path(d,'fixture.cpp');p.write_text(src.replace('@BODY@',piece[0]));out=p.with_suffix('')
 subprocess.run(['/usr/bin/nice','-n','15','/usr/bin/clang++','-std=c++17','-fsanitize=address,undefined',str(p),'-o',str(out)],check=True)
 subprocess.run(['/usr/bin/nice','-n','15',str(out)],check=True)
