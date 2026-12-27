#pragma once
#include <string_view>
namespace hypha::signal_product
{
// Presentation only. A recent native obstruction is more actionable than
// "not prepared". Never equate this copy with permission to emit any samples.
constexpr std::string_view stoppedAdmissionFeedback (std::string_view observer,
                                                      std::string_view product) noexcept
{
    if (! observer.empty()) return observer;
    if (product.size() > 8 && product.substr (0, 8) == "BLOCKED ") return product;
    return "BLOCKED ADMISSION";
}
constexpr std::string_view stoppedAdmissionFeedbackForMode (unsigned mode, std::string_view automatic,
                                                             std::string_view signal) noexcept
{
    return stoppedAdmissionFeedback ({}, mode == 0 ? automatic : mode == 2 ? signal : std::string_view {});
}
// A prolonged generic wait is not evidence of a particular failure.
constexpr std::string_view longPreparationFeedback (bool generic, double elapsedMs, std::string_view path) noexcept
{
    if (! generic || elapsedMs < 20000.0) return {};
    if (path == "BLOCKED PAIR" || path == "BLOCKED PLAYING" || path == "BLOCKED CLOCK") return path;
    return "BLOCKED PREPARATION LONG";
}
// Too many earlier measurements still mute an output. Waiting gives no place back, so this
// is said instead of a pending or a general stop: by the registry, which refuses the next
// pair for it, or as the end of the last run while nothing else is known.
constexpr bool mutesLeft (std::string_view refused, bool endedByIt) noexcept
{
    return refused.empty() ? endedByIt : refused == "TOO_MANY_MUTED";
}
constexpr const char* stoppedRegistryFeedback (std::string_view reason) noexcept
{
    if (reason == "PAIR_BUILD_MISMATCH") return "BLOCKED PRE POST BUILD MISMATCH";
    if (reason == "PAIR_MISSING_OR_BUSY") return "BLOCKED PRE UNAVAILABLE";
    if (reason == "PAIR_PRE_ABSENT") return "BLOCKED PRE NOT RUNNING";
    if (reason == "TOO_MANY_MUTED") return "BLOCKED MUTES LEFT";
    if (reason == "PAIR_DUPLICATE_PRE" || reason == "PAIR_DUPLICATE_POST") return "BLOCKED AMBIGUOUS PAIR";
    if (reason == "HOST_FORMAT_OR_IDENTITY" || reason == "HOST_WITNESS_OR_IDENTITY"
        || reason == "FORMAT" || reason == "PEER_MISSING" || reason == "EXPORT" || reason == "ABI")
        return "BLOCKED IDENTITY";
    return "BLOCKED ADMISSION";
}
}
