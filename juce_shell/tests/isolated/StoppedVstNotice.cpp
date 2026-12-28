#include "../../src/signal/ProductAuClockReason.h"
#include <cassert>
#include <string_view>
int main()
{
    using State = hypha::signal_product::PassiveObservation::ReadState;
    using namespace hypha::signal_product::reason;
    for (const auto state : { State::gathering, State::fresh, State::changing, State::noRecentCallback,
         State::playing, State::transport, State::projectPosition, State::renderClock, State::format,
         State::recordingOrBypass, State::output, State::offlineRender, State::formatTransition, State::variableVstQuantum })
        assert (vst3StoppedTransportNotice (state) == (state == State::noRecentCallback || state == State::transport));
    assert (std::string_view (blockedAuClock (State::noRecentCallback)) == "BLOCKED AU NO CALLBACK");
    assert (std::string_view (blockedAuClock (State::transport)) == "BLOCKED AU TRANSPORT");
}
