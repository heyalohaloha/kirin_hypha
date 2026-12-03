#pragma once

#include "../src/HyphaAnalysisUiText.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaTextStyle.h"
#include "../src/HyphaSpectrumUiContract.h"
#include "../src/HyphaTheme.h"
#include "../src/HyphaUiContract.h"

#include <cstdlib>
#include <iostream>

// The waiting view fits in two lines at every supported size and does not display names.
namespace hypha::tests
{
inline void verifyAnalysisSlotOwners()
{
    const auto require = [] (bool valid, const char* message)
    {
        if (valid) return;
        std::cerr << "Analysis slot owners: " << message << '\n';
        std::exit (EXIT_FAILURE);
    };
    const auto full = analysis_ui::slotsInUseStatus (analysis_ui::slotOccupancyLabel (8u));
    const auto fallback = analysis_ui::slotsInUseStatus (analysis_ui::slotOccupancyLabel (7u));
    require (full == "ANALYSIS IN USE / 8 SLOTS / CLOSE ONE OR SWITCH IT TO LEVEL",
             "shows the verified count, not the owner names");
    require (fallback == "ANALYSIS IN USE / SET ANOTHER VIEW TO LEVEL OR CLOSE IT",
             "an incomplete lock observation gets no asserted count");
    require (analysis_ui::slotOccupancyLabel (0u).isEmpty()
                 && analysis_ui::slotOccupancyLabel (9u).isEmpty(),
             "unavailable and out-of-range observations never fabricate fullness");

    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        if (language == i18n::Language::japanese)
        {
            const auto shown = text_style::shownText (full);
            require (shown.contains (juce::String::fromUTF8 (u8"8枠を使用中"))
                         && shown.contains (juce::String::fromUTF8 (u8"いずれかを閉じるかLEVELへ切替")),
                     "the count and the next step are translated");
        }
        for (const auto& status : { full, fallback })
        {
            for (const auto& size : ui_contract::spectrumSizePresets)
            {
                const auto context = presentation::forEditor (size.width, size.height);
                const auto plot = ui_contract::spectrumPlotBounds (size.width, size.height);
                const auto width = plot.width - ui_contract::spectrumPlotLeftInset - ui_contract::spectrumPlotRightInset;
                const auto font = monoFont (context, typography::TextRole::status, typography::Composition::visualization);
                const auto lines = text_style::shownWrappedHeight (status, font, width) / font.getHeight();
                require (lines <= 2.5f, "the waiting status fits the view in two lines at every size");
            }
        }
    }
}
}
