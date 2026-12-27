#pragma once

#include "ChannelRoles.h"
#include <array>
#include <cstdint>

namespace kirin::surround_product_admission
{
using Set = juce::AudioChannelSet;
using Layouts = juce::AudioProcessor::BusesLayout;
using Ordered51 = std::array<std::uint8_t, 6>;
inline constexpr Ordered51 canonical51 {
    KIRIN_CHANNEL_ROLE_LEFT, KIRIN_CHANNEL_ROLE_RIGHT, KIRIN_CHANNEL_ROLE_CENTRE,
    KIRIN_CHANNEL_ROLE_LFE, KIRIN_CHANNEL_ROLE_LEFT_SURROUND,
    KIRIN_CHANNEL_ROLE_RIGHT_SURROUND
};

// These arrays must originate from the native wrapper's active negotiation,
// after it has established the ordering actually received by the processor.
// They cannot be constructed from the proposed JUCE set or channel count.
struct ValidationWitness
{
    Ordered51 actualInputRoles;
    Ordered51 actualOutputRoles;
    std::uint64_t observedNegotiation = 0;
    bool preciseMeasurementIngress = false;
    bool measurementOnlyExclusionsReady = false;
};

inline bool exact51SetMatchesOrderedRoles (const Set& set, const Ordered51& actual)
{
    if (set != Set::create5point1() || actual != canonical51)
        return false;
    for (int slot = 0; slot < set.size(); ++slot)
        if (channelRoleFor (set.getTypeOfChannel (slot)) != actual[static_cast<std::size_t> (slot)])
            return false;
    return true;
}

inline bool supports (const Layouts& layouts,
                      const ValidationWitness* validation = nullptr,
                      std::uint64_t currentNegotiation = 0)
{
    // Missing main buses are not an admitted zero-channel or mono layout.
    if (layouts.inputBuses.isEmpty() || layouts.outputBuses.isEmpty()) return false;
    const auto& input = layouts.getMainInputChannelSet();
    const auto& output = layouts.getMainOutputChannelSet();
    if (input != output)
        return false;
    // Preserve the existing legacy negotiation exactly; no new Aux behaviour.
    if (output == Set::mono() || output == Set::stereo())
        return true;
    return validation != nullptr
        && currentNegotiation != 0 && validation->observedNegotiation == currentNegotiation
        && validation->preciseMeasurementIngress && validation->measurementOnlyExclusionsReady
        && layouts.inputBuses.size() == 1 && layouts.outputBuses.size() == 1
        && exact51SetMatchesOrderedRoles (input, validation->actualInputRoles)
        && exact51SetMatchesOrderedRoles (output, validation->actualOutputRoles);
}
// Shipping entry: a synthetic witness cannot promote a layout in any wrapper.
// The isolated negotiation witness remains a separate internal contract.
inline bool supportsProduction (const Layouts& layouts)
{
    return supports (layouts);
}
}
