#pragma once
#include <juce_core/juce_core.h>
#include <cstring>

namespace hypha::signal_product
{
inline bool logicAuName (const juce::String& name) noexcept
{
    return name == "Logic Pro" || name == "Logic Pro X";
}

inline bool auHelperName (const juce::String& name) noexcept
{
    return name == "AUHostingServiceXPC_arrow" || name == "AUHostingServiceXPC"
        || name == "AUHostingService" || name == "AUHostingCompatibilityService";
}

inline const char* nativePreparationBlock (const char* why, bool logicAu) noexcept
{
    if (logicAu && why)
    {
        const auto is = [why] (const char* code) { return std::strcmp (why, code) == 0; };
        if (is ("ROUTE") || is ("OWNER_ROUTE")) return "BLOCKED LOGIC ROUTE";
        if (is ("PAIR_MISSING_OR_BUSY") || is ("PAIR_DUPLICATE_PRE") || is ("PAIR_DUPLICATE_POST"))
            return "BLOCKED LOGIC PRE";
        if (is ("HOST_FORMAT_OR_IDENTITY") || is ("HOST_WITNESS_OR_IDENTITY")
            || is ("FORMAT") || is ("PEER_MISSING") || is ("EXPORT") || is ("ABI"))
            return "BLOCKED IDENTITY";
    }
    // No current fact that proves which item prevented preparation.
    return "BLOCKED ADMISSION";
}
}
