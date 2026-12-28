#pragma once

#include "HyphaSpaceLiveDisplay.h"
#include "HyphaTextStyle.h"
#include "HyphaTheme.h"
#include "kirin_hypha_ffi.h"

#include <cmath>

namespace hypha::space_no_input
{
// 音が来ていない時は、空の図のまま黙らずに一言だけ中央に出す。値か光が 1 つでもある時は出さない。
inline bool showing (const KirinMeterSession& meter, bool available, const space_live::Display* live)
{
    return available && meter.channels == 2 && live != nullptr && live->dark()
        && meter.balance_state != KIRIN_BALANCE_LEFT_ONLY && meter.balance_state != KIRIN_BALANCE_RIGHT_ONLY
        && meter.balance_state != KIRIN_BALANCE_NUMERIC && ! std::isfinite (meter.correlation);
}

inline void paint (juce::Graphics& g, juce::Rectangle<int> room, const KirinMeterSession& meter, bool available,
                   const space_live::Display* live, presentation::Context presentation)
{
    if (! showing (meter, available, live)) return;
    g.setColour (COL_TEXT_SECONDARY);
    g.setFont (monoFont (presentation, typography::TextRole::status, typography::Composition::visualization));
    text_style::drawText (g, "No input", room, juce::Justification::centred);
}
}
