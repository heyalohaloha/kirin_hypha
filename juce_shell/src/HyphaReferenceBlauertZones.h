#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "HyphaPresentationContext.h"
#include "HyphaReferenceAComparison.h"
#include "HyphaReferenceHelp.h"
#include "HyphaReferenceHelpText.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"
#include "reference_audition/ReferenceBlauertBands.h"

#include <algorithm>
#include <cmath>

// 2026-10-04：Blauert の帯（ReferenceBlauertBands.h）を Reference
// のスペクトルの図（B の Balance、C の SPECTRUM、V の Check のタブ）に薄く敷き、図の右上に
// 「1k vs 300-400·3-4k / A 1.2 dB LOWER」（300-400 Hz・3-4 kHz に対する 1 kHz の高さを、A を主語に。日本語は
// 「300-400·3-4kに対する1k / Aが1.2 dB低い」。HyphaReferenceAComparison.h）を出す。横軸はどの図も minimumHz〜maximumHz の対数。
// 3–4 kHz まで描かない図（LOW FREQUENCY）には出さない。差が出せないあいだは数字を出さない（R-26）。
namespace hypha::reference_ui
{
inline bool blauertShown (double minimumHz, double maximumHz) noexcept
{
    return minimumHz > 0.0 && minimumHz <= reference_audition::blauertZones.front().lowHz
        && maximumHz >= reference_audition::blauertZones.back().highHz;
}

// 曲線と目盛りの数字より先に描く（線の下に敷く。下の 14 px は目盛りの数字の段）。
// `explained`: the sentence that names these bands is on the screen as well. Bare grey blocks would say nothing.
inline void paintBlauertZones (juce::Graphics& g, juce::Rectangle<float> chart, double minimumHz, double maximumHz, bool explained)
{
    if (! explained || ! blauertShown (minimumHz, maximumHz) || chart.getWidth() < 80.0f || chart.getHeight() < 40.0f) return;
    const auto x = [&chart, minimumHz, maximumHz] (double hz)
    { return chart.getX() + static_cast<float> (std::log (hz / minimumHz) / std::log (maximumHz / minimumHz)) * chart.getWidth(); };
    g.setColour (COL_MUTED.withAlpha (0.08f));
    for (const auto& zone : reference_audition::blauertZones)
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (x (zone.lowHz), chart.getY(),
                                                                std::max (x (zone.highHz), x (zone.lowHz) + 2.0f), chart.getBottom() - 14.0f));
}

// A と比べる側の 1k の張り出し（blauertContrastDb）。帯域の並びが違えば値を出さない。
inline AVersus blauertVersus (const std::vector<double>& aCentersHz, const std::vector<float>& aLevelsDb,
                              const std::vector<double>& otherCentersHz, const std::vector<float>& otherLevelsDb)
{
    if (! reference_audition::blauertBandsAligned (aCentersHz, otherCentersHz)) return {};
    return { reference_audition::blauertContrastDb (aCentersHz, aLevelsDb),
             reference_audition::blauertContrastDb (otherCentersHz, otherLevelsDb) };
}

// 「1k vs 300-400·3-4k / A 1.2 dB LOWER」。どちらかが出せなければ空。
inline juce::String blauertReadout (char role, AVersus contrasts, bool fullUnits = false, bool wideFallback = false)
{
    const auto comparison = compareA (contrasts, 1, " dB", AWords::level, role);
    if (! comparison.shown()) return {};
    return juce::String::fromUTF8 (fullUnits ? u8"1 kHz vs 300–400 Hz·3–4 kHz" : (wideFallback ? u8"1k vs 300–400·3–4k Hz" : u8"1k vs 300-400·3-4k"))
        + " / " + comparison.text;
}

inline constexpr float blauertReadoutHeight = 15.0f;  // 図の一番上の段（読みの札はこの下に）

// The sentence this chart has room for. Empty: no value yet, or no room (a fragment without the amount or direction
// would misstate the comparison).
inline juce::String blauertLine (const juce::Font& font, juce::Rectangle<float> chart, char role, AVersus contrasts,
                                 double minimumHz, double maximumHz, const presentation::Context& context)
{
    auto text = blauertReadout (role, contrasts, false, ! context.referenceCompact);
    if (text.isEmpty() || ! blauertShown (minimumHz, maximumHz) || chart.getWidth() < 160.0f || chart.getHeight() < 40.0f) return {};
    const auto width = static_cast<float> (chart.withHeight (14.0f).reduced (4.0f, 0.0f).toNearestInt().getWidth());
    const auto fits = [&] (const juce::String& words) { return text_style::shownWidth (font, words) <= width; };
    if (! context.referenceCompact)
    {
        if (const auto full = blauertReadout (role, contrasts, true); fits (full)) return full;
        if (! fits (text)) text = blauertReadout (role, contrasts);
    }
    return fits (text) ? text : juce::String();
}

inline juce::Font blauertFont (const presentation::Context& context)
{ return labelFont (context, typography::TextRole::unit, typography::Composition::visualization); }

inline bool blauertSaid (juce::Rectangle<float> chart, char role, AVersus contrasts, double minimumHz, double maximumHz,
                         const presentation::Context& context)
{ return blauertLine (blauertFont (context), chart, role, contrasts, minimumHz, maximumHz, context).isNotEmpty(); }

inline void paintBlauertReadout (juce::Graphics& g, juce::Rectangle<float> chart, char role, AVersus contrasts,
                                 double minimumHz, double maximumHz, const presentation::Context& context,
                                 bool useCaption = false)
{
    g.setFont (labelFont (context, typography::TextRole::unit, typography::Composition::visualization));
    const auto text = blauertLine (g.getCurrentFont(), chart, role, contrasts, minimumHz, maximumHz, context);
    if (text.isEmpty()) return;
    const auto row = chart.withY (chart.getY() - (useCaption ? 14.0f : 0.0f)).withHeight (14.0f);
    const auto line = row.reduced (4.0f, 0.0f);
    const auto shownWidth = text_style::shownWidth (g.getCurrentFont(), text);
    if (useCaption) { g.setColour (BG); g.fillRect (row); } // replace only this plot's own caption while pointing
    g.setColour (context.referenceCheck ? COL_NORMAL : COL_TEXT_SECONDARY.withAlpha (0.92f));
    const auto textWidth = std::min (line.getWidth(), std::ceil (shownWidth) + 4.0f);
    help::note (line.withLeft (line.getRight() - textWidth), help_text::blauert);
    text_style::drawEllipsized (g, text, line.toNearestInt(), juce::Justification::centredRight);
}
}
