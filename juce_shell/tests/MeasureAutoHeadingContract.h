#pragma once
#include "../src/HyphaLanguage.h"
#include "../src/HyphaMeasurePainter.h"
#include "../src/HyphaObservatoryContract.h"
#include "../src/measure/MeasureFrequencyText.h"
#include "../src/HyphaTheme.h"
#include "../src/HyphaTextStyle.h"

namespace hypha::tests::measure_auto_heading
{
inline bool verify()
{
    using namespace measure_face;
    if (measuredFrequencyText (999.95, true) != "1k"
        || measuredFrequencyText (1000.1, false) != "1.0001 kHz"
        || measuredFrequencyText (1000.2, false) != "1.0002 kHz"
        || measuredFrequencyText (12345.6, false) != "12.3456 kHz") return false;
    for (const auto size : {std::pair {900, 600}, std::pair {600, 400}})
    {
        const auto shell = observatory::shellLayout (observatory::Role::post,
            {size.first, size.second}, observatory::GuidePresence::absent);
        const Box body {shell.body.x, shell.body.y, shell.body.width, shell.body.height};
        const auto context = presentation::forEditor (size.first, size.second);
        const auto layout = MeasureLayout (MeasureLayout::content (body)).inventory (6);
        const auto row = layout.row (0, 6);
        const int up = size.first >= 900 && size.second >= 600 ? 2 : 0;
        const auto font = labelFont (labelFont (context, typography::TextRole::readout,
                                               typography::Composition::visualization), float (12 + up));
        const auto width = text_style::shownWidth (font, measuredFrequencyText (12345.6, false));
        if (width > row.getWidth() - 14) return false;
    }
    unsigned total = 0, keptBand = 0, routedToPanel = 0;
    bool reproducedGuard = false, reproducedFallback = false;
    for (auto language : { i18n::Language::japanese, i18n::Language::english })
    {
        i18n::ScopedLanguage scope (language);
        for (int height = 200; height <= 600; height += 2)
        {
            const int width = height * 3 / 2;
            const auto shell = observatory::shellLayout (observatory::Role::post,
                { width, height }, observatory::GuidePresence::absent);
            const Box body { shell.body.x, shell.body.y, shell.body.width, shell.body.height };
            const auto context = presentation::forEditor (width, height);
            const auto area = MeasureLayout::content (body);
            for (int size : { 0, 6 })
                for (int state : { 0, 1, 2 })
                    for (const auto* code : { "BLOCKED PLAYING", "BLOCKED LOGIC ROUTE", "BLOCKED AU LOGIC STOPPED CALLBACK",
                                              "BLOCKED LOGIC PRE CHECK NOT QUIET", "BLOCKED CUBASE NO RECENT PROCESSING" })
                    {
                        MeasurePresentation v;
                        v.automatic.stage = state == 2 ? SessionStage::measuring : SessionStage::stopped;
                        v.pathState = i18n::tr (state == 0 ? "DAW: PLAYING" : "DAW: STOPPED");
                        v.disabledReason = i18n::tr (MeasureLayout::blockText (code));
                        for (int i = 0; i < size; ++i)
                            v.automatic.rows.push_back ({ MeasureLayout::inventoryTitle (i), {}, {}, {}, {} });
                        const auto band = autoReasonBand (context, v, body, size != 0);
                        const auto before = MeasureLayout (area).inventory (size);
                        const auto shown = MeasureLayout (area.withTrimmedTop (band)).inventory (size);
                        const bool visible = size == 0 ? shown.drawsCategoryOverview() : shown.drawsInventory();
                        if (state == 2 && band != 0) return false;
                        if (visible)
                        {
                            const auto first = size == 0 ? shown.categoryRow (0)
                                : shown.row (0, juce::jmin (size, shown.pageSize()));
                            if (first.intersects (shown.header)) return false;
                            if ((size == 0 || band > 0) && first.getY() < shown.header.getBottom()) return false;
                        }
                        if (band > 0)
                        {
                            if (! shown.keepsAutoInventoryUnderHeader (before, size)) return false;
                            ++keptBand;
                        }
                        else if (state != 2) ++routedToPanel;
                        if (width == 372 && language == i18n::Language::japanese && size == 0 && state == 0
                            && juce::String (code) == "BLOCKED LOGIC ROUTE")
                            reproducedGuard = visible
                                && ! MeasureLayout (area.withTrimmedTop (66)).inventory (0)
                                    .keepsAutoInventoryUnderHeader (before, 0);
                        if (width == 372 && language == i18n::Language::japanese && size == 0 && state == 0
                            && juce::String (code) == "BLOCKED CUBASE NO RECENT PROCESSING")
                            reproducedFallback = visible
                                && ! MeasureLayout (area.withTrimmedTop (80)).inventory (0)
                                    .keepsAutoInventoryUnderHeader (before, 0);
                        ++total;
                    }
        }
    }
    return total == 12060 && keptBand > 0 && routedToPanel > 0 && reproducedGuard && reproducedFallback;
}
}
