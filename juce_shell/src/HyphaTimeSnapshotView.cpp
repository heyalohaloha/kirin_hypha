#include "HyphaObservatoryView.h"

namespace hypha::observatory
{
bool View::setTimeSnapshot (const KirinTimeSnapshotV2& packet,
                            std::vector<KirinTimeHistoryEntryV2> main,
                            std::vector<KirinTimeHistoryEntryV2> psr,
                            double pollStartedMs, double nowMs, bool showPsr, std::uint8_t hostCycle)
{
    // A separate TIME poll may complete around a meter/session replacement. The
    // RUN path already binds to that visible source; do the same for HISTORY.
    // No observation is borrowed from the retired format after a busy poll.
    if (frameAvailable)
    {
        const auto& meter = observatoryFrame.meter;
        const auto& span = packet.post_span;
        if (span.epoch != meter.measurement_epoch || span.generation != meter.generation
            || span.sample_rate != meter.sample_rate || span.channels != meter.channels)
            return false;
    }
    if (! timePresentation.apply (packet, std::move (main), std::move (psr),
                                  pollStartedMs, nowMs, showPsr))
        return false;
    timePresentation.setHostCycle (hostCycle);
    repaint (bodyArea);
    return true;
}

void View::advanceTimePresentation (double nowMs)
{
    if (timePresentation.advance (nowMs)) repaint (bodyArea);
}

void View::retireTimePresentation (bool localSourceChanged)
{
    timePresentation.retire (localSourceChanged);
    repaint (bodyArea);
}

}
