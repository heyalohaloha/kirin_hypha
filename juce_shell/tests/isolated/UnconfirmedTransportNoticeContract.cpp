#include "../../src/HyphaUnconfirmedTransportNotice.h"
#include <cstdlib>
#include <iostream>
#include <initializer_list>
#include <string_view>
using namespace hypha::live_compare_ui;
struct Publication
{
    enum class HostTransportReport { absent, stopped, playing };
    HostTransportReport first, last;
    bool recent, renderA, renderB;
    mutable int query {}, outputQuery {};
    bool heartbeatLive() const { return recent; }
    HostTransportReport hostTransportReport() const { return query++ == 0 ? first : last; }
    bool isNonRealtime() const { return outputQuery++ == 0 ? renderA : renderB; }
};
static void check (bool pass, const char* label) { if (! pass) { std::cerr << label << '\n'; std::exit (1); } }
int main()
{
    using R = Publication::HostTransportReport;
    check (observeComparisonTransport (Publication{R::playing,R::playing,true,false,false}) == DisplayTransport::playing, "report playback");
    check (observeComparisonTransport (Publication{R::stopped,R::stopped,true,false,false}) == DisplayTransport::stopped, "report stop");
    check (observeComparisonTransport (Publication{R::absent,R::absent,true,false,false}) == DisplayTransport::unknown, "no report");
    check (observeComparisonTransport (Publication{R::playing,R::playing,false,false,false}) == DisplayTransport::unknown, "stale playback");
    check (observeComparisonTransport (Publication{R::stopped,R::stopped,false,false,false}) == DisplayTransport::unknown, "stale stop");
    check (observeComparisonTransport (Publication{R::stopped,R::playing,true,false,false}) == DisplayTransport::unknown, "transition");
    check (observeComparisonTransport (Publication{R::playing,R::playing,true,true,true}) == DisplayTransport::offline, "offline play hint");
    check (observeComparisonTransport (Publication{R::playing,R::playing,true,false,true}) == DisplayTransport::unknown, "offline transition");
    for (auto state : {DisplayTransport::unknown,DisplayTransport::playing,DisplayTransport::stopped,DisplayTransport::offline})
    {
        check (! comparisonTransportCopy (false,state).title, "preserve another cause");
        const auto copy = comparisonTransportCopy (true,state);
        check (copy.title && copy.next && ((std::string_view (copy.next).find ("Start DAW playback") != std::string_view::npos)
            == (state == DisplayTransport::stopped)), "only confirmed stop gives start instruction");
    }
    std::cout << "N1647 actual transport-reader policy and ordinary comparison-copy contract\n";
}
