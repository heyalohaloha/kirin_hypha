#pragma once
#include <array>
#include <string_view>

namespace hypha::measure_face
{
inline std::string_view signalTerminalTranslationKey (std::string_view status) noexcept
{
    // These are SIGNAL's post-measurement reasons, not admission status.
    // A numeric range or noise-floor bound is appended unchanged by the painter.
    constexpr std::array<std::string_view, 16> keys {
        "PARTIAL NO STEREO FLOOR", "PARTIAL NEED MATCHED AXIS", "PARTIAL NO INDEPENDENT FLOOR",
        "PARTIAL NEED PINK", "PARTIAL NO RESOLVED TRANSITION", "PARTIAL NO STABLE BURST",
        "PARTIAL NO STABLE STEP", "PARTIAL NO QUIET REFERENCE", "PARTIAL UNSETTLED",
        "PARTIAL FINAL NEAR ZERO", "PINK LOW COHERENCE",
        "NO SINGLE DELAY", "NO GAIN CHANGE", "DELAY BY FREQUENCY", "DELAY UNSTABLE RETRY", "DELAY UNREAD RETRY"
    };
    for (const auto key : keys)
        if (status == key || (status.size() > key.size() && status[key.size()] == ' '
                              && status.compare (0, key.size(), key) == 0))
            return key;
    return {};
}
// Docket keys are stable; only the English screen uses reader-facing prose. The
// localized key and original numerical suffix remain independent of this map.
inline std::string_view signalTerminalEnglishText (std::string_view key) noexcept
{
    if (key == "PARTIAL NO STEREO FLOOR") return "Partial result: left and right noise floors not measured";
    if (key == "PARTIAL NEED MATCHED AXIS") return "Partial result: measurement points do not match";
    if (key == "PARTIAL NO INDEPENDENT FLOOR") return "Partial result: no separate noise-floor reading";
    if (key == "PARTIAL NEED PINK") return "Partial result: select pink noise to measure this";
    if (key == "PARTIAL NO RESOLVED TRANSITION") return "Partial result: transition not found";
    if (key == "PARTIAL NO STABLE BURST") return "Partial result: short signal did not settle";
    if (key == "PARTIAL NO STABLE STEP") return "Partial result: stepped signal did not settle";
    if (key == "PARTIAL NO QUIET REFERENCE") return "Partial result: no quiet reference";
    if (key == "PARTIAL UNSETTLED") return "Partial result: values did not settle";
    if (key == "PARTIAL FINAL NEAR ZERO") return "Partial result: final level is near zero, so no percentage";
    if (key == "PINK LOW COHERENCE") return "LOW COHERENCE: noise, change over time, or distortion";
    if (key == "NO SINGLE DELAY") return "Two arrivals";
    if (key == "DELAY BY FREQUENCY") return "The delay differs by frequency.";
    if (key == "DELAY UNSTABLE RETRY") return "Delay changes. Delay is not a single value. Check the processing in between and measure again while stopped.";
    if (key == "DELAY UNREAD RETRY") return "Delay could not be measured. Delay is not a single value. Check the processing in between and measure again while stopped.";
    if (key == "NO GAIN CHANGE") return "No gain change (within 0.05 dB)";
    return {};
}
inline std::string_view compactDelayTerminal(std::string_view key) noexcept
{
    if (key == "DELAY UNSTABLE RETRY") return "Delay unstable. Check processing; retry stopped.";
    if (key == "DELAY UNREAD RETRY") return "Delay unmeasured. Check processing; retry stopped.";
    return {};
}
}
