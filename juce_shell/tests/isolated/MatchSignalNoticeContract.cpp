#include "../../src/live_compare/MatchSignalNotice.h"
#include <array>
#include <iostream>
#include <limits>
#include <string_view>

int main()
{
    using namespace hypha::live_compare;
    const std::array<float,4> zero { 0.f, -0.f, 0.f, -0.f }, tiny { 1.e-18f, 0.f, -1.e-18f, 0.f };
    const std::array<float,4> present { .2f, -.2f, 0.f, 0.f }, other { 0.f, 0.f, .25f, -.25f };
    const std::array<float,4> invalid { 0.f, 0.f, std::numeric_limits<float>::quiet_NaN(), 0.f };
    struct Case { const float* pre; const float* post; unsigned len; SignalHint hint; };
    const auto a=zero.data(), b=tiny.data(), c=present.data(), d=other.data(), x=invalid.data();
    const std::array<Case,10> cases {{
        {a,a,4,SignalHint::bothSilent}, {a,c,4,SignalHint::preSilent},
        {c,a,4,SignalHint::postSilent}, {b,b,4,SignalHint::nonzero},
        {c,d,4,SignalHint::nonzero}, {c,c,4,SignalHint::nonzero},
        {a,a,0,SignalHint::unknown}, {nullptr,a,4,SignalHint::unknown},
        {a,x,4,SignalHint::unknown}, {x,a,4,SignalHint::unknown}
    }};
    for (const auto& k : cases)
        if (finiteSignalHint (k.pre,k.post,k.len) != k.hint) return 1;
    if (std::string_view (namedSignalNotice (SignalHint::nonzero)).find ("louder or longer") == std::string_view::npos) return 2;
    if (std::string_view (namedSignalNotice (SignalHint::preSilent)).find ("PRE.") == std::string_view::npos) return 3;
    if (std::string_view (namedSignalNotice (SignalHint::postSilent)).find ("POST.") == std::string_view::npos) return 4;
    if (std::string_view (namedSignalNotice (SignalHint::unknown)) != "Signal too weak. Check input levels") return 5;
    for (const auto hint : {SignalHint::bothSilent, SignalHint::preSilent, SignalHint::postSilent, SignalHint::nonzero})
    {
        const std::string_view label = namedSignalNotice (hint);
        const auto line = label.find ('\n');
        if (line == std::string_view::npos || label.find ('\n', line + 1) != std::string_view::npos) return 6;
    }
    std::cout << "14 ordinary signal cases and 4 explicit two-line messages\n";
}
