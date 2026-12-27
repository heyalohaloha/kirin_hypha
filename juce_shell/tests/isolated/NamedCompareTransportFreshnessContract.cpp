#include "../../src/HyphaUnconfirmedTransportNotice.h"
#include <string_view>

namespace {
using namespace hypha::live_compare_ui;
enum class Host { unknown, playing, stopped };
using D = DisplayTransport;
constexpr D sample (bool fresh1, bool fresh2, Host before, Host after,
                    bool offline1 = false, bool offline2 = false)
{ return transportFromObserved (offline1, offline2, fresh1, fresh2, before, after); }
static_assert (sample (true,true,Host::playing,Host::playing) == D::playing);
static_assert (sample (true,true,Host::playing,Host::stopped) == D::unknown);
static_assert (sample (true,true,Host::stopped,Host::stopped) == D::stopped);
static_assert (sample (false,true,Host::stopped,Host::stopped) == D::unknown);
static_assert (sample (true,false,Host::stopped,Host::stopped) == D::unknown);
static_assert (sample (true,true,Host::stopped,Host::playing) == D::unknown);
static_assert (sample (true,true,Host::playing,Host::playing) == D::playing);
static_assert (sample (true,false,Host::playing,Host::playing) == D::unknown);
static_assert (sample (false,false,Host::playing,Host::playing,true,true) == D::offline);
static_assert (sample (true,true,Host::playing,Host::playing,false,true) == D::unknown);
static_assert (sample (true,true,Host::unknown,Host::unknown) == D::unknown);
static_assert (!comparisonTransportCopy (false,D::playing).title);
static_assert (std::string_view (comparisonTransportCopy (true,D::stopped).next).find ("Start DAW playback") != std::string_view::npos);
static_assert (std::string_view (comparisonTransportCopy (true,D::unknown).next).find ("Start DAW playback") == std::string_view::npos);
}
