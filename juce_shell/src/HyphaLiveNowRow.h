#pragma once
#include "HyphaDisplayNumber.h"
#include "HyphaLanguage.h"
#include "HyphaLiveCompareFooter.h"
#include "HyphaTextStyle.h"
#include "HyphaTheme.h"
#include <cmath>
#include <cstdlib>
#include <utility>

// One large line while LISTEN or A/B runs: which side sounds. It states only what the audio
// thread reported; BLIND never reaches it (the caller passes `hidden`). Presentation only.
namespace hypha::observatory
{
inline HeardSide heardSide (bool active, bool hidden, bool lightA, bool preAudible, bool preWaiting, bool playing) noexcept
{
    if (! active || hidden) return HeardSide::none;
    if (lightA)
        return preWaiting ? HeardSide::postWhileWaiting
             : playing && preAudible ? HeardSide::pre : HeardSide::preChosen;
    return playing && ! preAudible ? HeardSide::post : HeardSide::postChosen;
}

inline juce::String liveNowText (const LiveCompareFooter& state)
{
    const bool japanese = i18n::current() == i18n::Language::japanese;
    const bool pre = state.heard == HeardSide::pre || state.heard == HeardSide::preChosen;
    const bool sounding = state.heard != HeardSide::preChosen && state.heard != HeardSide::postChosen;
    juce::String side = state.candidate ? (pre ? "A" : "B") : (pre ? "PRE" : "POST");
    const int tenths = pre ? (state.matched && ! state.matchOff ? state.preGainTenthsDb : 0) : state.postHeldTenthsDb;
    if (tenths != 0)
    {
        const auto amount = (tenths > 0 ? juce::String ("+") : juce::String::fromUTF8 (u8"−"))
                          + display_number::fixedAscii (std::abs (tenths) / 10.0, 1) + " dB";
        side += japanese ? juce::String::fromUTF8 (u8"（") + amount + juce::String::fromUTF8 (u8"）") : " (" + amount + ")";
    }
    auto text = i18n::tr (sounding ? "Now hearing: %1" : "Selected: %1").replace ("%1", side);
    if (state.heard == HeardSide::postWhileWaiting)
        text = i18n::tr (state.candidate ? "%1, A not ready" : "%1, PRE not ready").replace ("%1", text);
    return text;
}

// The break that keeps the wider of the two lines shortest: after a space, "：" or "、", or before "（".
inline std::pair<juce::String, juce::String> liveNowLines (const juce::Font& font, const juce::String& text)
{
    std::pair<juce::String, juce::String> best { text, {} };
    float widest = text_style::shownWidth (font, text);
    for (int i = 1; i < text.length(); ++i)
    {
        const auto before = text[i - 1], at = text[i];
        if (before != ' ' && before != juce::juce_wchar (0xff1a) && before != juce::juce_wchar (0x3001)
            && at != juce::juce_wchar (0xff08))
            continue;
        const auto first = text.substring (0, i).trimEnd(), second = text.substring (i).trimStart();
        const auto width = juce::jmax (text_style::shownWidth (font, first), text_style::shownWidth (font, second));
        if (width < widest)
        {
            widest = width;
            best = { first, second };
        }
    }
    return best;
}
inline int liveNowLineHeight (const juce::Font& font) noexcept { return juce::roundToInt (font.getHeight()) + 1; }
// The width the sentence needs in a row of this height: a tall row may hold it on two lines.
inline float liveNowWidth (const juce::Font& font, const juce::String& text, int rowHeight)
{
    if (rowHeight < 2 * liveNowLineHeight (font) + 2)
        return text_style::shownWidth (font, text);
    const auto lines = liveNowLines (font, text);
    return juce::jmax (text_style::shownWidth (font, lines.first), text_style::shownWidth (font, lines.second));
}

inline bool liveNowShown (const LiveCompareFooter& state) noexcept
{ return state.active && ! state.finishing && state.heard != HeardSide::none; }

// A quiet row beside the footer's PRE / POST: under them when the footer stands above the body,
// else just above it. Its words are the size of the other small status words.
inline juce::Rectangle<int> takeLiveNowRow (juce::Rectangle<int>& body, const LiveCompareFooter& state,
                                            const presentation::Context& context, bool footerAboveBody)
{
    // Reserve the row while waiting for a confirmed side. Only paintLiveNow
    // decides when the source is known well enough to name it.
    if (! state.active) return {};
    const auto height = juce::roundToInt (labelFont (context, typography::TextRole::status).getHeight()) + 6;
    return footerAboveBody ? body.removeFromTop (height) : body.removeFromBottom (height);
}

// One line of words with a thin underline, centred on `under` (PRE and POST in the footer) as far as the
// row allows. PRE is the grey beige, POST the gold; the word says which as well.
inline void paintLiveNow (juce::Graphics& g, juce::Rectangle<int> row, const LiveCompareFooter& state,
                          const presentation::Context& context, juce::Rectangle<int> under = {})
{
    if (row.isEmpty() || ! liveNowShown (state)) return;
    const bool pre = state.heard == HeardSide::pre || state.heard == HeardSide::preChosen;
    const auto text = liveNowText (state);
    auto font = labelFont (context, typography::TextRole::status);
    const auto room = row.reduced (2, 0);
    // Beside the buttons a long sentence takes a smaller face, and in a tall rail two lines,
    // rather than losing its end.
    const auto fits = [&] { return liveNowWidth (font, text, row.getHeight()) + 4.0f <= static_cast<float> (room.getWidth()); };
    while (font.getHeight() > 12.0f && ! fits())
        font = labelFont (font, font.getHeight() - 1.0f);
    const bool two = text_style::shownWidth (font, text) + 4.0f > static_cast<float> (room.getWidth())
                  && row.getHeight() >= 2 * liveNowLineHeight (font) + 2;
    const auto lines = two ? liveNowLines (font, text) : std::pair<juce::String, juce::String> { text, {} };
    const auto width = juce::jmin (room.getWidth(), juce::roundToInt (std::ceil (juce::jmax (
        text_style::shownWidth (font, lines.first), text_style::shownWidth (font, lines.second)))) + 4);
    const auto middle = under.isEmpty() ? room.getCentreX() : under.getCentreX();
    const juce::Rectangle<int> box (juce::jlimit (room.getX(), room.getRight() - width, middle - width / 2),
                                    row.getY(), width, row.getHeight());
    g.setColour (pre ? COL_SPECTRUM_PRE : COL_FLORA);
    g.setFont (labelFont (font, font.getHeight()));
    auto words = box.withTrimmedBottom (2);
    if (two)
    {
        words = words.withSizeKeepingCentre (words.getWidth(), 2 * liveNowLineHeight (font));
        text_style::drawText (g, lines.first, words.removeFromTop (liveNowLineHeight (font)), juce::Justification::centred, false);
    }
    text_style::drawText (g, two ? lines.second : lines.first, words, juce::Justification::centred, false);
    g.fillRect (box.getX() + 2, box.getBottom() - 2, box.getWidth() - 4, 1);
}
}
