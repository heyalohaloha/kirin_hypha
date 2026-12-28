#pragma once
#include <cstddef>
#include <cstdint>
#include <cmath>

namespace hypha::signal_product::proposal
{
// A worker receives the pilot from an already approved route. None of this
// proof grants permission to emit the pilot or establishes downstream mute.
// POST-local render coordinates, never physical I/O settings, are used.
struct PilotBindingV2
{
    std::uint64_t run {}, press {}, route {}, epoch {}, program {};
    bool complete() const noexcept { return run && press && route && epoch && program; }
    bool same (const PilotBindingV2& x) const noexcept
    {
        return run == x.run && press == x.press && route == x.route
            && epoch == x.epoch && program == x.program;
    }
};
struct AuthorizedCaptureV2
{
    PilotBindingV2 binding {};
    std::uint64_t captureStart {}, captureEnd {}, writtenFrames {};
    std::uint32_t rate {};
    std::uint8_t channels {};
    bool actualPreWrite {}, existingDownstreamMute {}, interrupted {};
};
struct PilotCaptureBlockV2
{
    PilotBindingV2 binding {};
    std::uint64_t first {};
    std::uint32_t frames {}, rate {};
    bool realTime {}, transportKnownStopped {}, bypassed {};
};

// A message/worker owned view of immutable native receipts. Control/start
// remains separate. Bounded buffer memory and any sample copy belong to the
// existing POST capture queue, never this origin verifier.
class PilotCaptureContinuityV2
{
public:
    explicit PilotCaptureContinuityV2 (AuthorizedCaptureV2 expected)
        : route (expected), next (expected.captureStart) {}
    bool accept (const PilotCaptureBlockV2& x) noexcept
    {
        if (invalid || ! route.binding.complete() || ! route.binding.same (x.binding)
            || route.interrupted || ! route.existingDownstreamMute || ! route.actualPreWrite
            || route.captureStart >= route.captureEnd || route.rate < 8000 || route.rate > 384000
            || ! x.realTime || ! x.transportKnownStopped || x.bypassed
            || x.first != next || x.rate != route.rate || ! x.frames || x.frames > 4096
            || next > route.captureEnd || x.frames > route.captureEnd - next)
        {
            invalid = true;
            return false;
        }
        next += x.frames;
        return true;
    }
    bool complete() const noexcept { return ! invalid && route.captureStart < route.captureEnd && next == route.captureEnd; }
private:
    AuthorizedCaptureV2 route;
    std::uint64_t next;
    bool invalid {};
};
struct IndependentPilotMatchesV2
{
    PilotBindingV2 binding {};
    // Integer boundaries at the original capture rate, not FFT-array offsets.
    std::uint64_t centreOrigin {}, leadingOrigin {}, trailingOrigin {}, otherLaneOrigin {};
    std::uint32_t waveformFrames {};
    bool centreUnique {}, leadingVerified {}, trailingVerified {}, otherLaneVerified {};
};
struct ContentOriginResultV2
{
    std::uint64_t postFirstFrame {};
    bool accepted {};
};

// Non-RT consumer confirms three disjoint apertures directly from captured
// PCM. The unique nominated bin is from the current worker's existing
// ambiguity-rejecting FFT search; a stale/ambiguous bin cannot skip this step.
template <typename Sample>
inline bool verifyRawPilotApertures (const AuthorizedCaptureV2& capture,
    const float* exactPre, std::size_t exactFrames, const Sample* postInterleaved,
    std::size_t postFrames, std::uint64_t nominatedOrigin) noexcept
{
    if (! exactPre || ! postInterleaved || exactFrames != capture.writtenFrames
        || exactFrames < 512 || exactFrames > capture.rate || capture.rate > 384000
        || (capture.channels != 1 && capture.channels != 2)
        || capture.captureEnd <= capture.captureStart
        || postFrames != capture.captureEnd - capture.captureStart
        || postFrames > capture.rate * 3u || nominatedOrigin < capture.captureStart)
        return false;
    const auto offset = nominatedOrigin - capture.captureStart;
    if (offset > postFrames || exactFrames > postFrames - offset) return false;
    const auto length = exactFrames / 8u;
    const auto verifies = [&] (std::size_t first, unsigned ch) {
        double dot = 0., original = 0., recorded = 0.;
        for (std::size_t i = first; i < first + length; ++i)
        {
            const double x = exactPre[i], y = postInterleaved[(offset + i) * capture.channels + ch];
            if (! std::isfinite (x) || ! std::isfinite (y)) return false;
            dot += x * y;
            original += x * x;
            recorded += y * y;
        }
        return original > 1.e-12 && recorded > 1.e-12
            && std::isfinite (original * recorded) && std::abs (dot) >= 0.80 * std::sqrt (original * recorded);
    };
    for (unsigned ch = 0; ch < capture.channels; ++ch)
        if (! verifies (length, ch) || ! verifies (length * 3u, ch) || ! verifies (length * 6u, ch)) return false;
    return true;
}

inline ContentOriginResultV2 contentOrigin (
    const AuthorizedCaptureV2& capture, const IndependentPilotMatchesV2& match) noexcept
{
    const auto sameAperture = [] (std::uint64_t reference, std::uint64_t other)
    { return reference >= other ? reference - other <= 1 : other - reference <= 1; };
    if (! capture.binding.complete() || ! capture.binding.same (match.binding)
        || ! capture.actualPreWrite || ! capture.existingDownstreamMute || capture.interrupted
        || capture.rate < 8000 || capture.rate > 384000 || (capture.channels != 1 && capture.channels != 2)
        || ! match.waveformFrames || match.waveformFrames != capture.writtenFrames
        || match.waveformFrames > capture.rate || match.waveformFrames < 512
        || capture.captureEnd <= capture.captureStart
        || ! match.centreUnique || ! match.leadingVerified || ! match.trailingVerified
        || ! sameAperture (match.centreOrigin, match.leadingOrigin)
        || ! sameAperture (match.centreOrigin, match.trailingOrigin)
        || (capture.channels == 2 && (! match.otherLaneVerified
            || ! sameAperture (match.centreOrigin, match.otherLaneOrigin)))
        || match.centreOrigin < capture.captureStart || match.centreOrigin >= capture.captureEnd
        || capture.captureEnd - match.centreOrigin < match.waveformFrames)
        return {};
    return { match.centreOrigin, true };
}
}
