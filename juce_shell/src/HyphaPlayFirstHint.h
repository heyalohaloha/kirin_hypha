#pragma once

#include "HyphaTextStyle.h"
#include "HyphaTheme.h"

// まだ一度も測っていない図の中央に、次にする事（大きな金の字）と何の図か（小さい 1 行）を出す。
// 再生中に数が届かない理由の字は別で、呼ぶ側の条件を変えない。
namespace hypha::play_first
{
inline void paint (juce::Graphics& g, juce::Rectangle<int> area, const presentation::Context& context,
                   const char* headline, const char* detail, const char* brief = "Play your DAW")
{
    juce::Graphics::ScopedSaveState saved (g);
    area = area.reduced (6, 2);
    const bool large = area.getWidth() >= 420 && area.getHeight() >= 100;
    const auto head = minimumLabelFont (labelFont (context, typography::TextRole::sectionTitle,
                                                   typography::Composition::information), large ? 21.0f : 13.0f);
    const auto sub = minimumLabelFont (labelFont (context, typography::TextRole::unit,
                                                  typography::Composition::information), 15.0f);
    // 案内は 2 行まで。幅の狭い所（100%・150%）と、足元の知らせで図が低くなり 2 行が入らない所は、
    // 前半だけの文を残さず、短い名詞の言い方にする（差の図では、PRE が要る事を残す）。
    if (text_style::shownWrappedLineCount (headline, head, area.getWidth()) > 2
        || text_style::shownWrappedHeight (headline, head, area.getWidth()) > (float) area.getHeight())
        headline = brief;
    g.setFont (minimumLabelFont (head, large ? 21.0f : 13.0f));
    const int lines = juce::jlimit (1, 3, text_style::shownWrappedLineCount (headline, head, area.getWidth()));
    const int headHeight = juce::roundToInt (std::ceil (text_style::shownWrappedHeight (headline, head, area.getWidth()))) + 4;
    const int subHeight = large && text_style::shownWidth (sub, detail) <= (float) area.getWidth()
        ? juce::roundToInt (std::ceil (sub.getHeight())) + 10 : 0;
    auto block = area.withSizeKeepingCentre (area.getWidth(), juce::jmin (area.getHeight(), headHeight + subHeight));
    // 図の線や目盛りの上でも字が読めるように、字の後ろだけ地の色で塗る（縁の線は足さない）。
    auto widest = juce::jmin ((float) area.getWidth(), text_style::shownWidth (head, headline));
    if (lines > 1) widest = (float) area.getWidth();
    if (subHeight > 0) widest = juce::jmax (widest, text_style::shownWidth (sub, detail));
    g.setColour (BG.withAlpha (0.94f));
    g.fillRoundedRectangle (block.withSizeKeepingCentre (juce::jmin (area.getWidth() + 8, juce::roundToInt (widest) + 24),
                                                          block.getHeight() + 6).toFloat(), 4.0f);
    g.setColour (COL_FLORA_BR);
    text_style::drawLines (g, headline, block.removeFromTop (juce::jmin (block.getHeight(), headHeight)),
                           juce::Justification::centred, lines);
    if (subHeight > 0)
    {
        g.setFont (minimumLabelFont (sub, 15.0f));
        g.setColour (COL_TEXT_SECONDARY);
        text_style::drawText (g, detail, block, juce::Justification::centred);
    }
}

inline void level (juce::Graphics& g, juce::Rectangle<int> area, const presentation::Context& context)
{
    paint (g, area, context, "Play your DAW and the loudness lines appear here.", "How loud the sound is, over time.");
}
inline void time (juce::Graphics& g, juce::Rectangle<int> area, const presentation::Context& context, bool delta)
{
    if (delta) return paint (g, area, context, "Play with a PRE paired. The difference appears here.",
                             "How much the sound changed, over time.", "Play with a PRE paired");
    paint (g, area, context, "Play your DAW and the passage of time appears here.", "Loudness and peaks, in the order they happen.");
}
inline void frequency (juce::Graphics& g, juce::Rectangle<int> area, const presentation::Context& context)
{
    paint (g, area, context, "Play your DAW and the shape across pitch appears here.", "Which pitches are strong, from low to high.");
}
inline void space (juce::Graphics& g, juce::Rectangle<int> area, const presentation::Context& context)
{
    paint (g, area, context, "Play your DAW and the left-right spread appears here.", "Where the sound spreads between left and right.");
}
}
