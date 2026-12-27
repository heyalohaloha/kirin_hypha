#pragma once

namespace hypha::live_compare_ui
{
enum class DisplayTransport { unknown, playing, stopped, offline };
struct TransportCopy { const char* title {}; const char* next {}; };

// Use the already-published host report, not the raw playing fallback.
// The repeated reads only reject visible transitions; this is not a
// same-block sample clock, an audibility witness or an admission decision.
template<class Report>
constexpr DisplayTransport transportFromObserved (bool offlineBefore, bool offlineAfter, bool freshBefore,
                                                   bool freshAfter, Report before, Report after) noexcept
{
    if (offlineBefore != offlineAfter) return DisplayTransport::unknown;
    if (offlineAfter) return DisplayTransport::offline;
    if (! freshBefore || ! freshAfter || before != after) return DisplayTransport::unknown;
    if (after == Report::playing) return DisplayTransport::playing;
    if (after == Report::stopped) return DisplayTransport::stopped;
    return DisplayTransport::unknown;
}
template<class Processor>
DisplayTransport observeComparisonTransport (const Processor& p)
{
    const bool offlineBefore = p.isNonRealtime();
    const auto before = p.hostTransportReport();
    const bool freshBefore = p.heartbeatLive();
    const auto after = p.hostTransportReport();
    const bool freshAfter = p.heartbeatLive();
    const bool offlineAfter = p.isNonRealtime();
    return transportFromObserved (offlineBefore, offlineAfter, freshBefore, freshAfter, before, after);
}
constexpr TransportCopy comparisonTransportCopy (bool presentationAsksToPlay, DisplayTransport state) noexcept
{
    if (! presentationAsksToPlay) return {};
    switch (state)
    {
        case DisplayTransport::playing:
            return { "The DAW reports playback. Comparison is not confirmed.", "Check the PRE/POST track." };
        case DisplayTransport::stopped:
            return { "The DAW reports playback stopped.", "Start DAW playback to resume the comparison." };
        case DisplayTransport::offline:
            return { "Offline rendering is reported.", "Return to normal playback to compare." };
        case DisplayTransport::unknown:
            return { "Waiting for DAW playback confirmation", "Check the DAW playback status and the PRE/POST track." };
    }
    return {};
}
}
