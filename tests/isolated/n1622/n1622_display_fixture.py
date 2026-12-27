"""Compile the real editorial completion/amount presentation on anonymous UI state."""
from pathlib import Path
import subprocess, sys, tempfile
root=Path(sys.argv[1] if len(sys.argv)>1 else ".").resolve()/"juce_shell/src"
raw=(root/"app_compare/AppMatchStatusCopy.h").read_text()
st=(root/"app_compare/AppMatchPresentation.h").read_text()
switch=st[st.index("enum class MatchDisplay "):st.index("// UI only:")]
raw=raw.replace('#pragma once','').replace('#include "AppMatchPresentation.h"',"")
header=r'''
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string_view>
namespace hypha::app_compare {
constexpr unsigned matchWindowTicks=100;
enum class DawPlaybackView {unknown,stopped,playing};
struct PostAppSnapshot{
 enum class Phase { idle, opening, ready, choosing, matching, listening, hidden, recovering, unavailable };
 enum class DirectVolume { none, active };
 enum class Reason { none, appListFailed, noEligibleAppListed };
 Reason replacementFailure=Reason::none;
 Phase phase=Phase::idle; DirectVolume directVolume=DirectVolume::none;
 std::uint64_t generation=0;std::int64_t selectedPid=0;
 unsigned matchPercent=0,originalWindowTicksPerSource=0;
 bool twoMix=true,hostLive=true,initialAppGainKnown=false,returnPending=false,matchPaused=false,
      dawSignal=true,appSignal=true,appOutputUnconfirmed=false,appFrameReceived=true,hearingApp=true,
      monitorLimited=false;
 float initialAppGainDb=0.f,matchShortfallDb=0.f,peakShortfallDb=0.f;
};
inline bool showsAppReturnPending(const PostAppSnapshot& s){return s.returnPending;}
inline bool presentsAudibleApp(const PostAppSnapshot& s){return s.hearingApp;}
@SWITCH@
}
'''
main=r'''
using namespace hypha::app_compare;
using P=PostAppSnapshot::Phase;
static int cases=0;
static void check(bool v,const char* m){if(!v)throw std::runtime_error(m);++cases;}
static void finished(PostAppSnapshot& s,float amount){
    s.phase=P::listening;s.matchPercent=100;s.initialAppGainDb=amount;s.initialAppGainKnown=true;
    s.originalWindowTicksPerSource=100;
}
static void start(PostAppSnapshot& s,AppMatchStatusCopy& copy){
    s.phase=P::ready;s.matchPercent=0;s.originalWindowTicksPerSource=0;copy.observe(s);
    s.phase=P::matching;s.matchPercent=58;copy.observe(s);
}
int main(){
    PostAppSnapshot s;s.generation=80;s.selectedPid=22;
    AppMatchStatusCopy copy;
    finished(s,23.f);copy.observe(s);
    check(!copy.currentAmount(s).key,"editor attaches after the original result: no new numeric witness");
    copy={};start(s,copy);
    check(!copy.currentAmount(s).key,"58 percent is not a completed quantity");
    finished(s,3.2f);copy.observe(s);
    auto amount=copy.currentAmount(s);
    check(amount.key && std::string_view(amount.key)=="Level matched: %1 dB" && amount.db==3.2f && amount.signedGain,"fresh first-match amount");
    s.matchShortfallDb=1.4f;
    amount=copy.currentAmount(s);
    check(amount.key && std::string_view(amount.key)=="Still %1 dB short" && amount.db==1.4f && !amount.signedGain,"current shortfall, not full match");
    s.matchShortfallDb=.5f;check(copy.currentAmount(s).signedGain,"retain previous threshold for material deficit");s.matchShortfallDb=0.f;
    s.peakShortfallDb=1.4f;check(!copy.currentAmount(s).key,"live peak warning takes precedence");s.peakShortfallDb=.0f;
    s.monitorLimited=true;check(!copy.currentAmount(s).key,"never report base adjustment as attenuated output");s.monitorLimited=false;
    s.hearingApp=false;check(!copy.currentAmount(s).key,"DAW-selected historical result is not current adjusted output");s.hearingApp=true;
    s.appSignal=false;check(!copy.currentAmount(s).key,"missing APP is not amount observed this render");s.appSignal=true;
    s.originalWindowTicksPerSource=99;check(!copy.currentAmount(s).key,"shorter or missing window not current");s.originalWindowTicksPerSource=100;
    s.initialAppGainDb=std::numeric_limits<float>::quiet_NaN();check(!copy.currentAmount(s).key,"nonfinite gain does not become 0");s.initialAppGainDb=3.2f;
    s.matchShortfallDb=std::numeric_limits<float>::infinity();check(!copy.currentAmount(s).key,"nonfinite shortfall not fabricated");s.matchShortfallDb=0;
    copy.rematchRequested(s,80,22);
    check(!copy.currentAmount(s).key,"even one retained 100 percent value after accepted rematch is hidden");
    copy.observe(s);check(!copy.currentAmount(s).key,"repeated old snapshot after rematch request still not fresh");
    s.phase=P::matching;s.matchPercent=70;copy.observe(s);
    check(!copy.currentAmount(s).key,"in-flight rematch no old gain");
    finished(s,-2.5f);copy.observe(s);amount=copy.currentAmount(s);
    check(amount.key && std::string_view(amount.key)=="Levels rematched: %1 dB" && amount.db==-2.5f,"completed rematch, signed value");
    s.phase=P::choosing;copy.observe(s);check(!copy.currentAmount(s).key,"picker intermediate has no live number");
    s.phase=P::listening;copy.observe(s);check(copy.currentAmount(s).key,"cancel of picker retains same actual comparison");
    ++s.generation;copy.observe(s);
    check(!copy.currentAmount(s).key,"same named/pid app new selection must not inherit old numeric value");
    start(s,copy);finished(s,0.f);copy.observe(s);
    check(copy.currentAmount(s).key && copy.currentAmount(s).db==0.f,"actual zero amount distinct from missing");
    s.returnPending=true;copy.observe(s);check(!copy.currentAmount(s).key,"return pending hides amount");
    s.returnPending=false;copy.observe(s);check(!copy.currentAmount(s).key,"old state after end cannot reappear as newly measured");
    std::printf("%d cases of real presentation state passed\n",cases);
}
'''
src=header.replace("@SWITCH@",switch)+raw+main
with tempfile.TemporaryDirectory(prefix="n1622-display-") as d:
    f=Path(d)/"main.cpp"; f.write_text(src); out=f.with_suffix("")
    subprocess.run(["clang++","-std=c++17","-Wall","-Wextra","-Werror","-fsanitize=address,undefined",str(f),"-o",str(out)],check=True)
    sys.exit(subprocess.run([str(out)],check=False).returncode)
