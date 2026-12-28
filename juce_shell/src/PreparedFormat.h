#pragma once

#include "ChannelRoles.h"

#include <cmath>
#include <cstdint>
#include <vector>

/**
    What format the engine was built for, and what to do when the host asks for a different one.

    Two facts have to be kept apart. Whether a format change *can be applied now* is one question;
    whether it *happened* is another. Record owns the engine while it runs, so an incompatible
    re-prepare cannot be applied — but dropping it on the floor means the shell keeps measuring in
    the old format until the host happens to call prepareToPlay again, which it may never do
    (棚卸し §16.4). Holding the request keeps Stop authority with the user (B-334) without
    forgetting what was asked for.
*/
namespace kirin
{

enum class PreparedProductMode : uint8_t
{
    none = 0,
    stereoWorkflows,
    surroundMeasurementOnly,
};

inline PreparedProductMode productModeForRoles (const std::vector<uint8_t>& roles) noexcept
{
    if (supportsStereoWorkflows (roles)) return PreparedProductMode::stereoWorkflows;
    if (isSurround51Roles (roles)) return PreparedProductMode::surroundMeasurementOnly;
    return PreparedProductMode::none;
}

/** A format Hypha measures. When no engine can be built for one of these, building it again later may succeed. */
inline bool measurable (double sampleRate, const std::vector<uint8_t>& roles) noexcept
{ return sampleRate > 0.0 && productModeForRoles (roles) != PreparedProductMode::none; }

/** The audio format an engine is actually bound to. Empty roles means no engine. */
struct PreparedFormat
{
    double sampleRate = 0.0;
    std::vector<uint8_t> channelRoles;
    // The prepare (liveCompare.formatGeneration) that last confirmed this rate, reused or held
    // formats included, and the host callback count when it completed; written with the rate
    // under handleLock, 0 when nothing is prepared. Readers take them under the same lock.
    std::uint64_t generation = 0, callbackBoundary = 0;

    /** Same rate and the same channels in the same order.

        Roles rather than a count: ten channels are 7.1.2 or 5.1.4, and eight are 7.1 or 5.1.2.
        A count-only comparison reuses an engine built for a different set of speakers, and every
        channel after the first divergence is then measured as something it is not.
    */
    bool matches (double rate, const std::vector<uint8_t>& roles) const noexcept
    {
        return ! channelRoles.empty() && std::abs (sampleRate - rate) <= 0.001
            && channelRoles == roles;
    }
};

/** What prepareToPlay should do about the format the host just negotiated. */
enum class PrepareAction
{
    reuse,       ///< Same format. Keep the engine and whatever Record is doing with it.
    rebuild,     ///< Different format and the engine is free. Replace it.
    holdForRecord ///< Different format while Record owns the engine. Remember, do not apply.
};

inline PrepareAction decidePrepare (bool hasEngine,
                                    bool isRecording,
                                    double sampleRate,
                                    const std::vector<uint8_t>& roles,
                                    const PreparedFormat& prepared) noexcept
{
    if (hasEngine && prepared.matches (sampleRate, roles))
        return PrepareAction::reuse;
    if (hasEngine && isRecording)
        return PrepareAction::holdForRecord;
    return PrepareAction::rebuild;
}

/** A format change that arrived while Record owned the engine, kept until it can be applied. */
struct HeldFormat
{
    bool held = false;
    double sampleRate = 0.0;
    int maxBlockFrames = 0;
    double retryAtMs = 0.0; ///< An engine that could not be built is tried again, once a second.

    void hold (double rate, int frames) noexcept
    {
        held = true;
        sampleRate = rate;
        maxBlockFrames = frames;
        retryAtMs = 0.0;
    }

    void retryLater (double nowMs) noexcept { retryAtMs = nowMs + 1000.0; }
    void release() noexcept { held = false; }
};

} // namespace kirin
