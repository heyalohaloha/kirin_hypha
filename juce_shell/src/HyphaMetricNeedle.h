#pragma once
#include "HyphaUiContract.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>

namespace hypha::metric_needle
{
enum class Face : std::uint8_t { vu, lu, psr, crest, sharp };
enum class Status : std::uint8_t { ready, measuring, unavailable };
enum class ReadStatus : std::uint8_t { missing, busy, ready };
constexpr double missing = std::numeric_limits<double>::quiet_NaN();
constexpr bool metric (Face face) noexcept
{ return face == Face::psr || face == Face::crest || face == Face::sharp; }
constexpr Face normaliseFace (int saved) noexcept
{ return saved >= 0 && saved <= 4 ? static_cast<Face> (saved) : Face::vu; }
// Keep vu_lu_choice separate. Legacy 4/5 retain their face but lose the removed I window.
constexpr std::uint8_t normaliseLegacyChoice (int saved) noexcept
{
    const auto clamped = saved < 0 ? 0 : saved > 5 ? 5 : saved;
    return static_cast<std::uint8_t> ((clamped & 1) | ((clamped == 2 || clamped == 3) ? 2 : 0));
}
inline Face restoredFace (std::optional<int> savedFace, int legacyChoice) noexcept
{ return savedFace ? normaliseFace (*savedFace) : (normaliseLegacyChoice (legacyChoice) & 1 ? Face::lu : Face::vu); }
constexpr const char* label (Face face) noexcept
{
    switch (face) {
        case Face::vu: return "VU"; case Face::lu: return "LU";
        case Face::psr: return "PSR"; case Face::crest: return "CREST"; case Face::sharp: return "SHARP";
    }
    return "VU";
}
constexpr const char* unit (Face face) noexcept { return face == Face::sharp ? "acum" : metric (face) ? "dB" : ""; }
inline double extent (Face face) noexcept { return face == Face::sharp ? 1.5 : metric (face) ? 24.0 : missing; }
inline double relative (double measured, double median) noexcept
{
    const auto result = measured - median;
    return std::isfinite (measured) && std::isfinite (median) && std::isfinite (result) ? result : missing;
}
inline std::optional<float> normalized (Face face, double difference) noexcept
{
    const auto range = extent (face);
    if (!std::isfinite (range) || !std::isfinite (difference)) return std::nullopt;
    return static_cast<float> ((std::clamp (difference, -range, range) + range) / (2.0 * range));
}
inline int rangeEdge (Face face, double difference) noexcept
{
    const auto range = extent (face);
    if (!std::isfinite (range) || !std::isfinite (difference)) return 0;
    return difference < -range ? -1 : difference > range ? 1 : 0;
}
struct Band { double low = missing, high = missing; };
// Presentation-only invalidation; these fields are never drawn.
struct FrameContext
{
    std::string referenceIdentity;
    std::uint64_t referenceRevision = 0;
    std::uint32_t playbackRun = 0;
    bool playing = false;
    std::uint64_t pairRevision = 0;
    std::uint32_t sampleRate = 0, channels = 0;
    int pairState = -1; // No second (blocking) pair lookup on a BUSY tick.
};
struct Frame
{
    Face face = Face::psr;
    Status status = Status::unavailable;
    bool ownIsPre = false;
    bool liveMetricBusy = false;
    bool liveWindowPending = false; // Only the same freshly qualified PRE/POST comparison.
    // All values must have this face's definition. PRE/own are an exact pair;
    // REF is admitted by the caller's FOLLOW/source/position authority checks.
    double own = missing, pre = missing, reference = missing;
    double median = missing;
    Band band;
    std::string song;
    std::string reason; // Fixed diagnostic code, never a path or display text.
    FrameContext context;
    double readoutOwn = missing, readoutPre = missing;
};
inline bool sameDisplayNumber (double left, double right) noexcept
{
    if (left == right) return left != 0.0 || std::signbit (left) == std::signbit (right);
    return std::isnan (left) && std::isnan (right);
}
inline bool sameFrameForPaint (const Frame& a, const Frame& b) noexcept
{
    return a.face == b.face && a.status == b.status && a.ownIsPre == b.ownIsPre
        && a.liveWindowPending == b.liveWindowPending
        && a.reason == b.reason && a.song == b.song
        && a.context.referenceIdentity == b.context.referenceIdentity
        && a.context.referenceRevision == b.context.referenceRevision
        && a.context.playbackRun == b.context.playbackRun && a.context.playing == b.context.playing
        && sameDisplayNumber (a.own, b.own) && sameDisplayNumber (a.pre, b.pre)
        && sameDisplayNumber (a.readoutOwn, b.readoutOwn) && sameDisplayNumber (a.readoutPre, b.readoutPre)
        && sameDisplayNumber (a.reference, b.reference) && sameDisplayNumber (a.median, b.median)
        && sameDisplayNumber (a.band.low, b.band.low) && sameDisplayNumber (a.band.high, b.band.high);
}
class FrameUpdate
{
public:
    using Clock = std::chrono::steady_clock;
    const Frame& current() const noexcept { return last; }
    bool replace (Frame next) { return replace (std::move (next), Clock::now()); }
    bool replace (Frame next, Clock::time_point now)
    {
        const bool retainingBusy = seen && next.liveMetricBusy && now < liveDeadline
            && sameLiveMetricContext (last, next);
        if (retainingBusy)
        {
            // A short BUSY interval may retain display continuity, but must
            // not refresh the previous live measurement or its reason.
            next.own = last.own;
            next.pre = last.pre;
            next.liveWindowPending = last.liveWindowPending;
            next.context.pairState = last.context.pairState;
        }
        if (!next.liveMetricBusy)
            liveDeadline = (std::isfinite (next.own) || std::isfinite (next.pre) || next.liveWindowPending)
                ? now + std::chrono::milliseconds (200) : Clock::time_point {};
        if (!retainingBusy && (!seen || now >= readoutDeadline || readoutContextChanged (last, next)))
        {
            next.readoutOwn = next.own;
            next.readoutPre = next.pre;
            readoutDeadline = now + std::chrono::milliseconds (ui_contract::metricReadoutHoldMs);
        }
        else
        {
            next.readoutOwn = last.readoutOwn;
            next.readoutPre = last.readoutPre;
        }
        next.liveMetricBusy = false;
        const bool redraw = !seen || !sameFrameForPaint (last, next);
        last = std::move (next);
        seen = true;
        return redraw;
    }
private:
    static bool readoutContextChanged (const Frame& a, const Frame& b) noexcept
    {
        const auto& x = a.context;
        const auto& y = b.context;
        return a.face != b.face || a.status != b.status || a.ownIsPre != b.ownIsPre
            || !sameDisplayNumber (a.median, b.median)
            || x.referenceIdentity != y.referenceIdentity || x.referenceRevision != y.referenceRevision
            || x.playbackRun != y.playbackRun || x.playing != y.playing
            || std::isfinite (a.own) != std::isfinite (b.own)
            || std::isfinite (a.pre) != std::isfinite (b.pre);
    }
    static bool sameLiveMetricContext (const Frame& a, const Frame& b) noexcept
    {
        const auto& x = a.context;
        const auto& y = b.context;
        return a.status == Status::ready && b.status == Status::ready && a.ownIsPre == b.ownIsPre
            && a.face == b.face && (a.face == Face::psr || a.face == Face::crest)
            && x.playing && y.playing && x.playbackRun == y.playbackRun
            && x.referenceIdentity == y.referenceIdentity && x.referenceRevision == y.referenceRevision
            && x.sampleRate == y.sampleRate && x.channels == y.channels && x.pairRevision == y.pairRevision
            && (y.pairState < 0 || x.pairState == y.pairState);
    }
    Clock::time_point liveDeadline {}, readoutDeadline {};
    Frame last;
    bool seen = false;
};
struct Reading
{
    double own = missing, pre = missing, reference = missing;
    double readoutOwn = missing, readoutPre = missing;
    std::optional<float> ownPosition, prePosition, referencePosition;
    std::optional<Band> relativeBand;
};
// Unknown/private diagnostic content must never reach the screen.
inline const char* reasonText (const std::string& code) noexcept
{
    if (code == "select_reference_post") return "Choose Reference in POST";
    if (code == "preparing") return "Preparing measurement";
    if (code == "unsupported_format") return "Unsupported audio format";
    if (code == "read_failed") return "Audio could not be read";
    if (code == "source_changed") return "Source changed. Prepare in Kirin OS";
    if (code == "source_unavailable") return "Audio source unavailable";
    if (code == "private_copy_required") return "Copy failed. Check disk space";
    if (code == "capacity_exceeded") return "Scan limit. Try shorter audio";
    if (code == "audio_too_short") return "Audio too short. Choose a longer file";
    if (code == "cue_too_short") return "Cue too short. Choose a longer Cue";
    if (code == "no_valid_value") return "No value. Try another song";
    if (code == "analysis_failed") return "Measurement failed. Try another song";
    return "UNAVAILABLE";
}
inline Reading reading (const Frame& frame) noexcept
{
    Reading result;
    if (!metric (frame.face) || frame.status != Status::ready || !std::isfinite (frame.median)) return result;
    result.own = relative (frame.own, frame.median);
    result.pre = frame.ownIsPre ? missing : relative (frame.pre, frame.median);
    result.readoutOwn = relative (frame.readoutOwn, frame.median);
    result.readoutPre = frame.ownIsPre ? missing : relative (frame.readoutPre, frame.median);
    result.reference = relative (frame.reference, frame.median);
    result.ownPosition = normalized (frame.face, result.own);
    result.prePosition = normalized (frame.face, result.pre);
    result.referencePosition = normalized (frame.face, result.reference);
    const auto low = relative (frame.band.low, frame.median), high = relative (frame.band.high, frame.median);
    if (std::isfinite (low) && std::isfinite (high) && low <= high
        && high >= -extent (frame.face) && low <= extent (frame.face)) result.relativeBand = Band {low, high};
    return result;
}
}
