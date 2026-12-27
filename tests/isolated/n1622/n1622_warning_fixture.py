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

    using R=PostAppSnapshot::Reason;
    start(s,copy); finished(s,3.2f); copy.observe(s);
    check(copy.currentAmount(s).key,"normal publish baseline before replacement");
    s.phase=P::choosing;copy.observe(s);
    check(!copy.currentAmount(s).key,"choosing is not a completed amount");
    s.phase=P::listening;copy.observe(s);
    check(copy.currentAmount(s).key,"cancel keeps same valid comparison");
    s.replacementFailure=R::appListFailed;copy.observe(s);
    const bool priorListFailureAmount=copy.currentAmount(s).key!=nullptr;
    s.replacementFailure=R::noEligibleAppListed;copy.observe(s);
    const bool priorEmptyListAmount=copy.currentAmount(s).key!=nullptr;
    std::printf("while-warning app-list-failed-number=%d empty-list-number=%d\n", priorListFailureAmount,priorEmptyListAmount);
    std::fflush(stdout);
    check(!priorListFailureAmount && !priorEmptyListAmount,"ordinary warning takes precedence in accessibility too");
    s.replacementFailure=R::none;copy.observe(s);
    check(copy.currentAmount(s).key && copy.currentAmount(s).db==3.2f,"same valid comparison may return once warning is gone");
    ++s.generation;copy.observe(s);
    check(!copy.currentAmount(s).key,"new selection never inherits historic amount");
    std::printf("%d cases of real presentation state passed\n",cases);
}
'''
src=header.replace("@SWITCH@",switch)+raw+main
with tempfile.TemporaryDirectory(prefix="n1622-display-") as d:
    f=Path(d)/"main.cpp"; f.write_text(src); out=f.with_suffix("")
    subprocess.run(["/usr/bin/nice","-n","15","/usr/bin/clang++","-std=c++17","-Wall","-Wextra","-Werror","-fsanitize=address,undefined",str(f),"-o",str(out)],check=True)
    sys.exit(subprocess.run([str(out)],check=False).returncode)
